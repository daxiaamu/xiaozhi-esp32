#include "poetry_player.h"

#include "application.h"
#include "mcp_server.h"
#include "nicemcu_display.h"

#include <algorithm>
#include <cJSON.h>
#include <esp_http_client.h>
#include <esp_log.h>
#include <esp_timer.h>
#include <memory>

#if __has_include("poetry_server.local.h")
#include "poetry_server.local.h"
#endif
#ifndef NICEMCU_POETRY_BASE_URL
#define NICEMCU_POETRY_BASE_URL "http://homeassistant.local:8123/local/xiaozhi-poetry/"
#endif

namespace {
constexpr char kTag[] = "PoetryPlayer";
constexpr char kPoetryBase[] = NICEMCU_POETRY_BASE_URL;
static_assert(sizeof(kPoetryBase) > 1 && kPoetryBase[sizeof(kPoetryBase) - 2] == '/',
              "NICEMCU_POETRY_BASE_URL must end with a slash");
constexpr size_t kMaxJsonBytes = 32 * 1024;
constexpr size_t kMaxPoemBytes = 96 * 1024;
constexpr int kMaxPoemLines = 220;
constexpr size_t kMaxVerseBytes = 128 * 1024;
using Json = std::unique_ptr<cJSON, decltype(&cJSON_Delete)>;

std::string JsonString(const cJSON* object, const char* key) {
    auto* value = cJSON_GetObjectItemCaseSensitive(object, key);
    return cJSON_IsString(value) ? value->valuestring : "";
}

bool IsSafeId(const std::string& id) {
    return !id.empty() && id.size() <= 48 &&
        std::all_of(id.begin(), id.end(), [](char c) {
            return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_';
        });
}

std::string NormalizeTitle(std::string title) {
    if (title.rfind("《", 0) == 0 && title.size() >= 6 &&
        title.compare(title.size() - 3, 3, "》") == 0) {
        title = title.substr(3, title.size() - 6);
    }
    return title;
}

std::string IndexPath(const std::string& title) {
    uint32_t hash = 2166136261U;
    for (unsigned char byte : title) hash = (hash ^ byte) * 16777619U;
    constexpr char hex[] = "0123456789abcdef";
    std::string path = "index/";
    path += hex[(hash >> 4) & 15];
    path += hex[hash & 15];
    return path + ".json";
}
}

std::string PoetryPlayer::Download(const std::string& relative_path, size_t max_bytes) {
    // A verse often arrives in one TCP burst followed by a remote close.
    // Keep reads and teardown on the same task, including on early returns.
    const std::string url = std::string(kPoetryBase) + relative_path;
    esp_http_client_config_t config = {};
    config.url = url.c_str();
    config.timeout_ms = 5000;
    config.disable_auto_redirect = true;
    config.buffer_size = 2048;
    std::unique_ptr<esp_http_client, decltype(&esp_http_client_cleanup)> http(
        esp_http_client_init(&config), &esp_http_client_cleanup);
    if (!http || esp_http_client_open(http.get(), 0) != ESP_OK) return {};
    const auto length = esp_http_client_fetch_headers(http.get());
    if (length < 0 || length > static_cast<int64_t>(max_bytes) ||
        esp_http_client_get_status_code(http.get()) != 200) {
        return {};
    }
    const size_t expected = static_cast<size_t>(length);
    std::string data;
    if (expected) data.reserve(expected);
    char buffer[512];
    while (!expected || data.size() < expected) {
        const int read = esp_http_client_read(http.get(), buffer, sizeof(buffer));
        if (read < 0 || data.size() + static_cast<size_t>(read) > max_bytes) {
            return {};
        }
        if (read == 0) break;
        data.append(buffer, read);
    }
    if ((expected && data.size() != expected) ||
        !esp_http_client_is_complete_data_received(http.get())) return {};
    return data;
}

