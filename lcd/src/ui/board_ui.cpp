#include "board_ui.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>

namespace h3ui {

void Touch::init() {
    TP_Init(SCAN_DIR_DFT, &device_, &point_);
    TP_GetAdFac();
}

TouchSample Touch::sample() {
    // TP_Scan can report contact even when the coordinate read is unstable.
    point_.Xpoint = point_.Ypoint = UINT16_MAX;
    TP_Scan(0);
    const Point p{point_.Xpoint, point_.Ypoint};
    const bool down = (device_.chStatus & TP_PRESS_DOWN) != 0;
    return {down, down && Rect{0, 0, screen_w, screen_h}.contains(p), p};
}

void fill(Rect box, Color color) {
    // LCD_SetArealColor expects exclusive right and bottom edges.
    LCD_SetArealColor(box.x, box.y, box.x + box.w, box.y + box.h, color);
}

void frame(Rect box, Color color) {
    GUI_DrawRectangle(box.x, box.y, box.x + box.w - 1, box.y + box.h - 1,
                      color, DRAW_EMPTY, DOT_PIXEL_1X1);
}

void text(int x, int y, const char* label, sFONT& font, Color bg, Color fg) {
    GUI_DisString_EN(x, y, label, &font, bg, fg);
}

void button(Rect box, const char* label, Color bg, Color fg, sFONT& font) {
    fill(box, bg);
    const auto width = int(std::strlen(label)) * font.Width;
    text(box.x + (box.w - width) / 2, box.y + (box.h - font.Height) / 2, label, font, bg, fg);
}

void header(const char* title, const char* subtitle) {
    fill({0, 0, screen_w, 77}, navy);
    fill({0, 74, screen_w, 3}, accent);
    text(15, 11, title, Font24, navy, paper);
    text(16, 46, subtitle, Font12, navy, pale);
}

void message(const char* line, Color fg) {
    fill({14, 249, 452, 18}, background);
    text(14, 251, line, Font12, background, fg);
}

void Canvas::clear() {
    std::memset(pixels_, 0, bounds_.w * bounds_.h);
    ink_ = 0;
    pen_up();
    fill(bounds_, paper);
    outline();
}

void Canvas::outline(Color color) const { frame(bounds_, color); }

void Canvas::stamp(Point p) {
    const int left = std::max(p.x - 1, bounds_.x + 1);
    const int right = std::min(p.x + 1, bounds_.x + bounds_.w - 2);
    const int top = std::max(p.y - 1, bounds_.y + 1);
    const int bottom = std::min(p.y + 1, bounds_.y + bounds_.h - 2);
    bool added = false;
    for (int y = top; y <= bottom; ++y) {
        for (int x = left; x <= right; ++x) {
            auto& pixel = pixels_[(y - bounds_.y) * bounds_.w + x - bounds_.x];
            if (!pixel) {
                pixel = 1;
                ++ink_;
                added = true;
            }
        }
    }
    if (added) fill({left, top, right - left + 1, bottom - top + 1}, navy);
}

void Canvas::paint(Point p) {
    if (!bounds_.contains(p)) {
        pen_up();
        return;
    }
    if (!has_last_) {
        stamp(p);
        has_last_ = true;
    } else {
        auto cursor = last_;
        const int dx = std::abs(p.x - cursor.x);
        const int dy = -std::abs(p.y - cursor.y);
        const int sx = cursor.x < p.x ? 1 : -1;
        const int sy = cursor.y < p.y ? 1 : -1;
        int error = dx + dy;
        while (cursor.x != p.x || cursor.y != p.y) {
            const int twice = 2 * error;
            if (twice >= dy) { error += dy; cursor.x += sx; }
            if (twice <= dx) { error += dx; cursor.y += sy; }
            stamp(cursor);
        }
    }
    last_ = p;
}

}
