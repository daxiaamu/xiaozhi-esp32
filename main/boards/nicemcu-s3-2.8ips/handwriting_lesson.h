#pragma once

#include <lvgl.h>
#include <cstdint>
#include <deque>
#include <string>
#include <vector>

// A stroke-order demonstration on the board's display. All UI methods are
// called while the LVGL lock is held.
class HandwritingLesson {
public:
    explicit HandwritingLesson(lv_obj_t* parent, const lv_font_t* font);
    ~HandwritingLesson();
    lv_obj_t* view() const { return view_; }
    bool HasLesson() const { return !pages_.empty(); }
    std::string Start(const std::string& text, const std::string& type, bool* queued = nullptr);
    bool Control(const std::string& action);
    void Stop();
    void Cancel();
    void SetFont(const lv_font_t* font);

private:
    struct Point { int16_t x, y; };
    using Stroke = std::vector<Point>;
    using Glyph = std::vector<Stroke>;
    struct Page {
        std::vector<Glyph> glyphs;
    };
    struct Lesson {
        std::vector<Page> pages;
        std::string text;
        bool hanzi;
        bool slanted;
    };
    struct Drawing {
        std::vector<lv_point_precise_t> points;
        lv_obj_t* line = nullptr;
    };

    static Glyph Hanzi(uint32_t character);
    static Glyph Latin(uint32_t character);
    static Glyph LatinBase(char letter);
    static Stroke SmoothLatinStroke(const Stroke& stroke);
    static std::vector<uint32_t> DecodeText(const std::string& text);
    void RenderPage();
    void BeginLesson(Lesson lesson);
    bool BeginNextLesson();
    void Tick();
    void AddGuideLine(Point from, Point to);
    void SetProgress();

    lv_obj_t* view_ = nullptr;
    lv_obj_t* title_ = nullptr;
    lv_obj_t* canvas_ = nullptr;
    lv_obj_t* progress_ = nullptr;
    lv_obj_t* pen_tip_ = nullptr;
    lv_timer_t* timer_ = nullptr;
    std::vector<Page> pages_;
    std::deque<Lesson> pending_lessons_;
    std::vector<Drawing> strokes_;
    std::vector<std::vector<lv_point_precise_t>> guides_;
    std::string text_;
    bool hanzi_ = true;
    bool slanted_ = false;
    size_t page_ = 0;
    size_t stroke_ = 0;
    size_t point_ = 0;
    int pause_ = 0;
    bool playing_ = false;
};