std::optional<PoetryPlayer::Job> PoetryPlayer::LoadPoem(
    const std::string& title, int line, bool pinyin, bool follow) {
    const auto requested = NormalizeTitle(title);
    std::string id;
    if (requested.empty()) {
        id = last_id_;
    } else {
        const auto index_data = Download(IndexPath(requested), kMaxJsonBytes);
        Json index(cJSON_Parse(index_data.c_str()), &cJSON_Delete);
        auto* names = cJSON_GetObjectItemCaseSensitive(index.get(), "names");
        auto* matches = cJSON_GetObjectItemCaseSensitive(names, requested.c_str());
        if (cJSON_IsArray(matches)) {
            id = JsonString(cJSON_GetArrayItem(matches, 0), "id");
        }

        if (id.empty()) {
            // A version-one server has no lookup index.
            const auto catalog_data = Download("catalog.json", kMaxJsonBytes);
            Json catalog(cJSON_Parse(catalog_data.c_str()), &cJSON_Delete);
            auto* poems = cJSON_GetObjectItemCaseSensitive(catalog.get(), "poems");
            cJSON* entry = nullptr;
            cJSON_ArrayForEach(entry, poems) {
                const auto candidate_id = JsonString(entry, "id");
                bool match = requested == JsonString(entry, "title") || requested == candidate_id;
                cJSON* alias = nullptr;
                cJSON_ArrayForEach(alias, cJSON_GetObjectItemCaseSensitive(entry, "aliases")) {
                    if (cJSON_IsString(alias) && requested == alias->valuestring) match = true;
                }
                if (match && IsSafeId(candidate_id)) {
                    id = candidate_id;
                    break;
                }
            }
        }
    }
    if (!IsSafeId(id)) return std::nullopt;
    const auto poem_data = Download(id + ".json", kMaxPoemBytes);
    Json poem(cJSON_Parse(poem_data.c_str()), &cJSON_Delete);
    if (!poem || JsonString(poem.get(), "id") != id) return std::nullopt;
    auto* lines = cJSON_GetObjectItemCaseSensitive(poem.get(), "lines");
    const int count = cJSON_GetArraySize(lines);
    if (!cJSON_IsArray(lines) || count <= 0 || count > kMaxPoemLines || line > count) return std::nullopt;
    Job job;
    job.id = id;
    job.title = JsonString(poem.get(), "title");
    job.author = JsonString(poem.get(), "dynasty") + " · " + JsonString(poem.get(), "author");
    job.show_pinyin = pinyin;
    job.follow = follow;
    cJSON* verse = nullptr;
    cJSON_ArrayForEach(verse, lines) {
        Verse item;
        item.text = JsonString(verse, "text");
        item.pinyin = JsonString(verse, "pinyin");
        item.numeric_pinyin = JsonString(verse, "numeric");
        item.audio = "audio/" + id + "/" + std::to_string(job.verses.size()+1) + ".ogg";
        if (item.text.empty() || item.pinyin.empty() || item.numeric_pinyin.empty() ||
            JsonString(verse, "audio") != item.audio) return std::nullopt;
        job.verses.push_back(std::move(item));
    }
    job.first = line > 0 ? line - 1 : 0;
    job.last = line > 0 ? line : job.verses.size();
    last_id_ = id;
    return job;
}

