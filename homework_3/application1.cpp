#include <stdio.h>
#include <stdlib.h>
#include "pico/stdlib.h"
#include "hardware/spi.h"

extern "C" {
    #include "DEV_Config.h"
}
#include "LCD_utils.hpp"
#include "context.h"
#include "model.h"
#include "model_settings.h"

// ---- Password: three digits that must be recognised in this order ----
// static const int PASSWORD[3] = {3, 1, 4};
// static const int PASSWORD[3] = {10, 10, 10};   // statistics run: never matches
 static const int PASSWORD[3] = {3, 3, 3};      // Just get me to application 2

// ---- Canvas geometry: 84x84 box -> 28x28 model input (3x3 averaging) ----
static constexpr int BOX = 84;
static constexpr int WIN = 3;
static constexpr int N   = 28;
static constexpr int CANVAS_X = 40;
static constexpr int CANVAS_Y = 110;
static constexpr int MARGIN_PX = 4;

// ---- Touch tuning ----
static constexpr int      TOUCH_DX     = 0;     // set to compensate a constant screen offset
static constexpr int      TOUCH_DY     = 0;
static constexpr int      MIN_PIXELS   = 40;    // ENTER ignored below this many drawn pixels
static constexpr uint32_t BTN_GUARD_MS = 400;   // buttons ignored this long after a stroke
static constexpr uint32_t JOIN_MS      = 150;   // consecutive samples closer than this are joined
static constexpr int      JOIN_DIST    = 40;

static TP_DEV  sTP_DEV;
static TP_DRAW sTP_Draw;
static Model   model;
static TextField canvas(CANVAS_X, CANVAS_Y, BOX, BOX);

static int last_x = -1, last_y = -1;
static uint32_t last_stroke_ms = 0;

static void clear_status(void) {
    GUI_DrawRectangle(0, 210, LCD_W - 1, 300, WHITE, DRAW_FULL, DOT_PIXEL_1X1);
}
static void show_status(int line, const char* text) {
    GUI_DisString_EN(CANVAS_X, 215 + line * 28, text, &Font20, WHITE, BLACK);
}
static void clear_canvas(void) {
    canvas.clear_data();
    GUI_DrawRectangle(CANVAS_X, CANVAS_Y, CANVAS_X + BOX, CANVAS_Y + BOX,
                      WHITE, DRAW_FULL, DOT_PIXEL_1X1);
    canvas.draw_box();
    last_x = -1;
}
static int canvas_pixels(void) {
    const uint8_t* d = canvas.data();
    int n = 0;
    for (int i = 0; i < BOX * BOX; i++) n += d[i];
    return n;
}

// Round brush (radius 3) written into the canvas buffer only
static void brush(int x, int y) {
    for (int dy = -3; dy <= 3; dy++)
        for (int dx = -3; dx <= 3; dx++)
            if (dx * dx + dy * dy <= 9) canvas.set_pixel(x + dx, y + dy);
}

// Add a touch sample: join it to the previous one if the pen is still down
static void stroke_to(int x, int y) {
    uint32_t now = to_ms_since_boot(get_absolute_time());
    bool join = last_x >= 0 && (now - last_stroke_ms) < JOIN_MS &&
                abs(x - last_x) < JOIN_DIST && abs(y - last_y) < JOIN_DIST;
    if (join) {
        int ax = abs(x - last_x), ay = abs(y - last_y);
        int steps = ax > ay ? ax : ay;
        if (steps < 1) steps = 1;
        for (int i = 1; i <= steps; i++)
            brush(last_x + (x - last_x) * i / steps, last_y + (y - last_y) * i / steps);
        GUI_DrawLine(last_x, last_y, x, y, BLACK, LINE_SOLID, DOT_PIXEL_2X2);
    } else {
        brush(x, y);
        GUI_DrawPoint(x, y, BLACK, DOT_PIXEL_2X2, DOT_FILL_RIGHTUP);
    }
    last_x = x; last_y = y; last_stroke_ms = now;
}

// 84x84 binary canvas -> 28x28 grayscale (0..255), white digit on black
static void downsample(const uint8_t* src, uint8_t* dst) {
    for (int i = 0; i < N; i++)
        for (int j = 0; j < N; j++) {
            int sum = 0;
            for (int wi = 0; wi < WIN; wi++)
                for (int wj = 0; wj < WIN; wj++)
                    sum += src[(i * WIN + wi) * BOX + (j * WIN + wj)];
            dst[i * N + j] = (uint8_t)(255 * sum / (WIN * WIN));
        }
}

