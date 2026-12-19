#include "application.h"
#include "button.h"
#include "codecs/no_audio_codec.h"
#include "config.h"
#include "display/lcd_display.h"
#include "led/circular_strip.h"
#include "mcp_server.h"
#include "settings.h"
#include "wifi_board.h"
#include <wifi_manager.h>

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <driver/i2c_master.h>
#include <driver/spi_common.h>
#include <esp_lcd_panel_io.h>
#include <esp_lcd_panel_ops.h>
#include <esp_lcd_panel_vendor.h>
#include <esp_timer.h>

#include "touch_voice.inc"

#define TAG "NiceMcuTouch"

class NiceMcuEyesDisplay : public SpiLcdDisplay {
public:
    using SpiLcdDisplay::SpiLcdDisplay;

    void SetEmotion(const char* emotion) override {
        base_emotion_ = emotion;
        ClearTouchPosition();
        SpiLcdDisplay::SetEmotion(emotion);
    }

    void ShowTouchReaction(const char* emotion, int x = 0, int y = 0) {
        if (!IsSetupUICalled()) {
            return;
        }
        if (touch_emotion_ == nullptr || std::strcmp(touch_emotion_, emotion) != 0) {
            SpiLcdDisplay::SetEmotion(emotion);
            touch_emotion_ = emotion;
        }
        DisplayLockGuard lock(this);
        if (emoji_box_) {
            lv_obj_align(emoji_box_, LV_ALIGN_CENTER, x, y);
        }
    }

    void EndTouchReaction() {
        if (touch_emotion_) {
            ClearTouchPosition();
            SpiLcdDisplay::SetEmotion(base_emotion_.c_str());
        }
    }

private:
    const char* touch_emotion_ = nullptr;
    std::string base_emotion_ = "neutral";

    void ClearTouchPosition() {
        DisplayLockGuard lock(this);
        touch_emotion_ = nullptr;
        if (emoji_box_) {
            lv_obj_align(emoji_box_, LV_ALIGN_CENTER, 0, 0);
        }
    }
};

class NiceMcuS3IpsBoard : public WifiBoard {
private:
    Button boot_button_;
    NiceMcuEyesDisplay* display_ = nullptr;
    i2c_master_bus_handle_t touch_bus_ = nullptr;
    i2c_master_dev_handle_t touch_device_ = nullptr;
    uint8_t touch_address_ = TOUCH_CST816_ADDRESS;
    bool touch_configured_ = false;

    std::mutex touch_status_mutex_;
    bool touch_detected_ = false;
    bool finger_down_ = false;
    uint32_t touch_count_ = 0;
    int touch_x_ = 0;
    int touch_y_ = 0;
    int64_t last_touch_ms_ = -1;
    const char* last_gesture_ = "none";

    void RecordTouch(bool pressed, int x, int y, const char* gesture = nullptr,
                     bool new_contact = false) {
        std::lock_guard<std::mutex> lock(touch_status_mutex_);
        finger_down_ = pressed;
        touch_x_ = x;
        touch_y_ = y;
        last_touch_ms_ = esp_timer_get_time() / 1000;
        if (gesture) {
            last_gesture_ = gesture;
        }
        if (new_contact) {
            ++touch_count_;
        }
    }

    void RegisterTouchTool() {
        McpServer::GetInstance().AddTool(
            "self.touch.get_status",
            "查询自己的真实触摸传感器。用户明确询问刚才有没有摸你、触摸方式、位置或时间时，"
            "调用本工具并依据实际数据回答。括号中的轻摸、抚摸、戳、按脸是对方真实的身体动作，"
            "属于邀请互动。收到动作时，以你的角色自然搭话，好奇或撒娇地问对方有什么事，"
            "例如‘怎么啦，摸我干嘛呀？’、‘是你摸我吗，有什么事嘛？’。"
            "温柔抚摸适合亲昵的语气，连续轻戳适合俏皮的语气。"
            "平时优先回应对方的意图，具体触摸数据用于回答明确的传感器查询。",
            PropertyList(), [this](const PropertyList&) -> ReturnValue {
                std::lock_guard<std::mutex> lock(touch_status_mutex_);
                const int64_t age_ms = last_touch_ms_ < 0 ? -1 :
                    esp_timer_get_time() / 1000 - last_touch_ms_;
                ESP_LOGI(TAG, "AI queried touch status: gesture=%s, touching=%d, age_ms=%lld",
                         last_gesture_, finger_down_, static_cast<long long>(age_ms));
                cJSON* result = cJSON_CreateObject();
                cJSON_AddBoolToObject(result, "sensor_available", touch_detected_);
                cJSON_AddBoolToObject(result, "is_touching", finger_down_);
                cJSON_AddStringToObject(result, "last_gesture", last_gesture_);
                cJSON_AddNumberToObject(result, "seconds_since_touch", age_ms < 0 ? -1 : age_ms / 1000.0);
                cJSON_AddNumberToObject(result, "touch_count_since_boot", touch_count_);
                if (last_touch_ms_ >= 0) {
                    cJSON_AddNumberToObject(result, "x", touch_x_);
                    cJSON_AddNumberToObject(result, "y", touch_y_);
                }
                return result;
            });
    }