void PoetryPlayer::RegisterTools() {
    if (xTaskCreate([](void* arg) { static_cast<PoetryPlayer*>(arg)->Run(); },
                    "poetry_audio", 8192, this, 4, &task_) != pdPASS) {
        ESP_LOGE(kTag, "Unable to start poetry player");
        return;
    }
    auto& mcp = McpServer::GetInstance();
    mcp.AddTool("self.education.list_poems",
        "分页查看古诗文朗读库，包含小学必背、初中必背、唐诗三百首、宋词三百首。group 选 all、primary、junior、tang 或 song，page 从1开始。每页20篇。",
        PropertyList({Property("group", kPropertyTypeString, std::string("all")),
                      Property("page", kPropertyTypeInteger, 1, 1, 1000)}), [](const PropertyList& props) -> ReturnValue {
            const auto group = props["group"].value<std::string>();
            const int page = props["page"].value<int>();
            if (group != "all" && group != "primary" && group != "junior" && group != "tang" && group != "song") {
                return std::string("古诗分类有误。");
            }
            auto data = Download("lists/" + group + "_" + std::to_string(page) + ".json", kMaxJsonBytes);
            if (data.empty() && group == "all" && page == 1) data = Download("catalog.json", kMaxJsonBytes);
            auto* root = cJSON_Parse(data.c_str());
            if (!root) return std::string("古诗资源服务器暂时无法访问。");
            return root;
        });
    mcp.AddTool("self.education.recite_poem",
        "儿童古诗词及古文朗读专用工具，使用逐字指定拼音的预制音频。"
        "用户要求背诵、朗读或教读古诗时优先调用；工具成功后只作一句简短确认，"
        "由设备自己播放，请勿再用普通TTS复述诗句。title 填诗名或首句，空字符串表示重复上次。"
        "line 为0时读整首，为1及以上时只读对应诗句；pinyin 控制屏幕显示拼音；"
        "follow 为true时每句后留约3秒供小朋友跟读。若找不到古诗，说明资源库暂无该诗，不能假称已播放。",
        PropertyList({Property("title", kPropertyTypeString, std::string("")),
                      Property("line", kPropertyTypeInteger, 0, 0, kMaxPoemLines),
                      Property("pinyin", kPropertyTypeBoolean, true),
                      Property("follow", kPropertyTypeBoolean, false)}),
        [this](const PropertyList& props) -> ReturnValue {
            auto job = LoadPoem(props["title"].value<std::string>(),
                               props["line"].value<int>(),
                               props["pinyin"].value<bool>(), props["follow"].value<bool>());
            if (!job) {
                return std::string("资源库没有该古诗、指定诗句有误，或暂时无法连接服务器。请查看古诗列表。");
            }
            auto* result = cJSON_CreateObject();
            cJSON_AddStringToObject(result, "status", "queued");
            cJSON_AddStringToObject(result, "title", job->title.c_str());
            cJSON_AddNumberToObject(result, "first_line", job->first+1);
            cJSON_AddNumberToObject(result, "last_line", job->last);
            job->generation = generation_.fetch_add(1) + 1;
            Application::GetInstance().CancelLocalPlayback();
            {
                std::lock_guard<std::mutex> lock(mutex_);
                pending_ = std::move(job);
            }
            xTaskNotifyGive(task_);
            return result;
        });
    mcp.AddTool("self.education.stop_poem",
        "停止正在朗读的古诗，并取消还未播放的朗读请求。",
        PropertyList(), [this](const PropertyList&) -> ReturnValue {
            generation_.fetch_add(1);
            {
                std::lock_guard<std::mutex> lock(mutex_);
                pending_.reset();
            }
            Application::GetInstance().CancelLocalPlayback();
            return true;
        });
}

void PoetryPlayer::Run() {
    for (;;) {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        std::optional<Job> job;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            job = std::move(pending_);
            pending_.reset();
        }
        if (job) Play(*job);
    }
}

bool PoetryPlayer::WaitForPlaybackSlot(uint32_t generation) {
    auto& app = Application::GetInstance();
    // Speaking already gates playback. Only allow a short lead-in if the tool
    // arrived before the cloud acknowledgement started.
    if (app.GetDeviceState() != kDeviceStateSpeaking) vTaskDelay(pdMS_TO_TICKS(300));
    const int64_t deadline = esp_timer_get_time() + 20000000;
    while (IsCurrent(generation) && esp_timer_get_time() < deadline) {
        const auto state = app.GetDeviceState();
        // The last syllable of the acknowledgement may briefly trigger VAD.
        // Wait until quiet and let BeginLocalPlayback recheck on the main task.
        if ((state == kDeviceStateIdle || state == kDeviceStateListening) &&
            app.GetAudioService().IsPlaybackIdle() && !app.IsVoiceDetected()) {
            auto result = std::make_shared<std::atomic<int>>(0);
            app.Schedule([this, generation, result, &app]() {
                int expected = 0;
                if (!result->compare_exchange_strong(expected, -2)) return;
                const bool started = IsCurrent(generation) && app.BeginLocalPlayback();
                result->store(started ? 1 : -1);
            });
            const int64_t wait_until = esp_timer_get_time() + 6000000;
            while ((result->load() == 0 || result->load() == -2) &&
                   esp_timer_get_time() < wait_until) {
                vTaskDelay(pdMS_TO_TICKS(25));
            }
            int expected = 0;
            result->compare_exchange_strong(expected, -1);
            if (result->load() == 1) return true;
            // If the main task has already claimed the request, let it finish
            // rather than accidentally start a second local playback.
            while (result->load() == -2) vTaskDelay(pdMS_TO_TICKS(25));
            if (result->load() == 1) return true;
        }
        vTaskDelay(pdMS_TO_TICKS(40));
    }
    return false;
}

