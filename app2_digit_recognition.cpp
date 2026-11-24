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
#include "context.h"

void digit_recognition_downsample(uint8_t output[28][28]);

namespace {
    constexpr int kDrawingX = 20;
    constexpr int kDrawingY = 58;
    constexpr int kDrawingWidth = 196;
    constexpr int kDrawingHeight = 196;

    constexpr int kChartX = 264;
    constexpr int kChartY = 58;
    constexpr int kChartWidth = 196;
    constexpr int kChartHeight = 196;

    constexpr int kPreviewScale = 3;
    constexpr int kPreviewSize = 28 * kPreviewScale;

    constexpr int kPreviewX = kChartX + 9; // + 103
    constexpr int kPreviewY = kChartY + 7;

    constexpr int kResultX = kChartX + 145;
    constexpr int kResultY = kChartY + 42;
    constexpr int kChartDividerY = kChartY + 98;

    constexpr int kFooterY = 320;

    TP_DEV tp_dev;
    TP_DRAW tp_draw;
    uint8_t drawing[kDrawingHeight][kDrawingWidth] = {};
    uint8_t input_image[28][28] = {};
    float probabilities[10] = {};
    bool model_pending = true;
    int predicted_digit = -1;
    DigitModel digit_model;

    // Header - title
    void draw_header() {
        LCD_Clear(LCD_BACKGROUND);
        GUI_DisString_EN(27, 8, "Digit recognition (local)", &Font24, WHITE, BLACK);
    }


    // Center - drawing area
    void draw_drawing_area() {
        GUI_DrawRectangle(kDrawingX, kDrawingY,
                        kDrawingX + kDrawingWidth,
                        kDrawingY + kDrawingHeight,
                        BLACK, DRAW_EMPTY, DOT_PIXEL_1X1);

        GUI_DisString_EN(kDrawingX + 50, kDrawingY - 15,
                        "DRAW DIGIT", &Font16, WHITE, BLACK);

        for (int y = 0; y < kDrawingHeight; ++y) {
            for (int x = 0; x < kDrawingWidth; ++x) {
                if (drawing[y][x]) {
                    GUI_DrawPoint(kDrawingX + x, kDrawingY + y,
                                BLACK, DOT_PIXEL_1X1, DOT_FILL_RIGHTUP);
                }
            }
        }
    }


    // Center - downsampled input and predicted digit
    void draw_prediction_preview() {
        GUI_DrawRectangle(kChartX, kChartY,
                        kChartX + kChartWidth,
                        kChartDividerY,
                        BLACK, DRAW_EMPTY, DOT_PIXEL_1X1);

        GUI_DisString_EN(kChartX + 8, kChartY - 15,
                        "RESULT", &Font16, WHITE, BLACK);

        GUI_DrawRectangle(kPreviewX, kPreviewY,
                        kPreviewX + kPreviewSize,
                        kPreviewY + kPreviewSize,
                        BLACK, DRAW_EMPTY, DOT_PIXEL_1X1);

        GUI_DrawRectangle(367, kPreviewY,
                        kPreviewX + kPreviewSize + 94,
                        kPreviewY + kPreviewSize,
                        BLACK, DRAW_EMPTY, DOT_PIXEL_1X1);

        if (!model_pending) {
            for (int y = 0; y < 28; ++y) {
                for (int x = 0; x < 28; ++x) {
                    if (input_image[y][x] != 0) {
                        GUI_DrawRectangle(
                            kPreviewX + x * kPreviewScale-1,
                            kPreviewY + y * kPreviewScale-1,
                            kPreviewX + (x + 1) * kPreviewScale,
                            kPreviewY + (y + 1) * kPreviewScale,
                            BLACK, DRAW_FULL, DOT_PIXEL_1X1);
                    }
                }
            }

            char digit_text[8];
            snprintf(digit_text, sizeof(digit_text), "%d", predicted_digit);
            GUI_DisString_EN(kResultX-10, kResultY-5,
                            digit_text, &Font24, WHITE, BLUE);
        }
    }

    // Center - compact probability chart
    void draw_probability_chart() {
        const int chart_top = kChartDividerY + 2;
        const int chart_height = kChartY + kChartHeight - chart_top;

        GUI_DrawRectangle(kChartX, chart_top,
                        kChartX + kChartWidth,
                        kChartY + kChartHeight,
                        BLACK, DRAW_EMPTY, DOT_PIXEL_1X1);

        const int label_x = kChartX + 4;
        const int bar_x = kChartX + 26;
        const int bar_width = kChartWidth - 52;
        const int row_height = chart_height / 10;

        for (int digit = 0; digit < 10; ++digit) {
            char label[3];
            snprintf(label, sizeof(label), "%d", digit);
            const int row_y = chart_top + digit * row_height + 3;

            GUI_DisString_EN(label_x, row_y, label,
                            &Font12, WHITE, BLACK);
            GUI_DrawRectangle(bar_x, row_y+1,
                            bar_x + bar_width,
                            row_y + row_height - 2,
                            BLUE, DRAW_EMPTY, DOT_PIXEL_1X1);

            if (!model_pending) {
                int filled = static_cast<int>(probabilities[digit] * bar_width);
                if (filled > 0) {
                    GUI_DrawRectangle(bar_x-1, row_y,
                                    bar_x + filled,
                                    row_y + row_height - 4,
                                    BLUE, DRAW_FULL, DOT_PIXEL_1X1);
                }

                char percent[8];
                snprintf(percent, sizeof(percent), "%3d%%",
                        static_cast<int>(probabilities[digit] * 100.0f));
                GUI_DisString_EN(bar_x + bar_width - 4, row_y-1, percent,
                                &Font12, WHITE, BLACK);
            }
        }
    }


