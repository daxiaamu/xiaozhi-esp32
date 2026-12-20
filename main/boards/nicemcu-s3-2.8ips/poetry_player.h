#pragma once

#include <atomic>
#include <mutex>
#include <optional>
#include <string>
#include <vector>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

class NiceMcuEyesDisplay;

class PoetryPlayer {
public:
    explicit PoetryPlayer(NiceMcuEyesDisplay* display) : display_(display) {}
    void RegisterTools();

private:
    struct Verse {
        std::string text;
        std::string pinyin;
        std::string numeric_pinyin;
        std::string audio;
    };
    struct Job {
        std::string id;
        std::string title;
        std::string author;
        std::vector<Verse> verses;
        size_t first = 0;
        size_t last = 0;
        bool show_pinyin = true;
        bool follow = false;
        uint32_t generation = 0;
    };

    static std::string Download(const std::string& relative_path, size_t max_bytes);
    std::optional<Job> LoadPoem(const std::string& title, int line, bool pinyin, bool follow);
    void Run();
    void Play(Job& job);
    bool WaitForPlaybackSlot(uint32_t generation);
    void ShowError(uint32_t generation, const std::string& message);
    bool IsCurrent(uint32_t generation) const { return generation_.load() == generation; }

    NiceMcuEyesDisplay* display_;
    TaskHandle_t task_ = nullptr;
    std::mutex mutex_;
    std::optional<Job> pending_;
    std::atomic<uint32_t> generation_{0};
    std::string last_id_;
};
