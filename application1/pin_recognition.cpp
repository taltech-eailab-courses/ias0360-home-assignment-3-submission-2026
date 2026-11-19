#include <cstdio>
#include <cstring>

#include "pico/stdlib.h"
#include "pico/multicore.h"

extern "C" {
#include "DEV_Config.h"
#include "LCD_Driver.h"
#include "LCD_GUI.h"
#include "LCD_Touch.h"
}

#include "model.h"

void digit_recognition_downsample(const uint8_t* src, int src_w, int src_h,
                                   uint8_t output[28][28]);

namespace {
    constexpr int kNumCells = 4;
    constexpr int kCellWidth = 100;
    constexpr int kCellHeight = 100;
    constexpr int kCellGap = 14;
    constexpr int kCellsStartX = 19;
    constexpr int kCellsStartY = 80;

    constexpr int kStatusY = 225;
    constexpr int kFooterY = 270;
    constexpr int kButtonHeight = 40;

    constexpr int kExpectedCode[kNumCells] = {2, 8, 1, 0};

    TP_DEV tp_dev;
    TP_DRAW tp_draw;

    uint8_t drawings[kNumCells][kCellHeight][kCellWidth] = {};
    int recognized_digits[kNumCells] = {-1, -1, -1, -1};
    bool has_evaluated = false;
    char status_text[48] = "Draw 4 digits, then press LOGIN";

    DigitModel digit_model;

    int cell_x(int idx) {
        return kCellsStartX + idx * (kCellWidth + kCellGap);
    }

    void draw_header() {
        LCD_Clear(LCD_BACKGROUND);
        GUI_DisString_EN(60, 8, "PIN-Recognition (Local)", &Font24, WHITE, BLACK);
    }

    void draw_all_cells() {
        for (int idx = 0; idx < kNumCells; ++idx) {
            const int x0 = cell_x(idx);
            const int y0 = kCellsStartY;
            const int x1 = x0 + kCellWidth;
            const int y1 = y0 + kCellHeight;

            GUI_DrawRectangle(x0, y0, x1, y1, BLACK, DRAW_EMPTY, DOT_PIXEL_2X2);

            // char top_label[16];
            // snprintf(top_label, sizeof(top_label), "DIGIT %d", idx + 1);
            // GUI_DisString_EN(x0 + 14, y0 - 18, top_label, &Font16, WHITE, BLACK);

            for (int y = 0; y < kCellHeight; ++y) {
                for (int x = 0; x < kCellWidth; ++x) {
                    if (drawings[idx][y][x]) {
                        GUI_DrawPoint(x0 + x, y0 + y, BLACK, DOT_PIXEL_1X1, DOT_FILL_RIGHTUP);
                    }
                }
            }
            

            // Draw the expected digit
            char expected_str[4];
                snprintf(expected_str, sizeof(expected_str), "%d", kExpectedCode[idx]);
                GUI_DisString_EN(x0 + 6, y1 + 10, expected_str, &Font16, WHITE, BLUE);
            
            if (has_evaluated) {
                char guess_str[4];
                if (recognized_digits[idx] >= 0) {
                    snprintf(guess_str, sizeof(guess_str), "%d", recognized_digits[idx]);
                } else {
                    snprintf(guess_str, sizeof(guess_str), "?");
                }
                GUI_DisString_EN(x1 - 18, y1 + 10, guess_str, &Font16, WHITE, RED);
            }
        }
    }

    void draw_status() {
        GUI_DrawRectangle(0, kStatusY, 480, kStatusY + 30, BLACK, DRAW_EMPTY, DOT_PIXEL_2X2);
        GUI_DisString_EN(24, kStatusY, status_text, &Font16, WHITE, BLACK);
    }

    void draw_button(int x, int y, int width, int height, const char* label, uint16_t color) {
        GUI_DrawRectangle(x, y, x + width, y + height, color, DRAW_EMPTY, DOT_PIXEL_2X2);
        GUI_DisString_EN(x + (width / 2) - 32, y + 12, label, &Font20, WHITE, color);
    }

    void draw_footer() {
        draw_button(20, kFooterY, 210, kButtonHeight, "CLEAR", RED);
        draw_button(250, kFooterY, 210, kButtonHeight, "LOGIN", BLUE);
    }

    void redraw_all() {
        draw_header();
        draw_all_cells();
        draw_status();
        draw_footer();
    }

    void clear_drawing() {
        std::memset(drawings, 0, sizeof(drawings));
        for (int i = 0; i < kNumCells; ++i) {
            recognized_digits[i] = -1;
        }
        has_evaluated = false;
        snprintf(status_text, sizeof(status_text), "Draw 4 digits, then press LOGIN");
    }

