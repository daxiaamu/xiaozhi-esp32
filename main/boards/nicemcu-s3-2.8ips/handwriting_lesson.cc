#include "handwriting_lesson.h"

#include "assets.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace {
constexpr int kWidth = 320;
constexpr int kCanvasHeight = 184;
constexpr int kLettersPerPage = 8;
constexpr int kMaxCharacters = 24;

uint32_t Read32(const uint8_t* p) {
    return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) |
           (static_cast<uint32_t>(p[2]) << 16) | (static_cast<uint32_t>(p[3]) << 24);
}
}

HandwritingLesson::HandwritingLesson(lv_obj_t* parent, const lv_font_t* font) {
    view_ = lv_obj_create(parent);
    lv_obj_remove_style_all(view_);
    lv_obj_set_size(view_, kWidth, 240);
    lv_obj_center(view_);
    lv_obj_set_style_bg_color(view_, lv_color_hex(0xf8f6ec), 0);
    lv_obj_set_style_bg_opa(view_, LV_OPA_COVER, 0);
    lv_obj_remove_flag(view_, LV_OBJ_FLAG_SCROLLABLE);

    title_ = lv_label_create(view_);
    lv_obj_set_width(title_, kWidth - 16);
    lv_label_set_long_mode(title_, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_align(title_, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_color(title_, lv_color_hex(0x213547), 0);
    lv_obj_align(title_, LV_ALIGN_TOP_MID, 0, 7);

    canvas_ = lv_obj_create(view_);
    lv_obj_remove_style_all(canvas_);
    lv_obj_set_size(canvas_, kWidth, kCanvasHeight);
    lv_obj_align(canvas_, LV_ALIGN_TOP_MID, 0, 30);
    lv_obj_remove_flag(canvas_, LV_OBJ_FLAG_SCROLLABLE);

    progress_ = lv_label_create(view_);
    lv_obj_set_style_text_color(progress_, lv_color_hex(0x586b72), 0);
    lv_obj_align(progress_, LV_ALIGN_BOTTOM_MID, 0, -4);
    SetFont(font);
    timer_ = lv_timer_create([](lv_timer_t* timer) {
        static_cast<HandwritingLesson*>(lv_timer_get_user_data(timer))->Tick();
    }, 35, this);
    lv_timer_pause(timer_);
    lv_obj_add_flag(view_, LV_OBJ_FLAG_HIDDEN);
}

HandwritingLesson::~HandwritingLesson() {
    if (timer_) {
        lv_timer_delete(timer_);
    }
    if (view_) {
        lv_obj_delete(view_);
    }
}

void HandwritingLesson::SetFont(const lv_font_t* font) {
    lv_obj_set_style_text_font(title_, font, 0);
    lv_obj_set_style_text_font(progress_, font, 0);
}

std::vector<uint32_t> HandwritingLesson::DecodeText(const std::string& text) {
    std::vector<uint32_t> result;
    for (size_t i = 0; i < text.size();) {
        const auto first = static_cast<uint8_t>(text[i++]);
        uint32_t value = first;
        int continuation = 0;
        if ((first & 0xe0) == 0xc0) {
            value = first & 0x1f;
            continuation = 1;
        } else if ((first & 0xf0) == 0xe0) {
            value = first & 0x0f;
            continuation = 2;
        } else if ((first & 0xf8) == 0xf0) {
            value = first & 0x07;
            continuation = 3;
        } else if (first >= 0x80) {
            return {};
        }
        while (continuation--) {
            if (i == text.size() || (static_cast<uint8_t>(text[i]) & 0xc0) != 0x80) {
                return {};
            }
            value = (value << 6) | (static_cast<uint8_t>(text[i++]) & 0x3f);
        }
        result.push_back(value);
    }
    return result;
}

HandwritingLesson::Glyph HandwritingLesson::Hanzi(uint32_t character) {
    void* raw = nullptr;
    size_t size = 0;
    if (!Assets::GetInstance().GetAssetData("hanzi_strokes.bin", raw, size) || size < 8) {
        return {};
    }
    const auto* data = static_cast<const uint8_t*>(raw);
    if (std::memcmp(data, "HZST", 4) != 0) {
        return {};
    }
    const size_t count = Read32(data + 4);
    if (count > (size - 8) / 8) {
        return {};
    }
    size_t low = 0, high = count;
    while (low < high) {
        const size_t mid = low + (high - low) / 2;
        if (Read32(data + 8 + mid * 8) < character) low = mid + 1;
        else high = mid;
    }
    if (low == count || Read32(data + 8 + low * 8) != character) {
        return {};
    }
    const size_t payload = 8 + count * 8;
    const size_t offset = Read32(data + 12 + low * 8);
    const size_t end_offset = low + 1 < count ? Read32(data + 12 + (low + 1) * 8)
                                             : size - payload;
    if (offset >= end_offset || end_offset > size - payload) {
        return {};
    }
    size_t pos = payload + offset;
    const size_t end = payload + end_offset;
    const size_t stroke_count = data[pos++];
    Glyph glyph;
    for (size_t i = 0; i < stroke_count; ++i) {
        if (pos >= end) return {};
        const size_t point_count = data[pos++];
        if (!point_count || point_count > (end - pos) / 2) return {};
        Stroke stroke;
        for (size_t j = 0; j < point_count; ++j) {
            stroke.push_back({data[pos], data[pos + 1]});
            pos += 2;
        }
        glyph.push_back(std::move(stroke));
    }
    return glyph;
}

// Common unjoined manuscript letter forms, on a 0..100 writing grid.
// Capitals occupy the top/middle zones; lowercase descenders reach the bottom.
HandwritingLesson::Glyph HandwritingLesson::LatinBase(char letter) {
    switch (letter) {
        case 'A': return {{{50,10},{15,75}},{{50,10},{85,75}},{{29,51},{71,51}}};
        case 'B': return {{{26,10},{24,75}},
                          {{26,10},{48,10},{67,14},{77,24},{75,34},{65,40},{49,42},{24,42},
                           {49,42},{69,45},{81,55},{81,64},{69,72},{48,75},{24,75}}};
        case 'C': return {{{83,19},{68,10},{43,10},{24,22},{14,43},{23,64},{43,75},{68,75},{83,65}}};
        case 'D': return {{{20,10},{20,75}},{{20,10},{50,10},{74,24},{84,42},{74,62},{50,75},{20,75}}};
        case 'E': return {{{20,10},{20,75}},{{20,10},{82,10}},{{20,42},{70,42}},{{20,75},{82,75}}};
        case 'F': return {{{20,10},{20,75}},{{20,10},{82,10}},{{20,42},{70,42}}};
        case 'G': return {{{83,19},{68,10},{43,10},{24,22},{14,43},{23,64},{43,75},{68,75},{82,65},{82,45},{55,45}}};
        case 'H': return {{{18,10},{18,75}},{{82,10},{82,75}},{{18,42},{82,42}}};
        case 'I': return {{{50,10},{50,75}},{{23,10},{77,10}},{{23,75},{77,75}}};
        case 'J': return {{{77,10},{77,58},{68,72},{50,76},{33,70},{26,60}},{{49,10},{91,10}}};
        case 'K': return {{{18,10},{18,75}},{{82,10},{18,47}},{{48,32},{84,75}}};
        case 'L': return {{{20,10},{20,75},{85,75}}};
        case 'M': return {{{12,10},{12,75}},{{12,10},{50,55},{88,10}},{{88,10},{88,75}}};
        case 'N': return {{{18,10},{18,75}},{{18,10},{82,75}},{{82,10},{82,75}}};
        case 'O': return {{{50,10},{29,14},{16,30},{14,49},{24,66},{42,75},{62,75},{80,64},{87,45},{82,25},{68,14},{50,10}}};
        case 'P': return {{{20,10},{20,75}},{{20,10},{57,10},{80,22},{80,37},{58,49},{20,49}}};
        case 'Q': return {{{50,10},{29,14},{16,30},{14,49},{24,66},{42,75},{62,75},{80,64},{87,45},{82,25},{68,14},{50,10}},
                          {{55,56},{88,82}}};
        case 'R': return {{{20,10},{20,75}},{{20,10},{57,10},{80,22},{80,37},{58,48},{20,48}},{{50,48},{86,75}}};
        case 'S': return {{{82,20},{69,11},{46,10},{24,18},{20,30},{32,40},{65,47},{80,57},{77,68},{60,76},{34,74},{18,64}}};
        case 'T': return {{{12,10},{88,10}},{{50,10},{50,75}}};
        case 'U': return {{{18,10},{18,53},{25,68},{40,75},{60,75},{76,67},{82,53},{82,10}}};
        case 'V': return {{{12,10},{50,75},{88,10}}};
        case 'W': return {{{8,10},{28,75},{50,30},{72,75},{92,10}}};
        case 'X': return {{{15,10},{85,75}},{{85,10},{15,75}}};
        case 'Y': return {{{15,10},{50,43},{85,10}},{{50,43},{50,75}}};
        case 'Z': return {{{15,10},{85,10},{15,75},{85,75}}};
        case 'a': return {{{73,44},{56,39},{36,40},{22,50},{20,61},{30,72},{49,76},{66,70},{75,59},{73,44}},
                          {{75,40},{75,75}}};
        case 'b': return {{{23,10},{23,75}},{{23,49},{39,40},{57,40},{74,49},{79,61},{70,72},{53,76},{35,72},{23,65}}};
        case 'c': return {{{78,46},{62,39},{43,40},{27,47},{21,60},{29,71},{48,76},{66,73},{78,67}}};
        case 'd': return {{{75,46},{59,39},{40,40},{25,50},{22,61},{31,72},{49,76},{66,70},{75,60}},
                          {{75,10},{75,75}}};
        case 'e': return {{{23,57},{77,57},{75,46},{59,40},{41,40},{26,48},{21,60},{30,72},{49,76},{68,72},{78,66}}};
        case 'f': return {{{72,13},{55,10},{43,17},{40,30},{40,75}},{{21,41},{70,41}}};
        case 'g': return {{{73,44},{56,39},{36,40},{22,50},{20,61},{30,72},{49,76},{66,70},{75,59}},
                          {{75,40},{75,84},{69,94},{56,98},{39,96},{27,89}}};
        case 'h': return {{{23,10},{23,75}},{{23,50},{39,40},{56,40},{70,48},{75,60},{75,75}}};
        case 'i': return {{{50,40},{50,75}},{{50,25},{50,26}}};
        case 'j': return {{{62,40},{62,87},{54,96},{42,98},{30,93}},{{62,25},{62,26}}};
        case 'k': return {{{24,10},{24,75}},{{75,40},{24,59}},{{48,50},{79,75}}};
        case 'l': return {{{50,10},{50,75}}};
        case 'm': return {{{14,40},{14,75}},{{14,50},{27,40},{39,40},{50,49},{50,75}},
                          {{50,50},{63,40},{75,40},{86,49},{86,75}}};
        case 'n': return {{{23,40},{23,75}},{{23,50},{39,40},{56,40},{70,48},{75,60},{75,75}}};
        case 'o': return {{{50,39},{33,42},{23,50},{20,61},{30,72},{49,76},{67,72},{78,62},{78,51},{67,43},{50,39}}};
        case 'p': return {{{23,40},{23,98}},{{23,49},{39,40},{57,40},{74,49},{79,61},{70,72},{53,76},{35,72},{23,65}}};
        case 'q': return {{{75,46},{59,39},{40,40},{25,50},{22,61},{31,72},{49,76},{66,70},{75,60}},
                          {{75,40},{75,98}}};
        case 'r': return {{{24,40},{24,75}},{{24,51},{38,42},{53,40},{67,45}}};
        case 's': return {{{76,46},{61,40},{42,40},{27,46},{28,54},{45,59},{64,61},{76,67},{66,74},{46,76},{27,71}}};
        case 't': return {{{46,18},{46,64},{52,73},{64,75},{75,69}},{{21,40},{72,40}}};
        case 'u': return {{{24,40},{24,61},{29,70},{41,76},{56,76},{74,66}},{{74,40},{74,75}}};
        case 'v': return {{{18,40},{50,75},{82,40}}};
        case 'w': return {{{10,40},{28,75},{50,50},{72,75},{90,40}}};
        case 'x': return {{{21,40},{79,75}},{{79,40},{21,75}}};
        case 'y': return {{{21,40},{51,75}},{{80,40},{50,77},{40,91},{28,98}}};
        case 'z': return {{{20,40},{80,40},{20,75},{80,75}}};
        default: return {};
    }
}

HandwritingLesson::Stroke HandwritingLesson::SmoothLatinStroke(const Stroke& stroke) {
    // Smooth handwritten curves with a cubic Hermite spline. At deliberately
    // sharp corners (e.g. Z, A, W, or a tone mark) keep the original corner.
    if (stroke.size() < 3) return stroke;
    struct Vector { float x, y; };
    auto difference = [](Point a, Point b) -> Vector {
        return {static_cast<float>(b.x - a.x), static_cast<float>(b.y - a.y)};
    };
    auto tangent = [&](size_t i, Vector segment) -> Vector {
        if (i == 0 || i + 1 == stroke.size()) return segment;
        auto before = difference(stroke[i-1], stroke[i]);
        auto after = difference(stroke[i], stroke[i+1]);
        const float magnitudes = std::hypot(before.x, before.y) *
                                 std::hypot(after.x, after.y);
        if (magnitudes == 0 ||
            before.x * after.x + before.y * after.y < magnitudes * 0.35f) {
            return segment;
        }
        return {(before.x + after.x) * 0.5f, (before.y + after.y) * 0.5f};
    };
    Stroke smooth{stroke.front()};
    for (size_t i = 1; i < stroke.size(); ++i) {
        auto a = stroke[i-1];
        auto b = stroke[i];
        auto segment = difference(a, b);
        const auto m0 = tangent(i-1, segment);
        const auto m1 = tangent(i, segment);
        const int samples = std::max(2, static_cast<int>(std::hypot(segment.x, segment.y) / 2));
        for (int j = 1; j <= samples; ++j) {
            const float t = static_cast<float>(j) / samples;
            const float t2 = t * t;
            const float t3 = t2 * t;
            const float h00 = 2*t3 - 3*t2 + 1;
            const float h10 = t3 - 2*t2 + t;
            const float h01 = -2*t3 + 3*t2;
            const float h11 = t3 - t2;
            Point p{
                static_cast<int16_t>(std::lround(h00*a.x + h10*m0.x + h01*b.x + h11*m1.x)),
                static_cast<int16_t>(std::lround(h00*a.y + h10*m0.y + h01*b.y + h11*m1.y)),
            };
            if (p.x != smooth.back().x || p.y != smooth.back().y) smooth.push_back(p);
        }
    }
    return smooth;
}

HandwritingLesson::Glyph HandwritingLesson::Latin(uint32_t character) {
    if (character < 128) {
        return LatinBase(static_cast<char>(character));
    }
    // Precomposed Hanyu Pinyin vowels; tone marks are written last.
    struct Accent { uint32_t code; char base; int tone; bool umlaut; };
    static constexpr Accent accents[] = {
        {0x0101,'a',1,false},{0x00e1,'a',2,false},{0x01ce,'a',3,false},{0x00e0,'a',4,false},
        {0x0113,'e',1,false},{0x00e9,'e',2,false},{0x011b,'e',3,false},{0x00e8,'e',4,false},
        {0x012b,'i',1,false},{0x00ed,'i',2,false},{0x01d0,'i',3,false},{0x00ec,'i',4,false},
        {0x014d,'o',1,false},{0x00f3,'o',2,false},{0x01d2,'o',3,false},{0x00f2,'o',4,false},
        {0x016b,'u',1,false},{0x00fa,'u',2,false},{0x01d4,'u',3,false},{0x00f9,'u',4,false},
        {0x00fc,'u',0,true},{0x01d6,'u',1,true},{0x01d8,'u',2,true},{0x01da,'u',3,true},{0x01dc,'u',4,true},
        {0x0100,'A',1,false},{0x00c1,'A',2,false},{0x01cd,'A',3,false},{0x00c0,'A',4,false},
        {0x0112,'E',1,false},{0x00c9,'E',2,false},{0x011a,'E',3,false},{0x00c8,'E',4,false},
        {0x012a,'I',1,false},{0x00cd,'I',2,false},{0x01cf,'I',3,false},{0x00cc,'I',4,false},
        {0x014c,'O',1,false},{0x00d3,'O',2,false},{0x01d1,'O',3,false},{0x00d2,'O',4,false},
        {0x016a,'U',1,false},{0x00da,'U',2,false},{0x01d3,'U',3,false},{0x00d9,'U',4,false},
        {0x00dc,'U',0,true},{0x01d5,'U',1,true},{0x01d7,'U',2,true},{0x01d9,'U',3,true},{0x01db,'U',4,true},
    };
    for (const auto& accent : accents) {
        if (accent.code != character) continue;
        auto glyph = LatinBase(accent.base);
        if (accent.base == 'i' && accent.tone) glyph.pop_back();
        const bool upper = accent.base >= 'A' && accent.base <= 'Z';
        const int16_t dot_y = upper ? 2 : 27;
        if (accent.umlaut) {
            glyph.push_back({{39,dot_y},{39,static_cast<int16_t>(dot_y + 1)}});
            glyph.push_back({{61,dot_y},{61,static_cast<int16_t>(dot_y + 1)}});
        }
        const int16_t y = upper ? -5 : (accent.umlaut ? 11 : 23);
        switch (accent.tone) {
            case 1: glyph.push_back({{34,y},{66,y}}); break;
            case 2: glyph.push_back({{36,static_cast<int16_t>(y+6)},{64,static_cast<int16_t>(y-6)}}); break;
            case 3: glyph.push_back({{33,static_cast<int16_t>(y-5)},{50,static_cast<int16_t>(y+6)},{67,static_cast<int16_t>(y-5)}}); break;
            case 4: glyph.push_back({{36,static_cast<int16_t>(y-6)},{64,static_cast<int16_t>(y+6)}}); break;
        }
        return glyph;
    }
    return {};
}

std::string HandwritingLesson::Start(const std::string& text, const std::string& type, bool* queued) {
    if (queued) *queued = false;
    const auto characters = DecodeText(text);
    if (characters.empty() || characters.size() > kMaxCharacters) {
        return "请选择 1 至 24 个字符进行写字教学。";
    }
    const bool hanzi = type == "hanzi" || (type == "auto" &&
        std::any_of(characters.begin(), characters.end(), [](uint32_t c) { return c >= 0x3400; }));
    if (type != "auto" && type != "hanzi" && type != "pinyin" &&
        type != "letter" && type != "word") {
        return "教学类型应为 hanzi、pinyin、letter 或 word。";
    }
    std::vector<Page> pages;
    Page page;
    bool has_strokes = false;
    for (const auto character : characters) {
        const bool space = character == ' ' || character == '\n' || character == '\t';
        if (hanzi && space) continue;
        Glyph glyph = space ? Glyph{} : (hanzi ? Hanzi(character) : Latin(character));
        if (!space && glyph.empty()) {
            char unicode[24];
            std::snprintf(unicode, sizeof(unicode), "U+%04lX", static_cast<unsigned long>(character));
            return std::string("没有此字符的准确笔顺数据：") + unicode;
        }
        has_strokes = has_strokes || !glyph.empty();
        page.glyphs.push_back(std::move(glyph));
        if (hanzi || page.glyphs.size() == kLettersPerPage) {
            pages.push_back(std::move(page));
            page = {};
        }
    }
    if (!page.glyphs.empty()) pages.push_back(std::move(page));
    if (!has_strokes) return "请输入要教学的汉字、拼音或英文。";
    Lesson lesson{std::move(pages), text, hanzi, !hanzi && type != "pinyin"};
    if (playing_ && HasLesson()) {
        if (pending_lessons_.size() >= 8) {
            return "已有多项等待书写，请先看完当前演示。";
        }
        pending_lessons_.push_back(std::move(lesson));
        if (queued) *queued = true;
        return {};
    }
    Cancel();
    BeginLesson(std::move(lesson));
    return {};
}

void HandwritingLesson::BeginLesson(Lesson lesson) {
    pages_ = std::move(lesson.pages);
    text_ = std::move(lesson.text);
    hanzi_ = lesson.hanzi;
    slanted_ = lesson.slanted;
    page_ = 0;
    lv_label_set_text(title_, text_.c_str());
    RenderPage();
    playing_ = true;
    lv_timer_resume(timer_);
}

bool HandwritingLesson::BeginNextLesson() {
    if (pending_lessons_.empty()) return false;
    auto next = std::move(pending_lessons_.front());
    pending_lessons_.pop_front();
    BeginLesson(std::move(next));
    return true;
}

void HandwritingLesson::AddGuideLine(Point from, Point to) {
    guides_.push_back({{from.x, from.y}, {to.x, to.y}});
    auto* line = lv_line_create(canvas_);
    lv_obj_set_pos(line, 0, 0);
    lv_line_set_points(line, guides_.back().data(), guides_.back().size());
    lv_obj_set_style_line_width(line, 1, 0);
    lv_obj_set_style_line_color(line, lv_color_hex(0xb4c4ba), 0);
}

void HandwritingLesson::RenderPage() {
    lv_obj_clean(canvas_);
    pen_tip_ = nullptr;
    strokes_.clear();
    guides_.clear();
    stroke_ = point_ = 0;
    pause_ = 0;
    if (hanzi_) {
        constexpr int left = 73, top = 5, side = 174, right = left + side, bottom = top + side;
        AddGuideLine({left,top},{right,top});
        AddGuideLine({right,top},{right,bottom});
        AddGuideLine({right,bottom},{left,bottom});
        AddGuideLine({left,bottom},{left,top});
        AddGuideLine({left,top+side/2},{right,top+side/2});
        AddGuideLine({left+side/2,top},{left+side/2,bottom});
        AddGuideLine({left,top},{right,bottom});
        AddGuideLine({right,top},{left,bottom});
    } else {
        for (int y : {32, 78, 132, 170}) {
            AddGuideLine({10,static_cast<int16_t>(y)},{310,static_cast<int16_t>(y)});
        }
    }
    const auto& glyphs = pages_[page_].glyphs;
    const int cell = std::min(100, 300 / static_cast<int>(glyphs.size()));
    const int horizontal_start = (kWidth - cell * static_cast<int>(glyphs.size())) / 2;
    for (size_t index = 0; index < glyphs.size(); ++index) {
        for (const auto& original : glyphs[index]) {
            const auto source = hanzi_ ? original : SmoothLatinStroke(original);
            Drawing drawing;
            auto transform = [&](Point p) -> lv_point_precise_t {
                if (hanzi_) {
                    return {73 + p.x * 174 / 255, 5 + p.y * 174 / 255};
                }
                const int lean = slanted_ ? (75 - p.y) * cell / 670 : 0;
                return {horizontal_start + static_cast<int>(index) * cell + p.x * cell / 100 + lean,
                        16 + p.y * 154 / 100};
            };
            drawing.points.push_back(transform(source.front()));
            for (size_t i = 1; i < source.size(); ++i) {
                auto a = transform(source[i-1]);
                auto b = transform(source[i]);
                const int dx = static_cast<int>(b.x - a.x), dy = static_cast<int>(b.y - a.y);
                const int steps = std::max(1, std::max(std::abs(dx), std::abs(dy)) / 3);
                for (int step = 1; step <= steps; ++step) {
                    drawing.points.push_back({a.x + dx * step / steps, a.y + dy * step / steps});
                }
            }
            if (drawing.points.size() == 1) {
                auto p = drawing.points.front();
                drawing.points.push_back({p.x,p.y+1});
            }
            strokes_.push_back(std::move(drawing));
        }
    }
    const int line_width = hanzi_ ? 8 : std::max(3, std::min(6, cell / 10));
    for (auto& stroke : strokes_) {
        auto* ghost = lv_line_create(canvas_);
        lv_obj_set_pos(ghost, 0, 0);
        lv_line_set_points(ghost, stroke.points.data(), stroke.points.size());
        lv_obj_set_style_line_width(ghost, line_width, 0);
        lv_obj_set_style_line_rounded(ghost, true, 0);
        lv_obj_set_style_line_color(ghost, lv_color_hex(0xcbd5ce), 0);
    }
    for (auto& stroke : strokes_) {
        stroke.line = lv_line_create(canvas_);
        lv_obj_set_pos(stroke.line, 0, 0);
        lv_line_set_points(stroke.line, stroke.points.data(), 1);
        lv_obj_set_style_line_width(stroke.line, line_width, 0);
        lv_obj_set_style_line_rounded(stroke.line, true, 0);
        lv_obj_set_style_line_color(stroke.line, lv_color_hex(0x245a72), 0);
        lv_obj_add_flag(stroke.line, LV_OBJ_FLAG_HIDDEN);
    }
    pen_tip_ = lv_obj_create(canvas_);
    lv_obj_remove_style_all(pen_tip_);
    lv_obj_set_size(pen_tip_, 9, 9);
    lv_obj_set_style_radius(pen_tip_, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(pen_tip_, lv_color_hex(0xd88039), 0);
    lv_obj_set_style_bg_opa(pen_tip_, LV_OPA_COVER, 0);
    lv_obj_add_flag(pen_tip_, LV_OBJ_FLAG_HIDDEN);
    SetProgress();
}

void HandwritingLesson::SetProgress() {
    char text[96];
    const auto current_stroke = std::min(stroke_ + 1, strokes_.size());
    std::snprintf(text, sizeof(text), "%u/%u  ·  %u/%u 笔",
                  static_cast<unsigned>(page_ + 1), static_cast<unsigned>(pages_.size()),
                  static_cast<unsigned>(current_stroke), static_cast<unsigned>(strokes_.size()));
    lv_label_set_text(progress_, text);
}

void HandwritingLesson::Tick() {
    if (!playing_ || pages_.empty()) return;
    if (pause_ > 0) {
        --pause_;
        return;
    }
    if (stroke_ >= strokes_.size()) {
        if (page_ + 1 == pages_.size()) {
            if (!BeginNextLesson()) Stop();
            return;
        }
        ++page_;
        RenderPage();
        return;
    }
    auto& drawing = strokes_[stroke_];
    lv_obj_remove_flag(drawing.line, LV_OBJ_FLAG_HIDDEN);
    point_ = std::min(point_ + 2, drawing.points.size());
    lv_line_set_points(drawing.line, drawing.points.data(), point_);
    const auto tip = drawing.points[point_ - 1];
    lv_obj_set_pos(pen_tip_, static_cast<int32_t>(tip.x) - 4, static_cast<int32_t>(tip.y) - 4);
    lv_obj_remove_flag(pen_tip_, LV_OBJ_FLAG_HIDDEN);
    if (point_ == drawing.points.size()) {
        lv_obj_add_flag(pen_tip_, LV_OBJ_FLAG_HIDDEN);
        ++stroke_;
        point_ = 0;
        pause_ = stroke_ == strokes_.size() ? 30 : 5;
        SetProgress();
    }
}

void HandwritingLesson::Stop() {
    playing_ = false;
    if (pen_tip_) lv_obj_add_flag(pen_tip_, LV_OBJ_FLAG_HIDDEN);
    lv_timer_pause(timer_);
}

void HandwritingLesson::Cancel() {
    Stop();
    pending_lessons_.clear();
}

bool HandwritingLesson::Control(const std::string& action) {
    if (!HasLesson()) return false;
    if (action == "pause") {
        Stop();
        return true;
    }
    if (action == "next" && page_ + 1 < pages_.size()) ++page_;
    else if (action == "next" && BeginNextLesson()) return true;
    else if (action == "previous" && page_ > 0) --page_;
    else if (action != "replay" && action != "resume") return false;
    if (action != "resume") {
        RenderPage();
    }
    playing_ = true;
    lv_timer_resume(timer_);
    return true;
}
