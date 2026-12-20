#include "nicemcu_display.h"

#include "application.h"
#include "config.h"
#include "jpg/jpeg_to_image.h"
#include "lvgl_theme.h"
#include "mcp_server.h"
#include "settings.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <dirent.h>
#include <driver/sdmmc_host.h>
#include <esp_heap_caps.h>
#include <esp_jpeg_dec.h>
#include <esp_vfs_fat.h>
#include <sdmmc_cmd.h>

#include "poster_art.inc"

namespace {
constexpr char kPosterDirectory[] = "/sdcard/posters";
constexpr size_t kMaxPosterFileSize = 512 * 1024;
constexpr size_t kMaxPosterPixels = 1280 * 960;
constexpr size_t kMaxBlackboardBytes = 2048;
constexpr char kDefaultPoster[] = "日落山脉";

bool IsJpegName(const std::string& name) {
    const auto dot = name.find_last_of('.');
    if (dot == std::string::npos) {
        return false;
    }
    std::string extension = name.substr(dot);
    std::transform(extension.begin(), extension.end(), extension.begin(),
                   [](unsigned char c) { return std::tolower(c); });
    return extension == ".jpg" || extension == ".jpeg";
}

// Check the dimensions before decoding an image from the card to limit memory use.
bool IsSupportedJpeg(const uint8_t* data, size_t size) {
    jpeg_dec_config_t config = DEFAULT_JPEG_DEC_CONFIG();
    config.output_type = JPEG_PIXEL_FORMAT_RGB565_LE;
    jpeg_dec_handle_t decoder = nullptr;
    if (jpeg_dec_open(&config, &decoder) != JPEG_ERR_OK) {
        return false;
    }
    jpeg_dec_io_t io = {};
    io.inbuf = const_cast<uint8_t*>(data);
    io.inbuf_len = static_cast<int>(size);
    jpeg_dec_header_info_t info = {};
    const auto result = jpeg_dec_parse_header(decoder, &io, &info);
    jpeg_dec_close(decoder);
    return result == JPEG_ERR_OK && info.width > 0 && info.height > 0 &&
           static_cast<size_t>(info.width) * info.height <= kMaxPosterPixels &&
           info.width <= 1600 && info.height <= 1600;
}

void SaveScreenSetting(const char* key, const std::string& value) {
    nvs_handle_t handle;
    if (nvs_open("screen_modes", NVS_READWRITE, &handle) != ESP_OK) {
        ESP_LOGW("NiceMcuDisplay", "Cannot open screen settings");
        return;
    }
    auto result = nvs_set_str(handle, key, value.c_str());
    if (result == ESP_OK) result = nvs_commit(handle);
    nvs_close(handle);
    if (result != ESP_OK) {
        ESP_LOGW("NiceMcuDisplay", "Cannot save screen setting %s: %s", key, esp_err_to_name(result));
    }
}
}  // namespace

const char* NiceMcuEyesDisplay::ModeName(Mode mode) {
    switch (mode) {
        case Mode::Poster: return "poster";
        case Mode::Blackboard: return "blackboard";
        case Mode::Writing: return "writing";
        case Mode::Poetry: return "poetry";
        default: return "eyes";
    }
}