    // Footer - buttons
    void draw_button(int x, int y, int width, int height, const char* label, uint16_t color) {
        GUI_DrawRectangle(x, y, x + width, y + height,
                        color, DRAW_EMPTY, DOT_PIXEL_2X2);
        GUI_DisString_EN(x + 34, y + 14, label,
                        &Font20, WHITE, color);
    }

    void draw_footer() {
        draw_button(11, kFooterY - 50, 148, 40, "CLEAR", RED);
        draw_button(169, kFooterY - 50, 148, 40, "RUN", GREEN);
        draw_button(327, kFooterY - 50, 148, 40, "LOGOUT", BLUE);
    }


    // Funtions to handle touch input and update the drawing and chart
    void redraw_all() {
        draw_header();
        draw_drawing_area();
        draw_prediction_preview();
        draw_probability_chart();
        draw_footer();
    }

    void clear_drawing() {
        std::memset(drawing, 0, sizeof(drawing));
        std::memset(input_image, 0, sizeof(input_image));
        std::memset(probabilities, 0, sizeof(probabilities));
        model_pending = true;
        predicted_digit = -1;
    }

    bool touch_is_in_drawing(int x, int y) {
        return x >= kDrawingX && x < kDrawingX + kDrawingWidth &&
            y >= kDrawingY && y < kDrawingY + kDrawingHeight;
    }

    void mark_touch(int x, int y) {
        const int local_x = x - kDrawingX;
        const int local_y = y - kDrawingY;
        const bool had_result = !model_pending;

        for (int dy = -4; dy <= 4; ++dy) {
            for (int dx = -4; dx <= 4; ++dx) {
                const int px = local_x + dx;
                const int py = local_y + dy;
                if (px >= 0 && px < kDrawingWidth && py >= 0 && py < kDrawingHeight) {
                    drawing[py][px] = 1;
                    GUI_DrawPoint(kDrawingX + px, kDrawingY + py,
                                BLACK, DOT_PIXEL_1X1, DOT_FILL_RIGHTUP);
                }
            }
        }

        model_pending = true;
        if (had_result) {
            draw_prediction_preview();
            draw_probability_chart();
        }
    }

    void handle_run() {
        digit_recognition_downsample(input_image);

        if (!digit_model.set_input_image(input_image)) {
            printf("RUN pressed: failed to prepare model input.\n");
            return;
        }

        const int predicted = digit_model.predict();
        if (predicted < 0 || !digit_model.get_output_scores(probabilities)) {
            printf("RUN pressed: TensorFlow Lite inference failed.\n");
            return;
        }

        predicted_digit = predicted;
        model_pending = false;
        draw_prediction_preview();
        draw_probability_chart();
        printf("RUN pressed: predicted digit %d.\n", predicted);
    }

    void handle_logout() {
        
        sleep_ms(1000);

        // Switch to application 1
        printf("Jumping to the app1...\n");
        jump_to_image(APP1_OFFSET);
    }
}

void digit_recognition_downsample(uint8_t output[28][28]) {
    constexpr int kOutputSize = 28;

    for (int out_y = 0; out_y < kOutputSize; ++out_y) {
        const int y0 = out_y * kDrawingHeight / kOutputSize;
        const int y1 = (out_y + 1) * kDrawingHeight / kOutputSize;

        for (int out_x = 0; out_x < kOutputSize; ++out_x) {
            const int x0 = out_x * kDrawingWidth / kOutputSize;
            const int x1 = (out_x + 1) * kDrawingWidth / kOutputSize;
            int ink = 0;

            for (int y = y0; y < y1; ++y) {
                for (int x = x0; x < x1; ++x) {
                    ink += drawing[y][x];
                }
            }

            const int area = (y1 - y0) * (x1 - x0);
            output[out_y][out_x] = ink * 10 >= area ? 255 : 0;
        }
    }
}

void digit_recognition_placeholder_inference(float probabilities[10]) {
    // Placeholder only: all values remain at zero until the TFLite model is deployed.
    std::memset(probabilities, 0, sizeof(float) * 10);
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

    if (touch_is_in_drawing(x, y)) {
        mark_touch(x, y);
    } else if (x >= 11 && x < 160 && y >= kFooterY - 50 && y < kFooterY - 10) {
        clear_drawing();
        redraw_all();
    } else if (x >= 169 && x < 317 && y >= kFooterY - 50 && y < kFooterY - 10) {
        handle_run();
    } else if (x >= 327 && x < 469 && y >= kFooterY - 50 && y < kFooterY - 10) {
        handle_logout();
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
