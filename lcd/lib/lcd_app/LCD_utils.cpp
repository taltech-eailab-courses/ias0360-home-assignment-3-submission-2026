#include "LCD_utils.hpp"

Button::Button(int x, int y, int w, int h, const char* label,
               DOT_PIXEL font_size,
               hex_color_t bg_color,
               hex_color_t fg_color,
               uint8_t letter_offset_x, uint8_t letter_offset_y)
    : x_(x),
      y_(y),
      w_(w),
      h_(h),
      bg_color_(bg_color),
      fg_color_(fg_color),
      font_size_(font_size),
      label_(label),
      letter_offset_x_(letter_offset_x),
      letter_offset_y_(letter_offset_y) {}

Button::~Button() { callback_ = nullptr; }

void Button::set_callback(void (*cb)()) { callback_ = cb; }

bool Button::is_pressed(int tx, int ty) {
    bool hit = (tx >= x_ && tx < (x_ + w_) && ty >= y_ && ty < (y_ + h_));
    if (!hit) return false;

    uint32_t current_time = to_ms_since_boot(get_absolute_time());
    if (current_time - button_pressed_at_ < IGNORE_INTERVAL_MS) {
        return false;
    }
    button_pressed_at_ = current_time;
    return true;
}

void Button::draw() {
    GUI_DrawRectangle(x_, y_, x_ + w_, y_ + h_,
                      (COLOR)bg_color_, DRAW_FULL, DOT_PIXEL_1X1);
    GUI_DrawRectangle(x_, y_, x_ + w_, y_ + h_,
                      BLACK, DRAW_EMPTY, font_size_);
    GUI_DisString_EN(x_ + letter_offset_x_, y_ + letter_offset_y_,
                     label_, &Font20, (COLOR)bg_color_, (COLOR)fg_color_);
}

void Button::call_cb() {
    if (callback_) {
        callback_();
    }
}