    void ConfigureCstTouch() {
        const uint8_t disable_auto_sleep[] = {0xfe, 0x01};
        if (i2c_master_transmit(touch_device_, disable_auto_sleep,
                                sizeof(disable_auto_sleep), 30) == ESP_OK) {
            touch_configured_ = true;
            ESP_LOGI(TAG, "CST816: automatic sleep disabled");
        }
    }

    // The touch panel reports coordinates in portrait orientation (240x320).
    bool ReadTouch(bool& pressed, int& x, int& y) {
        const uint8_t reg = 0x02;
        uint8_t data[5] = {};
        if (i2c_master_transmit_receive(touch_device_, &reg, 1, data, sizeof(data), 30) != ESP_OK) {
            // CST816 may NACK while asleep. Keep polling so a touch can wake it.
            if (touch_address_ == TOUCH_CST816_ADDRESS) {
                pressed = false;
                touch_configured_ = false;
                return true;
            }
            return false;
        }
        if (!touch_configured_ && touch_address_ == TOUCH_CST816_ADDRESS) {
            ConfigureCstTouch();
        }
        if (!touch_detected_) {
            std::lock_guard<std::mutex> lock(touch_status_mutex_);
            touch_detected_ = true;
        }
        const int count = data[0] & 0x0f;
        const int event = data[1] >> 6;
        const int raw_x = ((data[1] & 0x0f) << 8) | data[2];
        const int raw_y = ((data[3] & 0x0f) << 8) | data[4];
        pressed = count > 0 && count <= 2 && event != 1 && event != 3 &&
                  raw_x < DISPLAY_HEIGHT && raw_y < DISPLAY_WIDTH;
        if (pressed) {
            x = DISPLAY_WIDTH - 1 - raw_y;
            y = raw_x;
        }
        return true;
    }

    static bool CanReact(DeviceState state) {
        return state == kDeviceStateIdle || state == kDeviceStateListening ||
               state == kDeviceStateSpeaking;
    }

    void React(const char* emotion, int x = 0, int y = 0, bool voice = false) {
        Application::GetInstance().Schedule([this, emotion, x, y, voice]() {
            auto& app = Application::GetInstance();
            if (!CanReact(app.GetDeviceState())) {
                return;
            }
            display_->ShowTouchReaction(emotion, x, y);
            if (voice && app.GetDeviceState() == kDeviceStateIdle && app.GetAudioService().IsPlaybackIdle()) {
                app.PlaySound(std::string_view(reinterpret_cast<const char*>(kTouchVoice),
                                               sizeof(kTouchVoice)));
            }
        });
    }

    void EndReaction() {
        Application::GetInstance().Schedule([this]() {
            if (CanReact(Application::GetInstance().GetDeviceState())) {
                display_->EndTouchReaction();
            }
        });
    }

