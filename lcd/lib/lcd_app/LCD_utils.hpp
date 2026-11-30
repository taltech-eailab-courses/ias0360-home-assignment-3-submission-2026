#ifndef LCD_APP_UTILS_HPP_
#define LCD_APP_UTILS_HPP_

#include <cstdint>

#ifdef __cplusplus
extern "C" {
#endif

#include "LCD_Touch.h"
#include "LCD_GUI.h"

#ifdef __cplusplus
}
#endif

typedef uint32_t hex_color_t;

class Button {
    public:
        Button(int x, int y, int w, int h, const char* label, DOT_PIXEL font_size = DOT_PIXEL_2X2,
               hex_color_t bg_color=BLUE, hex_color_t fg_color=WHITE, uint8_t letter_offset_x=0, uint8_t letter_offset_y=0);
        ~Button();

        void set_callback(void (*cb)());

        bool is_pressed(int tx, int ty);
        void draw();
        void call_cb();

    private:
        int x_;
        int y_;
        int w_;
        int h_;
        hex_color_t bg_color_;
        hex_color_t fg_color_;
        DOT_PIXEL font_size_;
        const char* label_;
        uint8_t letter_offset_x_ = 0;
        uint8_t letter_offset_y_ = 0;
        uint32_t button_pressed_at_ = 0;
        void (*callback_)() = nullptr;
};

#endif  // LCD_APP_UTILS_HPP_
