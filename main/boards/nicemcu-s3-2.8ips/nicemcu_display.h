#pragma once

#include "display/lcd_display.h"
#include "handwriting_lesson.h"

#include <string>
#include <vector>

class NiceMcuEyesDisplay : public SpiLcdDisplay {
public:
    using SpiLcdDisplay::SpiLcdDisplay;

    void SetupUI() override;
    void SetEmotion(const char* emotion) override;
    void SetStatus(const char* status) override;
    void ClearChatMessages() override;
    void SetTheme(Theme* theme) override;
    void ShowTouchReaction(const char* emotion, int x = 0, int y = 0);
    void EndTouchReaction();
    void RegisterDisplayTools();
    void ShowPoetryLine(const std::string& title, const std::string& author,
                        const std::string& text, const std::string& pinyin,
                        const std::string& numeric_pinyin, size_t line, size_t total);
    void ShowPoetryError(const std::string& message);

private:
    enum class Mode { Eyes, Poster, Blackboard, Writing, Poetry };
    struct Poster {
        std::string name;
        std::string path;
        const uint8_t* data = nullptr;
        size_t size = 0;
    };

    static const char* ModeName(Mode mode);
    std::vector<Poster> GetPosters(bool scan_card);
    bool MountPosterCard();
    bool ShowPoster(const std::string& name);
    bool SetMode(Mode mode);
    void UpdateOverlay();
    void SaveMode();
    void ClearTouchPosition();
    void SetBlackboard(const std::string& text);
    std::unique_ptr<LvglImage> DecodePoster(const Poster& poster);

    Mode mode_ = Mode::Eyes;
    bool conversation_active_ = false;
    std::string base_emotion_ = "neutral";
    const char* touch_emotion_ = nullptr;
    lv_obj_t* overlay_ = nullptr;
    lv_obj_t* poster_view_ = nullptr;
    lv_obj_t* blackboard_view_ = nullptr;
    lv_obj_t* blackboard_label_ = nullptr;
    lv_obj_t* poetry_view_ = nullptr;
    lv_obj_t* poetry_label_ = nullptr;
    std::unique_ptr<LvglImage> poster_image_;
    std::unique_ptr<HandwritingLesson> handwriting_;
    std::string poster_name_;
    std::string blackboard_text_;
    bool poster_card_mounted_ = false;
};