static int run_inference(void) {
    uint8_t img[N * N];
    downsample(canvas.data(), img);
    if (!model.set_input_image(img)) return -1;

    absolute_time_t t0 = get_absolute_time();
    int digit = model.predict();
    int64_t us = absolute_time_diff_us(t0, get_absolute_time());

    float scores[kCategoryCount];
    if (model.get_output_scores(scores, kCategoryCount)) {
        printf("SCORES:");
        for (int i = 0; i < kCategoryCount; i++) printf(" %d=%.3f", i, scores[i]);
        printf("\n");
    }
    printf("PRED,%d,latency_us,%lld\n", digit, (long long)us);
    return digit;
}

int main(void)
{
    System_Init();
    sleep_ms(3000);

    LCD_SCAN_DIR lcd_scan_dir = SCAN_DIR_DFT;
    LCD_Init(lcd_scan_dir, 1000);
    TP_Init(lcd_scan_dir, &sTP_DEV, &sTP_Draw);
    TP_GetAdFac();
    LCD_SetBackLight(1000);

    LCD_Clear(LCD_BACKGROUND);
    TP_DrawHeader((char*)"Application 1");

    if (model.setup() == 0) {          // setup() returns 1 on success, 0 on failure
        show_status(0, "Model setup FAILED");
        while (true) { printf("Model setup FAILED\n"); sleep_ms(1000); }
    }

    Button enter_btn(320, 110, 140, 40, "ENTER", DOT_PIXEL_2X2, BLUE, WHITE, 35, 10);
    Button clear_btn(320, 160, 140, 40, "CLEAR", DOT_PIXEL_2X2, RED,  WHITE, 35, 10);
    enter_btn.draw();
    clear_btn.draw();
    clear_canvas();

    int progress = 0;
    char buf[40];
    snprintf(buf, sizeof(buf), "Digit %d of 3: draw it", progress + 1);
    show_status(0, buf);

    while (true) {
        TP_Scan(0);
        if (sTP_DEV.chStatus & TP_PRESS_DOWN) {
            spi_init(SPI_PORT, 10000000);
            int x = (int)sTP_Draw.Xpoint + TOUCH_DX;
            int y = (int)sTP_Draw.Ypoint + TOUCH_DY;
            uint32_t now = to_ms_since_boot(get_absolute_time());
            bool guard = (now - last_stroke_ms) < BTN_GUARD_MS;

            if (!guard && enter_btn.is_pressed(x, y)) {
                if (canvas_pixels() < MIN_PIXELS) {
                    clear_status();
                    show_status(0, "Draw a digit first");
                } else {
                    int digit = run_inference();
                    clear_status();
                    if (digit < 0) {
                        show_status(0, "Inference error");
                    } else {
                        snprintf(buf, sizeof(buf), "Predicted: %d", digit);
                        show_status(0, buf);
                        if (digit == PASSWORD[progress]) progress++; else progress = 0;

                        if (progress == 3) {
                            show_status(1, "ACCESS GRANTED");
                            printf("Password OK, switching to app 2\n");
                            sleep_ms(1500);
                            jump_to_image(APP2_OFFSET);   // never returns
                        }
                        if (progress > 0) snprintf(buf, sizeof(buf), "Next: digit %d of 3", progress + 1);
                        else              snprintf(buf, sizeof(buf), "Wrong, restart at 1");
                        show_status(1, buf);
                    }
                    clear_canvas();
                }
            }
            else if (!guard && clear_btn.is_pressed(x, y)) {
                clear_canvas();
            }
            else if (x > CANVAS_X + MARGIN_PX && x < CANVAS_X + BOX - MARGIN_PX &&
                     y > CANVAS_Y + MARGIN_PX && y < CANVAS_Y + BOX - MARGIN_PX) {
                stroke_to(x, y);
            }
            spi_init(SPI_PORT, 5000000);
        } else {
            last_x = -1;        // pen lifted: next touch starts a new stroke
        }
        SPI4W_Write_Byte(0xFF);
    }
}