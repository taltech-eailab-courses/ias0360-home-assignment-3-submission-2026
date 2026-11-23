#pragma once

#include <cstdint>

extern "C" {
#include "LCD_Touch.h"
}

namespace h3ui {

using Color = uint16_t;

constexpr int screen_w = 480;
constexpr int screen_h = 320;

constexpr Color rgb(unsigned r, unsigned g, unsigned b) {
    return Color(((r & 0xf8) << 8) | ((g & 0xfc) << 3) | (b >> 3));
}

constexpr Color navy = rgb(15, 31, 48);
constexpr Color background = rgb(236, 242, 247);
constexpr Color muted = rgb(72, 94, 114);
constexpr Color paper = rgb(255, 255, 255);
constexpr Color pale = rgb(196, 218, 226);
constexpr Color border = rgb(167, 188, 203);
constexpr Color teal = rgb(0, 97, 99);
constexpr Color accent = rgb(28, 180, 174);
constexpr Color warning = rgb(165, 44, 46);

struct Point {
    int x = -1;
    int y = -1;
};

struct Rect {
    int x, y, w, h;
    constexpr bool contains(Point p) const {
        return p.x >= x && p.x < x + w && p.y >= y && p.y < y + h;
    }
};

struct TouchSample {
    bool down;
    bool valid;
    Point point;
};

class Touch {
public:
    void init();
    TouchSample sample();

private:
    TP_DEV device_{};
    TP_DRAW point_{};
};

void fill(Rect box, Color color);
void frame(Rect box, Color color);
void text(int x, int y, const char* label, sFONT& font, Color bg, Color fg);
void button(Rect box, const char* label, Color bg, Color fg, sFONT& font = Font16);
void header(const char* title, const char* subtitle);
void message(const char* line, Color fg = muted);

class Canvas {
public:
    constexpr Canvas(Rect bounds, uint8_t* pixels) : bounds_(bounds), pixels_(pixels) {}

    void clear();
    void outline(Color color = border) const;
    void paint(Point p);
    void pen_up() { has_last_ = false; }
    unsigned ink() const { return ink_; }

private:
    void stamp(Point p);

    Rect bounds_;
    uint8_t* pixels_;
    Point last_{};
    bool has_last_ = false;
    unsigned ink_ = 0;
};

}