    int find_cell(int x, int y) {
        if (y < kCellsStartY || y >= kCellsStartY + kCellHeight) {
            return -1;
        }
        for (int i = 0; i < kNumCells; ++i) {
            const int x0 = cell_x(i);
            if (x >= x0 && x < x0 + kCellWidth) {
                return i;
            }
        }
        return -1;
    }

    void mark_touch(int cell_idx, int x, int y) {
        const int x0 = cell_x(cell_idx);
        const int local_x = x - x0;
        const int local_y = y - kCellsStartY;

        for (int dy = -2; dy <= 2; ++dy) {
            for (int dx = -2; dx <= 2; ++dx) {
                const int px = local_x + dx;
                const int py = local_y + dy;
                if (px >= 0 && px < kCellWidth && py >= 0 && py < kCellHeight) {
                    drawings[cell_idx][py][px] = 1;
                    GUI_DrawPoint(x0 + px, kCellsStartY + py,
                                  BLACK, DOT_PIXEL_1X1, DOT_FILL_RIGHTUP);
                }
            }
        }
    }

    int predict_cell(int idx) {
        uint8_t input_image[28][28] = {};
        digit_recognition_downsample(&drawings[idx][0][0], kCellWidth, kCellHeight, input_image);

        if (!digit_model.set_input_image(input_image)) {
            return -1;
        }
        return digit_model.predict();
    }

    void handle_login() {
        bool all_match = true;

        for (int i = 0; i < kNumCells; ++i) {
            recognized_digits[i] = predict_cell(i);
            if (recognized_digits[i] != kExpectedCode[i]) {
                all_match = false;
            }
        }

        has_evaluated = true;
        draw_all_cells();

        if (all_match) {
            snprintf(status_text, sizeof(status_text), "LOGIN ALLOWED");
            draw_status();
            sleep_ms(500);

            LCD_Clear(LCD_BACKGROUND);
            GUI_DisString_EN(92, 118, "Digit sequence complete", &Font24, WHITE, BLACK);
            GUI_DisString_EN(68, 150, "Application 2 will start here", &Font20, WHITE, BLACK);
            sleep_ms(800);
            clear_drawing();
            redraw_all();
        } else {
            snprintf(status_text, sizeof(status_text), "LOGIN REFUSED");
            draw_status();
            printf("LOGIN refused: read %d %d %d %d\n",
                   recognized_digits[0], recognized_digits[1],
                   recognized_digits[2], recognized_digits[3]);
        }
    }
}

void digit_recognition_downsample(const uint8_t* src, int src_w, int src_h,
                                   uint8_t output[28][28]) {
    constexpr int kOutputSize = 28;

    for (int out_y = 0; out_y < kOutputSize; ++out_y) {
        const int y0 = out_y * src_h / kOutputSize;
        const int y1 = (out_y + 1) * src_h / kOutputSize;

        for (int out_x = 0; out_x < kOutputSize; ++out_x) {
            const int x0 = out_x * src_w / kOutputSize;
            const int x1 = (out_x + 1) * src_w / kOutputSize;
            int ink = 0;

            for (int y = y0; y < y1; ++y) {
                for (int x = x0; x < x1; ++x) {
                    ink += src[y * src_w + x];
                }
            }

            const int area = (y1 - y0) * (x1 - x0);
            output[out_y][out_x] = ink * 2 >= area ? 255 : 0;
        }
    }
}

void digit_recognition_ui_init(void) {
    stdio_init_all();
    System_Init();
    sleep_ms(500);

    LCD_SCAN_DIR lcd_scan_dir = SCAN_DIR_DFT;
    LCD_Init(lcd_scan_dir, 1000);
    TP_Init(lcd_scan_dir, &tp_dev, &tp_draw);
    TP_GetAdFac();

    if (!digit_model.setup()) {
        printf("Failed to initialize TensorFlow Lite model.\n");
    }

    clear_drawing();
    redraw_all();
}

void digit_recognition_ui_loop(void) {
    TP_Scan(0);

    if (!(tp_dev.chStatus & TP_PRESS_DOWN)) {
        return;
    }

    const int x = tp_draw.Xpoint;
    const int y = tp_draw.Ypoint;

    spi_init(SPI_PORT, 10000000);

    const int cell_idx = find_cell(x, y);
    if (cell_idx >= 0) {
        mark_touch(cell_idx, x, y);
    } else if (x >= 20 && x < 230 && y >= kFooterY && y < kFooterY + kButtonHeight) {
        clear_drawing();
        redraw_all();
    } else if (x >= 250 && x < 460 && y >= kFooterY && y < kFooterY + kButtonHeight) {
        handle_login();
    }

    spi_init(SPI_PORT, 5000000);
    SPI4W_Write_Byte(0xFF);
}

int main(void) {
    digit_recognition_ui_init();

    while (true) {
        digit_recognition_ui_loop();
        tight_loop_contents();
    }
}