void PoetryPlayer::ShowError(uint32_t generation, const std::string& message) {
    Application::GetInstance().Schedule([this, generation, message]() {
        if (IsCurrent(generation)) display_->ShowPoetryError(message);
    });
}

void PoetryPlayer::Play(Job& job) {
    if (!IsCurrent(job.generation)) return;
    auto valid_clip = [](const std::string& clip) {
        return clip.size() >= 32 && clip.compare(0, 4, "OggS") == 0 &&
            clip.find("OpusHead") != std::string::npos;
    };
    auto clip = Download(job.verses[job.first].audio, kMaxVerseBytes);
    if (!IsCurrent(job.generation)) return;
    if (!valid_clip(clip)) {
        ShowError(job.generation, "古诗朗读音频无法加载，请稍后再试。");
        return;
    }
    if (!WaitForPlaybackSlot(job.generation)) {
        if (IsCurrent(job.generation)) {
            auto& app = Application::GetInstance();
            ESP_LOGW(kTag, "Timed out waiting for quiet audio, state=%d, vad=%d",
                     static_cast<int>(app.GetDeviceState()), app.IsVoiceDetected());
            ShowError(job.generation, "暂时无法开始朗读，请再试一次。");
        }
        return;
    }
    auto& app = Application::GetInstance();
    auto& audio = app.GetAudioService();
    auto keep_playing = [this, generation = job.generation, &app]() {
        return IsCurrent(generation) && app.IsLocalPlaybackActive();
    };
    ESP_LOGI(kTag, "Playing %s, verses %u-%u", job.id.c_str(), static_cast<unsigned>(job.first+1),
             static_cast<unsigned>(job.last));
    for (size_t index = job.first; index < job.last && keep_playing(); ++index) {
        const auto& verse = job.verses[index];
        if (index != job.first) {
            clip = Download(verse.audio, kMaxVerseBytes);
            if (!keep_playing()) break;
            if (!valid_clip(clip)) {
                ShowError(job.generation, "古诗朗读音频无法加载，请稍后再试。");
                break;
            }
        }
        auto ready = std::make_shared<std::atomic<bool>>(false);
        app.Schedule([this, generation = job.generation, title = job.title, author = job.author,
                      text = verse.text, pinyin = job.show_pinyin ? verse.pinyin : "",
                      numeric = verse.numeric_pinyin, index, total = job.verses.size(), ready, &app]() {
            if (IsCurrent(generation) && app.IsLocalPlaybackActive()) {
                display_->ShowPoetryLine(title, author, text, pinyin, numeric, index+1, total);
            }
            ready->store(true);
        });
        while (!ready->load() && keep_playing()) vTaskDelay(pdMS_TO_TICKS(25));
        if (!keep_playing()) break;
        audio.ResetDecoder();
        audio.PlaySound(clip, keep_playing);
        while (!audio.IsPlaybackIdle() && keep_playing()) vTaskDelay(pdMS_TO_TICKS(25));
        if (job.follow && index + 1 < job.last) {
            for (int i = 0; i < 30 && keep_playing(); ++i) vTaskDelay(pdMS_TO_TICKS(100));
        }
    }
    if (keep_playing()) {
        app.Schedule([this, generation = job.generation, &app]() {
            if (!IsCurrent(generation) || !app.IsLocalPlaybackActive()) return;
            app.EndLocalPlayback();
        });
        ESP_LOGI(kTag, "Poetry playback completed");
    }
}