    void TouchLoop() {
        bool contact = false;
        bool dragged = false;
        bool held = false;
        bool held_woke_chat = false;
        bool local_interaction = false;
        int release_samples = 0;
        int start_x = 0;
        int start_y = 0;
        int last_x = 0;
        int last_y = 0;
        int distance = 0;
        int tap_count = 0;
        int read_errors = 0;
        int64_t started = 0;
        int64_t last_tap = -1000;
        int64_t last_gaze = 0;
        int64_t last_ai_response = -5000;
        int64_t reaction_until = 0;
        const char* pending_text = nullptr;
        int64_t pending_text_at = 0;

        for (;;) {
            vTaskDelay(pdMS_TO_TICKS(25));
            const int64_t now = esp_timer_get_time() / 1000;
            bool pressed = false;
            int x = 0;
            int y = 0;
            if (!ReadTouch(pressed, x, y)) {
                if (++read_errors == 3) {
                    ESP_LOGW(TAG, "Touch controller stopped responding");
                    contact = false;
                    EndReaction();
                    reaction_until = 0;
                }
                if (read_errors >= 3) {
                    vTaskDelay(pdMS_TO_TICKS(250));
                }
                continue;
            }
            read_errors = 0;

            auto& app = Application::GetInstance();
            const DeviceState state = app.GetDeviceState();
            const bool idle = state == kDeviceStateIdle;
            const bool interactive = CanReact(state);
            if (!interactive) {
                local_interaction = false;
                reaction_until = 0;
            }

            if (pressed) {
                release_samples = 0;
                if (!contact) {
                    contact = true;
                    pending_text = nullptr;
                    dragged = false;
                    held = false;
                    held_woke_chat = false;
                    local_interaction = interactive;
                    started = now;
                    start_x = last_x = x;
                    start_y = last_y = y;
                    distance = 0;
                    ESP_LOGI(TAG, "Contact at %d,%d", x, y);
                    RecordTouch(true, x, y, "touch", true);
                } else {
                    RecordTouch(true, x, y);
                }
                if (held) {
                    continue;
                }
                const int step = std::abs(x - last_x) + std::abs(y - last_y);
                if (step >= 3) {
                    distance += step;
                    last_x = x;
                    last_y = y;
                }
                if (!dragged && (std::abs(x - start_x) + std::abs(y - start_y) >= 24 ||
                                 distance >= 40)) {
                    dragged = true;
                    tap_count = 0;
                    RecordTouch(true, x, y, "stroke");
                    ESP_LOGI(TAG, "Stroke started at %d,%d", start_x, start_y);
                }
                if (dragged && now - last_gaze >= 50) {
                    const int gaze_x = (x - DISPLAY_WIDTH / 2) * 36 / (DISPLAY_WIDTH / 2);
                    const int gaze_y = (y - DISPLAY_HEIGHT / 2) * 12 / (DISPLAY_HEIGHT / 2);
                    if (local_interaction) {
                        React("loving", gaze_x, gaze_y);
                    }
                    last_gaze = now;
                    reaction_until = local_interaction ? now + 1800 : 0;
                } else if (!dragged && now - started >= 850) {
                    held = true;
                    tap_count = 0;
                    reaction_until = 0;
                    RecordTouch(true, x, y, "long_press");
                    ESP_LOGI(TAG, "Long press: wake=%d", local_interaction && idle);
                    if (local_interaction && idle) {
                        held_woke_chat = true;
                        EndReaction();
                        app.ToggleChatState();
                    } else if (local_interaction) {
                        React("surprised");
                        reaction_until = now + 1800;
                    }
                }
                continue;
            }

            if (contact && ++release_samples >= 2) {
                contact = false;
                if (dragged && !held) {
                    RecordTouch(false, last_x, last_y, "stroke");
                    if (local_interaction) {
                        React("loving");
                        reaction_until = now + 2200;
                        pending_text = "（温柔抚摸你）";
                        pending_text_at = now + 200;
                    }
                    ESP_LOGI(TAG, "Stroke complete: distance %d", distance);
                } else if (!held) {
                    tap_count = now - last_tap <= 500 ? std::min(tap_count + 1, 3) : 1;
                    last_tap = now;
                    const char* emotion = tap_count == 1 ? "happy" :
                                          tap_count == 2 ? "embarrassed" : "angry";
                    const char* gesture = tap_count == 1 ? "tap" :
                                          tap_count == 2 ? "double_tap" : "triple_tap";
                    RecordTouch(false, last_x, last_y, gesture);
                    if (local_interaction) {
                        React(emotion);
                        reaction_until = now + 2200;
                        // Wait briefly to classify a series of taps as one event.
                        pending_text = tap_count == 1 ? "（轻轻摸你）" :
                                       tap_count == 2 ? "（戳你两下）" : "（连续戳你）";
                        pending_text_at = now + 500;
                    }
                    ESP_LOGI(TAG, "Tap %d: %s", tap_count, emotion);
                } else {
                    RecordTouch(false, last_x, last_y, "long_press");
                    if (local_interaction && !held_woke_chat) {
                        pending_text = "（按住你的小脸）";
                        pending_text_at = now + 200;
                    }
                }
            }
            if (!contact && pending_text && now >= pending_text_at) {
                const bool ready = idle || (state == kDeviceStateListening && !app.IsVoiceDetected() &&
                                            app.GetAudioService().IsPlaybackIdle());
                if (ready && now - last_ai_response >= 5000) {
                    if (idle && !WifiManager::GetInstance().IsConnected()) {
                        React("loving", 0, 0, true);
                    } else {
                        app.InvokeText(pending_text);
                    }
                    last_ai_response = now;
                    pending_text = nullptr;
                } else if (now - pending_text_at >= 20000) {
                    // A pending interaction should not surprise the user long after the touch.
                    pending_text = nullptr;
                }
            }
            if (!contact && reaction_until && now >= reaction_until) {
                EndReaction();
                reaction_until = 0;
            }
        }
    }