void NiceMcuEyesDisplay::SetupUI() {
    if (IsSetupUICalled()) {
        return;
    }
    SpiLcdDisplay::SetupUI();
    {
        DisplayLockGuard lock(this);
        // An opaque layer above the normal UI keeps chat, status and notifications
        // out of poster/blackboard mode, including during a conversation.
        overlay_ = lv_obj_create(lv_display_get_layer_top(display_));
        lv_obj_remove_style_all(overlay_);
        lv_obj_set_size(overlay_, width_, height_);
        lv_obj_center(overlay_);
        lv_obj_set_style_bg_color(overlay_, lv_color_black(), 0);
        lv_obj_set_style_bg_opa(overlay_, LV_OPA_COVER, 0);
        lv_obj_remove_flag(overlay_, LV_OBJ_FLAG_SCROLLABLE);

        poster_view_ = lv_image_create(overlay_);
        lv_obj_center(poster_view_);

        blackboard_view_ = lv_obj_create(overlay_);
        lv_obj_remove_style_all(blackboard_view_);
        lv_obj_set_size(blackboard_view_, width_, height_);
        lv_obj_center(blackboard_view_);
        lv_obj_set_style_bg_color(blackboard_view_, lv_color_hex(0x12352b), 0);
        lv_obj_set_style_bg_opa(blackboard_view_, LV_OPA_COVER, 0);
        lv_obj_set_style_pad_all(blackboard_view_, 12, 0);
        lv_obj_set_scroll_dir(blackboard_view_, LV_DIR_VER);
        lv_obj_set_scrollbar_mode(blackboard_view_, LV_SCROLLBAR_MODE_OFF);
        blackboard_label_ = lv_label_create(blackboard_view_);
        lv_obj_set_width(blackboard_label_, width_ - 24);
        lv_label_set_long_mode(blackboard_label_, LV_LABEL_LONG_WRAP);
        lv_obj_set_style_text_color(blackboard_label_, lv_color_hex(0xf6f0dc), 0);
        lv_obj_set_style_text_line_space(blackboard_label_, 5, 0);
        lv_obj_set_style_text_font(blackboard_label_,
                                    static_cast<LvglTheme*>(current_theme_)->text_font()->font(), 0);
        lv_obj_align(blackboard_label_, LV_ALIGN_TOP_LEFT, 0, 0);
        lv_label_set_text(blackboard_label_, "");
        handwriting_ = std::make_unique<HandwritingLesson>(
            overlay_, static_cast<LvglTheme*>(current_theme_)->text_font()->font());

        poetry_view_ = lv_obj_create(overlay_);
        lv_obj_remove_style_all(poetry_view_);
        lv_obj_set_size(poetry_view_, width_, height_);
        lv_obj_center(poetry_view_);
        lv_obj_set_style_bg_color(poetry_view_, lv_color_hex(0x17352c), 0);
        lv_obj_set_style_bg_opa(poetry_view_, LV_OPA_COVER, 0);
        lv_obj_remove_flag(poetry_view_, LV_OBJ_FLAG_SCROLLABLE);
        poetry_label_ = lv_label_create(poetry_view_);
        lv_obj_set_width(poetry_label_, width_ - 24);
        lv_label_set_long_mode(poetry_label_, LV_LABEL_LONG_WRAP);
        lv_obj_set_style_text_align(poetry_label_, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_style_text_font(poetry_label_,
            static_cast<LvglTheme*>(current_theme_)->text_font()->font(), 0);
        lv_obj_set_style_text_color(poetry_label_, lv_color_hex(0xf6f0dc), 0);
        lv_obj_set_style_text_line_space(poetry_label_, 8, 0);
        lv_obj_center(poetry_label_);
        lv_label_set_text(poetry_label_, "");
        lv_obj_add_flag(poetry_view_, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(overlay_, LV_OBJ_FLAG_HIDDEN);
    }

    Settings settings("screen_modes");
    poster_name_ = settings.GetString("poster", kDefaultPoster);
    blackboard_text_ = settings.GetString("board", "");
    if (blackboard_text_.size() > kMaxBlackboardBytes) {
        blackboard_text_.clear();
    }
    {
        DisplayLockGuard lock(this);
        lv_label_set_text(blackboard_label_, blackboard_text_.c_str());
    }
    const auto saved_mode = settings.GetString("mode", "eyes");
    if (saved_mode == "poster") {
        SetMode(Mode::Poster);
    } else if (saved_mode == "blackboard") {
        SetMode(Mode::Blackboard);
    }
}

void NiceMcuEyesDisplay::SetTheme(Theme* theme) {
    SpiLcdDisplay::SetTheme(theme);
    if (blackboard_label_) {
        DisplayLockGuard lock(this);
        lv_obj_set_style_text_font(blackboard_label_,
                                    static_cast<LvglTheme*>(theme)->text_font()->font(), 0);
        if (handwriting_) {
            handwriting_->SetFont(static_cast<LvglTheme*>(theme)->text_font()->font());
        }
        if (poetry_label_) {
            lv_obj_set_style_text_font(poetry_label_,
                static_cast<LvglTheme*>(theme)->text_font()->font(), 0);
        }
    }
}

void NiceMcuEyesDisplay::SetStatus(const char* status) {
    SpiLcdDisplay::SetStatus(status);
    // The initial idle transition after boot must preserve the saved screen.
    const auto state = Application::GetInstance().GetDeviceState();
    if (state == kDeviceStateListening || state == kDeviceStateSpeaking) {
        conversation_active_ = true;
    }
}

void NiceMcuEyesDisplay::ClearChatMessages() {
    SpiLcdDisplay::ClearChatMessages();
    // The main loop clears chat on entry to idle. Local recitation borrows
    // idle while it owns the audio channel, then resumes the same conversation.
    auto& app = Application::GetInstance();
    if (!conversation_active_ || app.GetDeviceState() != kDeviceStateIdle ||
        app.IsLocalPlaybackActive()) return;
    conversation_active_ = false;
    if (mode_ == Mode::Poster) {
        ESP_LOGI("NiceMcuDisplay", "Conversation ended; keeping poster");
    } else if (mode_ == Mode::Poetry || mode_ == Mode::Writing || mode_ == Mode::Blackboard) {
        const auto previous = mode_;
        // The next call from the idle handler sets the neutral eyes. Avoid
        // loading the old GIF twice or overwriting the saved mode and notes.
        mode_ = Mode::Eyes;
        UpdateOverlay();
        ESP_LOGI("NiceMcuDisplay", "Conversation ended; %s -> eyes", ModeName(previous));
    }
}

void NiceMcuEyesDisplay::SetEmotion(const char* emotion) {
    base_emotion_ = emotion;
    ClearTouchPosition();
    if (mode_ == Mode::Eyes) {
        SpiLcdDisplay::SetEmotion(emotion);
    }
}

void NiceMcuEyesDisplay::ShowTouchReaction(const char* emotion, int x, int y) {
    if (!IsSetupUICalled() || mode_ != Mode::Eyes) {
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

void NiceMcuEyesDisplay::EndTouchReaction() {
    if (touch_emotion_) {
        ClearTouchPosition();
        if (mode_ == Mode::Eyes) {
            SpiLcdDisplay::SetEmotion(base_emotion_.c_str());
        }
    }
}

void NiceMcuEyesDisplay::ClearTouchPosition() {
    DisplayLockGuard lock(this);
    touch_emotion_ = nullptr;
    if (emoji_box_) {
        lv_obj_align(emoji_box_, LV_ALIGN_CENTER, 0, 0);
    }
}

bool NiceMcuEyesDisplay::MountPosterCard() {
    if (poster_card_mounted_) {
        return true;
    }
    sdmmc_host_t host = SDMMC_HOST_DEFAULT();
    host.slot = SDMMC_HOST_SLOT_1;
    host.max_freq_khz = SDMMC_FREQ_DEFAULT;
    sdmmc_slot_config_t slot = SDMMC_SLOT_CONFIG_DEFAULT();
    // NiceMCU schematic: SD_CLK=38, SD_CMD=40, SD_D0=39.
    slot.width = 1;
    slot.clk = GPIO_NUM_38;
    slot.cmd = GPIO_NUM_40;
    slot.d0 = GPIO_NUM_39;
    slot.cd = SDMMC_SLOT_NO_CD;
    slot.wp = SDMMC_SLOT_NO_WP;
    esp_vfs_fat_sdmmc_mount_config_t mount = {};
    mount.format_if_mount_failed = false;
    mount.max_files = 3;
    sdmmc_card_t* card = nullptr;
    poster_card_mounted_ =
        esp_vfs_fat_sdmmc_mount("/sdcard", &host, &slot, &mount, &card) == ESP_OK;
    return poster_card_mounted_;
}

std::vector<NiceMcuEyesDisplay::Poster> NiceMcuEyesDisplay::GetPosters(bool scan_card) {
    std::vector<Poster> posters = {
        {kDefaultPoster, "", kPoster_sunset, sizeof(kPoster_sunset)},
        {"蓝色星空", "", kPoster_stars, sizeof(kPoster_stars)},
        {"海岸日光", "", kPoster_coast, sizeof(kPoster_coast)},
    };
    if (!scan_card || !MountPosterCard()) {
        return posters;
    }
    DIR* dir = opendir(kPosterDirectory);
    if (!dir) {
        return posters;
    }
    const auto built_in_count = posters.size();
    while (auto* entry = readdir(dir)) {
        std::string name = entry->d_name;
        if (!name.empty() && name[0] != '.' && IsJpegName(name)) {
            posters.push_back({name, std::string(kPosterDirectory) + "/" + name});
            if (posters.size() >= 64) {
                break;
            }
        }
    }
    closedir(dir);
    std::sort(posters.begin() + built_in_count, posters.end(),
              [](const Poster& a, const Poster& b) { return a.name < b.name; });
    return posters;
}

std::unique_ptr<LvglImage> NiceMcuEyesDisplay::DecodePoster(const Poster& poster) {
    std::vector<uint8_t> bytes;
    const uint8_t* data = poster.data;
    size_t size = poster.size;
    if (!data) {
        FILE* file = std::fopen(poster.path.c_str(), "rb");
        if (!file) {
            return nullptr;
        }
        std::fseek(file, 0, SEEK_END);
        const long length = std::ftell(file);
        if (length <= 0 || static_cast<size_t>(length) > kMaxPosterFileSize ||
            std::fseek(file, 0, SEEK_SET) != 0) {
            std::fclose(file);
            return nullptr;
        }
        bytes.resize(length);
        const size_t read = std::fread(bytes.data(), 1, bytes.size(), file);
        std::fclose(file);
        if (read != bytes.size()) {
            return nullptr;
        }
        data = bytes.data();
        size = bytes.size();
    }
    if (!IsSupportedJpeg(data, size)) {
        return nullptr;
    }
    uint8_t* pixels = nullptr;
    size_t length = 0, width = 0, height = 0, stride = 0;
    if (jpeg_to_image(data, size, &pixels, &length, &width, &height, &stride) != ESP_OK) {
        return nullptr;
    }
    return std::make_unique<LvglAllocatedImage>(pixels, length, width, height, stride,
                                                LV_COLOR_FORMAT_RGB565);
}

bool NiceMcuEyesDisplay::ShowPoster(const std::string& name) {
    if (!poster_view_) {
        return false;
    }
    auto posters = GetPosters(false);
    auto find_name = [&]() {
        return std::find_if(posters.begin(), posters.end(), [&](const Poster& poster) {
            return poster.name == name ||
                   (!poster.path.empty() &&
                    poster.name.substr(0, poster.name.find_last_of('.')) == name);
        });
    };
    auto it = find_name();
    const bool next = name == "next" || name == "下一张";
    const bool previous = name == "previous" || name == "上一张";
    if (next || previous || it == posters.end()) {
        posters = GetPosters(true);
        it = find_name();
    }
    if (next || previous) {
        const auto current = std::find_if(posters.begin(), posters.end(), [&](const Poster& poster) {
            return poster.name == poster_name_;
        });
        size_t index = current == posters.end() ? 0 : current - posters.begin();
        if (current != posters.end()) {
            index = next ? (index + 1) % posters.size()
                         : (index + posters.size() - 1) % posters.size();
        }
        it = posters.begin() + index;
    }
    if (it == posters.end()) {
        return false;
    }
    auto image = DecodePoster(*it);
    if (!image) {
        return false;
    }
    {
        DisplayLockGuard lock(this);
        // Change the source before freeing the previous framebuffer.
        lv_image_set_src(poster_view_, image->image_dsc());
        poster_image_ = std::move(image);
        const auto* dsc = poster_image_->image_dsc();
        lv_image_set_pivot(poster_view_, dsc->header.w / 2, dsc->header.h / 2);
        const auto scale = std::max(256 * width_ / dsc->header.w,
                                    256 * height_ / dsc->header.h);
        lv_image_set_scale(poster_view_, std::max<int>(1, scale));
        lv_obj_center(poster_view_);
    }
    poster_name_ = it->name;
    return SetMode(Mode::Poster);
}

bool NiceMcuEyesDisplay::SetMode(Mode mode) {
    if (!overlay_) {
        return false;
    }
    if (mode == Mode::Poster && !poster_image_) {
        return ShowPoster(poster_name_) ||
               (poster_name_ != kDefaultPoster && ShowPoster(kDefaultPoster));
    }
    if (mode == Mode::Writing && (!handwriting_ || !handwriting_->HasLesson())) {
        return false;
    }
    const bool return_to_eyes = mode == Mode::Eyes && (mode_ != Mode::Eyes || touch_emotion_);
    mode_ = mode;
    ClearTouchPosition();
    UpdateOverlay();
    if (return_to_eyes) {
        SpiLcdDisplay::SetEmotion(base_emotion_.c_str());
    }
    if (mode_ != Mode::Writing && mode_ != Mode::Poetry) {
        SaveMode();
    }
    return true;
}

void NiceMcuEyesDisplay::UpdateOverlay() {
    DisplayLockGuard lock(this);
    if (mode_ != Mode::Poetry && poetry_view_) {
        lv_obj_add_flag(poetry_view_, LV_OBJ_FLAG_HIDDEN);
    }
    if (mode_ != Mode::Writing && handwriting_) {
        handwriting_->Cancel();
        lv_obj_add_flag(handwriting_->view(), LV_OBJ_FLAG_HIDDEN);
    }
    if (mode_ == Mode::Eyes) {
        lv_obj_add_flag(overlay_, LV_OBJ_FLAG_HIDDEN);
        return;
    }
    if (gif_controller_) {
        gif_controller_->Stop();
    }
    lv_obj_remove_flag(overlay_, LV_OBJ_FLAG_HIDDEN);
    if (mode_ == Mode::Poster) {
        lv_obj_remove_flag(poster_view_, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(blackboard_view_, LV_OBJ_FLAG_HIDDEN);
    } else if (mode_ == Mode::Blackboard) {
        lv_obj_add_flag(poster_view_, LV_OBJ_FLAG_HIDDEN);
        lv_obj_remove_flag(blackboard_view_, LV_OBJ_FLAG_HIDDEN);
    } else if (mode_ == Mode::Writing) {
        lv_obj_add_flag(poster_view_, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(blackboard_view_, LV_OBJ_FLAG_HIDDEN);
        lv_obj_remove_flag(handwriting_->view(), LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_add_flag(poster_view_, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(blackboard_view_, LV_OBJ_FLAG_HIDDEN);
        lv_obj_remove_flag(poetry_view_, LV_OBJ_FLAG_HIDDEN);
    }
}

void NiceMcuEyesDisplay::SaveMode() {
    SaveScreenSetting("mode", ModeName(mode_));
    SaveScreenSetting("poster", poster_name_);
}

void NiceMcuEyesDisplay::SetBlackboard(const std::string& text) {
    blackboard_text_ = text;
    {
        DisplayLockGuard lock(this);
        lv_label_set_text(blackboard_label_, blackboard_text_.c_str());
        lv_obj_scroll_to_y(blackboard_view_, 0, LV_ANIM_OFF);
    }
    SaveScreenSetting("board", blackboard_text_);
}

void NiceMcuEyesDisplay::ShowPoetryLine(const std::string& title, const std::string& author,
                                       const std::string& text, const std::string& pinyin,
                                       const std::string& numeric_pinyin, size_t line, size_t total) {
    if (!poetry_label_) return;
    {
        DisplayLockGuard lock(this);
        // The common font usually contains accented Pinyin. Check the actual
        // glyphs and use numeric tones when the font lacks an accented vowel.
        auto* font = static_cast<LvglTheme*>(current_theme_)->text_font()->font();
        bool has_accents = true;
        for (size_t i = 0; i < pinyin.size();) {
            uint32_t c = static_cast<unsigned char>(pinyin[i++]);
            if (c < 0x80) continue;
            if ((c & 0xe0) != 0xc0 || i == pinyin.size()) {
                has_accents = false;
                break;
            }
            c = ((c & 0x1f) << 6) | (static_cast<unsigned char>(pinyin[i++]) & 0x3f);
            lv_font_glyph_dsc_t glyph = {};
            if (!lv_font_get_glyph_dsc(font, &glyph, c, 0)) {
                has_accents = false;
                break;
            }
        }
        std::string content = title + "\n" + author + "\n\n" + text;
        if (!pinyin.empty()) content += "\n" + (has_accents ? pinyin : numeric_pinyin);
        content += "\n\n" + std::to_string(line) + " / " + std::to_string(total);
        lv_label_set_text(poetry_label_, content.c_str());
    }
    SetMode(Mode::Poetry);
}

void NiceMcuEyesDisplay::ShowPoetryError(const std::string& message) {
    if (!poetry_label_) return;
    {
        DisplayLockGuard lock(this);
        lv_label_set_text(poetry_label_, message.c_str());
    }
    SetMode(Mode::Poetry);
}

void NiceMcuEyesDisplay::RegisterDisplayTools() {
    auto& mcp = McpServer::GetInstance();
    mcp.AddTool("self.screen.set_display_mode",
        "切换自己的屏幕模式。用户说表情/大眼睛选 eyes，海报/图片选 poster，黑板选 blackboard。"
        "海报和黑板模式只显示指定画面，仍可正常语音对话。根据工具结果回答。",
        PropertyList({Property("mode", kPropertyTypeString)}),
        [this](const PropertyList& props) -> ReturnValue {
            const auto mode = props["mode"].value<std::string>();
            if (mode == "eyes") return SetMode(Mode::Eyes);
            if (mode == "poster") return SetMode(Mode::Poster);
            if (mode == "blackboard") return SetMode(Mode::Blackboard);
            return std::string("无效的显示模式，请使用 eyes、poster 或 blackboard。");
        });
    mcp.AddTool("self.screen.list_posters",
        "列出设备中可以显示的海报，包括内置图片和 TF 卡 posters 目录中的 JPG。"
        "当用户想查看有哪些图片或指定某张海报时使用。返回真实文件名。",
        PropertyList(), [this](const PropertyList&) -> ReturnValue {
            auto* result = cJSON_CreateObject();
            auto* names = cJSON_AddArrayToObject(result, "posters");
            for (const auto& poster : GetPosters(true)) {
                cJSON_AddItemToArray(names, cJSON_CreateString(poster.name.c_str()));
            }
            cJSON_AddStringToObject(result, "current", poster_name_.c_str());
            cJSON_AddStringToObject(result, "mode", ModeName(mode_));
            cJSON_AddBoolToObject(result, "sd_card_mounted", poster_card_mounted_);
            return result;
        });
    mcp.AddTool("self.screen.show_poster",
        "更换自己的海报并切换到纯海报模式。内置海报：日落山脉、蓝色星空、海岸日光。"
        "用户说下一张/换一张用 next，上一张用 previous，也可以传入真实图片文件名。"
        "可先调用 self.screen.list_posters 查看名称，不要虚构图片。",
        PropertyList({Property("name", kPropertyTypeString, std::string("next"))}),
        [this](const PropertyList& props) -> ReturnValue {
            if (!ShowPoster(props["name"].value<std::string>())) {
                return std::string("未找到或无法读取这张 JPEG 图片，当前画面未改变。");
            }
            auto* result = cJSON_CreateObject();
            cJSON_AddStringToObject(result, "poster", poster_name_.c_str());
            cJSON_AddStringToObject(result, "mode", "poster");
            return result;
        });
    mcp.AddTool("self.screen.blackboard_write",
        "把用户指定的文字、待办、留言、计算结果等原样写上黑板，并自动切换到黑板模式。"
        "可使用换行；默认覆盖旧文字，用户要求追加时将 append 设为 true。"
        "对话结束后自动收起黑板，再次打开时保留文字，直到用户修改或擦除。",
        PropertyList({Property("text", kPropertyTypeString),
                      Property("append", kPropertyTypeBoolean, false)}),
        [this](const PropertyList& props) -> ReturnValue {
            auto text = props["text"].value<std::string>();
            if (props["append"].value<bool>() && !blackboard_text_.empty()) {
                text = blackboard_text_ + "\n" + text;
            }
            if (text.size() > kMaxBlackboardBytes) {
                return std::string("黑板内容过长，请缩短文字或分次写入（最多约 680 个汉字）。");
            }
            if (!SetMode(Mode::Blackboard)) {
                return false;
            }
            SetBlackboard(text);
            return true;
        });
    mcp.AddTool("self.screen.blackboard_clear",
        "擦除黑板上的全部内容，保持空白黑板显示。",
        PropertyList(), [this](const PropertyList&) -> ReturnValue {
            if (!SetMode(Mode::Blackboard)) {
                return false;
            }
            SetBlackboard("");
            return true;
        });
    mcp.AddTool("self.screen.blackboard_scroll",
        "黑板文字较长时，向下翻页用 down，向上翻页用 up，回到顶部用 top。",
        PropertyList({Property("direction", kPropertyTypeString)}),
        [this](const PropertyList& props) -> ReturnValue {
            const auto direction = props["direction"].value<std::string>();
            if (mode_ != Mode::Blackboard || !blackboard_view_) {
                return std::string("请先切换到黑板模式。");
            }
            DisplayLockGuard lock(this);
            if (direction == "top") {
                lv_obj_scroll_to_y(blackboard_view_, 0, LV_ANIM_OFF);
            } else if (direction == "down" || direction == "up") {
                lv_obj_scroll_by_bounded(blackboard_view_, 0,
                    direction == "down" ? -(height_ - 40) : height_ - 40, LV_ANIM_ON);
            } else {
                return std::string("方向应为 down、up 或 top。");
            }
            return true;
        });
    mcp.AddTool("self.screen.teach_writing",
        "给小朋友逐笔演示正确书写汉字、汉语拼音、英文字母或者英文单词。"
        "用户说教我写某个字、字母、音节或单词时务必调用本工具，不能只用语音解释。"
        "type 选择 hanzi（汉字）、pinyin（有声调的规范拼音）、letter（英文字母）或 word（英文单词）。"
        "text 仅传要写的准确字符，保留英文字母大小写及拼音声调；不要传解释或标点。"
        "同一请求包含多个字或字母时可以一次传入，设备也会把连续调用排队，依次完整演示。",
        PropertyList({Property("text", kPropertyTypeString),
                      Property("type", kPropertyTypeString, std::string("auto"))}),
        [this](const PropertyList& props) -> ReturnValue {
            if (!handwriting_) return false;
            std::string error;
            bool queued = false;
            {
                DisplayLockGuard lock(this);
                error = handwriting_->Start(props["text"].value<std::string>(),
                                           props["type"].value<std::string>(), &queued);
            }
            if (!error.empty()) return error;
            if (!SetMode(Mode::Writing)) return false;
            auto* result = cJSON_CreateObject();
            cJSON_AddStringToObject(result, "status", queued ? "queued" : "started");
            cJSON_AddStringToObject(result, "text", props["text"].value<std::string>().c_str());
            return result;
        });
    mcp.AddTool("self.screen.writing_control",
        "控制当前写字演示：重写/replay，暂停/pause，继续/resume，下一个/next，上一个/previous。"
        "小朋友要求再写一次、看上一字或下一字时调用。",
        PropertyList({Property("action", kPropertyTypeString)}),
        [this](const PropertyList& props) -> ReturnValue {
            if (mode_ != Mode::Writing || !handwriting_) {
                return std::string("请先开始写字教学。");
            }
            DisplayLockGuard lock(this);
            return handwriting_->Control(props["action"].value<std::string>());
        });
}
