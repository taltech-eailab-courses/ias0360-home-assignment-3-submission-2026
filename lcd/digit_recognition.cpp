#include <cstdio>
#include <cstring>

#include "board_ui.h"
#include "context.h"
#include "digit_model.h"
#include "digit_sequence.h"
#include "pico/stdio_usb.h"

namespace {

using namespace h3ui;

constexpr unsigned digits = h3::DigitSequence::length;
constexpr int box_w = 140;
constexpr int box_h = 144;
constexpr int input_w = 280;
constexpr int input_h = 240;
constexpr unsigned minimum_ink = 20;
constexpr Rect clear_button{14, 273, 116, 34};
constexpr Rect save_button{346, 273, 120, 34};
constexpr Rect boxes[digits] = {{14, 98, box_w, box_h}, {170, 98, box_w, box_h},
                                {326, 98, box_w, box_h}};
constexpr Rect erase_box(unsigned i) { return {boxes[i].x + box_w - 25, 79, 25, 17}; }

uint8_t masks[digits][box_w * box_h];
uint8_t input[input_w * input_h];
Canvas canvases[digits] = {{boxes[0], masks[0]}, {boxes[1], masks[1]}, {boxes[2], masks[2]}};

void draw_screen() {
    LCD_Clear(background);
    header("Sign in", "Demo code 2 - 5 - 1");
    for (unsigned i = 0; i < digits; ++i) {
        const char label[] = {char('1' + i), '\0'};
        text(boxes[i].x + 1, 80, label, Font12, background, muted);
        button(erase_box(i), "X", pale, navy, Font12);
        canvases[i].clear();
    }
    button(clear_button, "CLEAR", pale, navy);
    button(save_button, "SAVE", teal, paper);
    message("Draw one digit in each box.");
}

void save() {
    for (unsigned i = 0; i < digits; ++i) {
        if (canvases[i].ink() < minimum_ink) {
            char buffer[40];
            std::snprintf(buffer, sizeof(buffer), "Draw a digit in box %u.", i + 1);
            canvases[i].outline(warning);
            message(buffer, warning);
            return;
        }
    }

    message("Reading the three digits ...");
    int predicted[digits];
    bool matches = true;
    for (unsigned i = 0; i < digits; ++i) {
        std::memset(input, 0, sizeof(input));
        for (int y = 0; y < box_h; ++y) {
            constexpr int offset = (input_h - box_h) / 2 * input_w + (input_w - box_w) / 2;
            std::memcpy(input + offset + y * input_w, masks[i] + y * box_w, box_w);
        }
        predicted[i] = h3::prepare_canvas(input) ? h3::predict().digit : -1;
        const bool match = predicted[i] == h3::DigitSequence::code[i];
        canvases[i].outline(match ? teal : warning);
        matches &= match;
    }

    char buffer[62];
    auto display = [](int digit) { return digit < 0 ? '?' : char('0' + digit); };
    if (!matches) {
        std::snprintf(buffer, sizeof(buffer), "Read: %c %c %c  |  Correct the highlighted boxes.",
                      display(predicted[0]), display(predicted[1]), display(predicted[2]));
        message(buffer, warning);
        std::printf("H3 UI LOGIN rejected=%c%c%c\n", display(predicted[0]), display(predicted[1]), display(predicted[2]));
        return;
    }
    if (!image_available(OCR_APP_OFFSET)) {
        message("Notebook firmware missing from flash.", warning);
        return;
    }
    message("Code accepted. Opening the notebook.", teal);
    stdio_usb_deinit();
    jump_to_image(OCR_APP_OFFSET);
}

}

int main() {
    System_Init();
    sleep_ms(250);
    LCD_Init(SCAN_DIR_DFT, 1000);
    Touch touch;
    touch.init();
    draw_screen();

    const bool model_ready = h3::setup_model();
    if (!model_ready) message("Model initialization failed.", warning);

    // A gesture stays bound to the field or button where it started.
    enum { idle = -1, ignored = -2, clear = 3, submit = 4, erase = 5 };
    int selected = ignored;
    Point last;
    while (true) {
        if (getchar_timeout_us(0) == '?') {
            std::printf("H3 UI APP1 model=%u app2_valid=%u ink=%u,%u,%u\n",
                        unsigned(model_ready), unsigned(image_available(OCR_APP_OFFSET)),
                        canvases[0].ink(), canvases[1].ink(), canvases[2].ink());
        }
        const auto sample = touch.sample();
        if (!sample.down) {
            if (selected >= 0 && selected < int(digits)) canvases[selected].pen_up();
            if (selected == clear && clear_button.contains(last)) {
                for (auto& canvas : canvases) canvas.clear();
                message("Draw one digit in each box.");
            }
            if (selected == submit && save_button.contains(last) && model_ready) save();
            if (selected >= erase && erase_box(selected - erase).contains(last)) {
                canvases[selected - erase].clear();
                message("Box cleared. Draw a new digit.");
            }
            selected = idle;
        } else if (sample.valid) {
            last = sample.point;
            if (selected == idle) {
                selected = ignored;
                if (clear_button.contains(last)) selected = clear;
                if (save_button.contains(last)) selected = submit;
                for (unsigned i = 0; i < digits; ++i) {
                    if (boxes[i].contains(last)) selected = int(i);
                    if (erase_box(i).contains(last)) selected = erase + int(i);
                }
            }
            if (selected >= 0 && selected < int(digits)) canvases[selected].paint(last);
        }
        sleep_ms(3);
    }
}