    bool OpenTouchBus() {
        i2c_master_bus_config_t bus_config = {};
        bus_config.i2c_port = I2C_NUM_0;
        bus_config.sda_io_num = TOUCH_SDA_GPIO;
        bus_config.scl_io_num = TOUCH_SCL_GPIO;
        bus_config.clk_source = I2C_CLK_SRC_DEFAULT;
        bus_config.glitch_ignore_cnt = 7;
        bus_config.flags.enable_internal_pullup = true;
        if (i2c_new_master_bus(&bus_config, &touch_bus_) != ESP_OK) {
            ESP_LOGW(TAG, "Unable to initialize touch I2C bus");
            return false;
        }
        ESP_LOGI(TAG, "Touch bus SDA=%d, SCL=%d", TOUCH_SDA_GPIO, TOUCH_SCL_GPIO);
        for (int attempt = 0; attempt < 3; ++attempt) {
            if (i2c_master_probe(touch_bus_, TOUCH_CST816_ADDRESS, 30) == ESP_OK) {
                touch_address_ = TOUCH_CST816_ADDRESS;
                return true;
            }
            if (i2c_master_probe(touch_bus_, TOUCH_FT6336_ADDRESS, 30) == ESP_OK) {
                touch_address_ = TOUCH_FT6336_ADDRESS;
                return true;
            }
            vTaskDelay(pdMS_TO_TICKS(100));
        }
        ESP_LOGW(TAG, "Touch controller may be sleeping; waiting for contact at 0x%02x",
                 touch_address_);
        return true;
    }

    void InitializeTouch() {
        gpio_config_t int_config = {};
        int_config.pin_bit_mask = 1ULL << TOUCH_INT_GPIO;
        int_config.mode = GPIO_MODE_INPUT;
        int_config.pull_up_en = GPIO_PULLUP_ENABLE;
        gpio_config(&int_config);

        // The touch reset shares ESP_RST. Allow the panel to boot before probing.
        vTaskDelay(pdMS_TO_TICKS(250));
        if (!OpenTouchBus()) {
            return;
        }

        i2c_device_config_t device_config = {};
        device_config.dev_addr_length = I2C_ADDR_BIT_LEN_7;
        device_config.device_address = touch_address_;
        device_config.scl_speed_hz = 100000;
        if (i2c_master_bus_add_device(touch_bus_, &device_config, &touch_device_) != ESP_OK) {
            ESP_LOGW(TAG, "Unable to add touch I2C device");
            return;
        }
        const uint8_t chip_id_reg = touch_address_ == TOUCH_CST816_ADDRESS ? 0xa7 : 0xa3;
        uint8_t chip_id = 0;
        if (i2c_master_transmit_receive(touch_device_, &chip_id_reg, 1, &chip_id, 1, 100) == ESP_OK) {
            ESP_LOGI(TAG, "Touch controller detected at 0x%02x (chip ID 0x%02x)",
                     touch_address_, chip_id);
        } else {
            ESP_LOGW(TAG, "Touch controller did not respond during initialization");
        }
        if (touch_address_ == TOUCH_CST816_ADDRESS) {
            ConfigureCstTouch();
        }
        if (xTaskCreate([](void* arg) { static_cast<NiceMcuS3IpsBoard*>(arg)->TouchLoop(); },
                        "nicemcu_touch", 4096, this, 3, nullptr) != pdPASS) {
            ESP_LOGW(TAG, "Unable to start touch task");
        }
    }

    void InitializeAudio() {
        gpio_config_t config = {};
        config.pin_bit_mask = 1ULL << AUDIO_I2S_MIC_GPIO_SELECT;
        config.mode = GPIO_MODE_OUTPUT;
        config.pull_up_en = GPIO_PULLUP_DISABLE;
        config.pull_down_en = GPIO_PULLDOWN_DISABLE;
        config.intr_type = GPIO_INTR_DISABLE;
        ESP_ERROR_CHECK(gpio_config(&config));
        ESP_ERROR_CHECK(gpio_set_level(AUDIO_I2S_MIC_GPIO_SELECT, 0));
    }

    void InitializeSpi() {
        spi_bus_config_t bus_config = {};
        bus_config.mosi_io_num = DISPLAY_SPI_MOSI_PIN;
        bus_config.miso_io_num = GPIO_NUM_NC;
        bus_config.sclk_io_num = DISPLAY_SPI_SCK_PIN;
        bus_config.quadwp_io_num = GPIO_NUM_NC;
        bus_config.quadhd_io_num = GPIO_NUM_NC;
        bus_config.max_transfer_sz = DISPLAY_WIDTH * DISPLAY_HEIGHT * sizeof(uint16_t);
        ESP_ERROR_CHECK(spi_bus_initialize(SPI2_HOST, &bus_config, SPI_DMA_CH_AUTO));
    }

    void InitializeDisplay() {
        esp_lcd_panel_io_handle_t panel_io = nullptr;
        esp_lcd_panel_handle_t panel = nullptr;

        esp_lcd_panel_io_spi_config_t io_config = {};
        io_config.cs_gpio_num = DISPLAY_SPI_CS_PIN;
        io_config.dc_gpio_num = DISPLAY_DC_PIN;
        io_config.spi_mode = 0;
        io_config.pclk_hz = 40 * 1000 * 1000;
        io_config.trans_queue_depth = 10;
        io_config.lcd_cmd_bits = 8;
        io_config.lcd_param_bits = 8;
        ESP_ERROR_CHECK(esp_lcd_new_panel_io_spi(SPI2_HOST, &io_config, &panel_io));

        esp_lcd_panel_dev_config_t panel_config = {};
        panel_config.reset_gpio_num = DISPLAY_RST_PIN;
        panel_config.rgb_ele_order = DISPLAY_RGB_ORDER;
        panel_config.bits_per_pixel = 16;
        ESP_ERROR_CHECK(esp_lcd_new_panel_st7789(panel_io, &panel_config, &panel));

        ESP_ERROR_CHECK(esp_lcd_panel_reset(panel));
        ESP_ERROR_CHECK(esp_lcd_panel_init(panel));
        ESP_ERROR_CHECK(esp_lcd_panel_invert_color(panel, DISPLAY_INVERT_COLOR));
        ESP_ERROR_CHECK(esp_lcd_panel_swap_xy(panel, DISPLAY_SWAP_XY));
        ESP_ERROR_CHECK(esp_lcd_panel_mirror(panel, DISPLAY_MIRROR_X, DISPLAY_MIRROR_Y));
        ESP_ERROR_CHECK(esp_lcd_panel_disp_on_off(panel, true));

        // Select a black background for the eye animations on first boot.
        {
            Settings settings("display", true);
            if (!settings.GetBool("otto_eyes", false)) {
                settings.SetString("theme", "dark");
                settings.SetBool("otto_eyes", true);
            }
        }
        display_ = new NiceMcuEyesDisplay(panel_io, panel, DISPLAY_WIDTH, DISPLAY_HEIGHT,
                                          DISPLAY_OFFSET_X, DISPLAY_OFFSET_Y, DISPLAY_MIRROR_X,
                                          DISPLAY_MIRROR_Y, DISPLAY_SWAP_XY);
    }

    void InitializeButtons() {
        boot_button_.OnClick([this]() {
            auto& app = Application::GetInstance();
            if (app.GetDeviceState() == kDeviceStateStarting) {
                EnterWifiConfigMode();
                return;
            }
            app.ToggleChatState();
        });
    }

public:
    NiceMcuS3IpsBoard() : boot_button_(BOOT_BUTTON_GPIO) {
        InitializeAudio();
        InitializeSpi();
        InitializeDisplay();
        InitializeButtons();
        GetBacklight()->RestoreBrightness();
        RegisterTouchTool();
        InitializeTouch();
    }

    AudioCodec* GetAudioCodec() override {
        static NoAudioCodecSimplex audio_codec(
            AUDIO_INPUT_SAMPLE_RATE, AUDIO_OUTPUT_SAMPLE_RATE,
            AUDIO_I2S_SPK_GPIO_BCLK, AUDIO_I2S_SPK_GPIO_LRCK,
            AUDIO_I2S_SPK_GPIO_DOUT, I2S_STD_SLOT_RIGHT, AUDIO_I2S_MIC_GPIO_SCK,
            AUDIO_I2S_MIC_GPIO_WS, AUDIO_I2S_MIC_GPIO_DIN, I2S_STD_SLOT_LEFT);
        return &audio_codec;
    }

    Display* GetDisplay() override { return display_; }

    Backlight* GetBacklight() override {
        static PwmBacklight backlight(DISPLAY_BACKLIGHT_PIN, DISPLAY_BACKLIGHT_OUTPUT_INVERT);
        return &backlight;
    }

    Led* GetLed() override {
        static CircularStrip led(BUILTIN_LED_GPIO, BUILTIN_LED_COUNT);
        return &led;
    }
};

DECLARE_BOARD(NiceMcuS3IpsBoard);
