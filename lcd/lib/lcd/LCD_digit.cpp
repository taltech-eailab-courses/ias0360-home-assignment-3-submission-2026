#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include "pico/multicore.h"

#include "LCD_digit.h"

#define KERNEL_SIZE 3

static DigitInference_t* inference;
static TextField text_fields[DIGIT_INPUT_COUNT];
static Button* login_button;
static Button* clear_button;
static Button* demo_button;
static volatile bool s_user_touched = false;

TP_DEV sTP_DEV;
TP_DRAW sTP_Draw;

static int s_active_box = -1;
static int s_last_x = -1;
static int s_last_y = -1;
static uint32_t s_last_touch_ms = 0;

static bool prevent_interaction(void)
{
    return (inference != NULL && (inference->state == PROCESSING || inference->state == SUCCESS));
}

// Normalize an 84x84 binary drawing to 28x28 grayscale [0..255] using the same MNIST pipeline
// validated in HA2: stroke thickening -> bounding-box crop -> aspect-preserving 20x20 resize ->
// center-of-mass placement on a 28x28 canvas. Returns false if the box is empty.
static bool preprocess_box_to_mnist(const TextField& field, uint8_t* out28)
{
    const uint8_t* raw = field.data();
    memset(out28, 0, INPUT_IMAGE_SIZE * INPUT_IMAGE_SIZE);

    // 1. Thicken 1-pixel touch trace with radius-2 dilation inside 84x84 (~radius 6-8 on 240px)
    uint8_t thick[BOX_SIZE][BOX_SIZE] = {};
    int x0 = BOX_SIZE, x1 = -1, y0 = BOX_SIZE, y1 = -1;
    for (int y = 0; y < BOX_SIZE; y++) {
        for (int x = 0; x < BOX_SIZE; x++) {
            if (raw[y * BOX_SIZE + x]) {
                int dy0 = std::max(0, y - 2), dy1 = std::min(BOX_SIZE - 1, y + 2);
                int dx0 = std::max(0, x - 2), dx1 = std::min(BOX_SIZE - 1, x + 2);
                for (int yy = dy0; yy <= dy1; yy++) {
                    for (int xx = dx0; xx <= dx1; xx++) {
                        thick[yy][xx] = 1;
                    }
                }
            }
        }
    }

    for (int y = 0; y < BOX_SIZE; y++) {
        for (int x = 0; x < BOX_SIZE; x++) {
            if (thick[y][x]) {
                x0 = std::min(x0, x);
                x1 = std::max(x1, x);
                y0 = std::min(y0, y);
                y1 = std::max(y1, y);
            }
        }
    }

    if (x1 < x0 || y1 < y0) {
        return false; // Empty box
    }

    // 2. Fit bounding box into 20x20 preserving aspect ratio
    int w = x1 - x0 + 1;
    int h = y1 - y0 + 1;
    int side = std::max(w, h);
    int nw = std::max(1, static_cast<int>(std::lround(w * 20.0f / side)));
    int nh = std::max(1, static_cast<int>(std::lround(h * 20.0f / side)));

    uint8_t small[20][20] = {};
    uint32_t mass = 0, mass_x = 0, mass_y = 0;
    for (int ny = 0; ny < nh; ny++) {
        int sy0 = y0 + ny * h / nh;
        int sy1 = std::max(y0 + (ny + 1) * h / nh, sy0 + 1);
        for (int nx = 0; nx < nw; nx++) {
            int sx0 = x0 + nx * w / nw;
            int sx1 = std::max(x0 + (nx + 1) * w / nw, sx0 + 1);
            int count = 0;
            for (int yy = sy0; yy < sy1; yy++) {
                for (int xx = sx0; xx < sx1; xx++) {
                    count += thick[yy][xx];
                }
            }
            small[ny][nx] = static_cast<uint8_t>(255 * count / ((sy1 - sy0) * (sx1 - sx0)));
            mass += small[ny][nx];
            mass_x += small[ny][nx] * nx;
            mass_y += small[ny][nx] * ny;
        }
    }

    if (mass == 0) {
        return false;
    }

    // 3. Center by center-of-mass inside 28x28
    int left = static_cast<int>(std::lround(13.5f - static_cast<float>(mass_x) / mass));
    int top = static_cast<int>(std::lround(13.5f - static_cast<float>(mass_y) / mass));
    for (int ny = 0; ny < nh; ny++) {
        for (int nx = 0; nx < nw; nx++) {
            int tx = nx + left;
            int ty = ny + top;
            if (tx >= 0 && tx < INPUT_IMAGE_SIZE && ty >= 0 && ty < INPUT_IMAGE_SIZE) {
                out28[ty * INPUT_IMAGE_SIZE + tx] = small[ny][nx];
            }
        }
    }
    return true;
}

void TP_DrawPredictedResult(void)
{
    // Called on Core 0 while inference->state == PROCESSING so Core 1 is paused on SPI1.
    for (int i = 0; i < DIGIT_INPUT_COUNT; i++) {
        if (inference->UserInputs[i].PredictedDigit >= 0) {
            char result[25] = "Pred: ";
            char temp[4];
            if (inference->UserInputs[i].PredictedDigit == UNKNOWN_PREDICTION) {
                snprintf(temp, sizeof(temp), "-  ");
            } else {
                snprintf(temp, sizeof(temp), "%d  ", inference->UserInputs[i].PredictedDigit);
            }
            strcat(result, temp);
            printf("Predicted result for input %d: %s\n", i, result);
            COLOR fg = (inference->UserInputs[i].PredictedDigit == (inference->UserInputs[i].ExpectedDigit - '0'))
                           ? GREEN : RED;
            GUI_DisString_EN(text_fields[i].get_x() + 2, text_fields[i].get_y() + BOX_SIZE + 16,
                             result, &Font12, WHITE, fg);
        }
    }
}

void draw_expected_input(void)
{
    for (int i = 0; i < DIGIT_INPUT_COUNT; i++) {
        char expected[25];
        snprintf(expected, sizeof(expected), "Exp: %c", inference->UserInputs[i].ExpectedDigit);
        GUI_DisString_EN(text_fields[i].get_x() + 2, text_fields[i].get_y() + BOX_SIZE + 2,
                         expected, &Font12, WHITE, BLACK);
    }
}

void reset_user_input(UserInput_t* input, int index)
{
    if (input != NULL) {
        memset(input->InputData, 0, sizeof(input->InputData));
        input->PredictedDigit = -1;
        input->ExpectedDigit = FIRST_FOUR_DIGIT_STUDENT_CODE[index];
    }
}

void on_login_button_pressed(void)
{
    if (prevent_interaction()) return;

    printf("Start processing.\r\n");
    for (int i = 0; i < DIGIT_INPUT_COUNT; i++) {
        bool non_empty = preprocess_box_to_mnist(text_fields[i], inference->UserInputs[i].InputData);
        inference->UserInputs[i].PredictedDigit = non_empty ? -1 : UNKNOWN_PREDICTION;
        printf("Input %d (%s):\n", i, non_empty ? "normalized 28x28" : "empty");
    }

    multicore_fifo_push_blocking(MULTICORE_RUN_INFERENCE_FLAG);
}

void on_demo_button_pressed(void)
{
    if (prevent_interaction()) return;
    printf("Demo E2E button pressed.\r\n");
    multicore_fifo_push_blocking(MULTICORE_RUN_DEMO_FLAG);
}

void TP_PopulateDemoDigits(const uint8_t demo_digits[DIGIT_INPUT_COUNT][INPUT_IMAGE_SIZE * INPUT_IMAGE_SIZE])
{
    GUI_DisString_EN(80, 236, "Auto-Proof: Drawing PIN 2-5-6-7...  ", &Font12, WHITE, GREEN);
    for (int i = 0; i < DIGIT_INPUT_COUNT; i++) {
        text_fields[i].clear_data();
        text_fields[i].draw_box();
        int bx = text_fields[i].get_x() + BORDER_THICKNESS;
        int by = text_fields[i].get_y() + BORDER_THICKNESS;
        for (int py = 0; py < INPUT_IMAGE_SIZE; py++) {
            for (int px = 0; px < INPUT_IMAGE_SIZE; px++) {
                uint8_t v = demo_digits[i][py * INPUT_IMAGE_SIZE + px];
                if (v > 64) {
                    int sx = bx + px * 3;
                    int sy = by + py * 3;
                    GUI_DrawPoint(sx + 1, sy + 1, BLACK, DOT_PIXEL_2X2, DOT_FILL_AROUND);
                }
            }
        }
        memcpy(inference->UserInputs[i].InputData, demo_digits[i], INPUT_IMAGE_SIZE * INPUT_IMAGE_SIZE);
        inference->UserInputs[i].PredictedDigit = -1;
        sleep_ms(220);
    }
}

bool TP_HasUserTouchedSinceBoot(void)
{
    return s_user_touched;
}

void reset_display(void)
{
    LCD_Clear(LCD_BACKGROUND);
    TP_DrawHeader();
    GUI_DisString_EN(24, 78, "App 1: Draw PIN (2567) or tap DEMO", &Font16, WHITE, BLUE);

    login_button->draw();
    clear_button->draw();
    demo_button->draw();

    for (int i = 0; i < DIGIT_INPUT_COUNT; i++) {
        text_fields[i].draw_box();
    }
    draw_expected_input();
}

void on_clear_button_pressed(void)
{
    if (prevent_interaction()) return;

    for (int i = 0; i < DIGIT_INPUT_COUNT; i++) {
        reset_user_input(&inference->UserInputs[i], i);
        text_fields[i].clear_data();
    }
    s_active_box = -1;
    s_last_x = -1;
    s_last_y = -1;
    inference->state = DEFAULT;
    reset_display();
}

static void draw_stroke_segment(int box_idx, int x0, int y0, int x1, int y1)
{
    int steps = std::max(std::abs(x1 - x0), std::abs(y1 - y0)) / 2 + 1;
    for (int s = 0; s <= steps; s++) {
        int px = x0 + (x1 - x0) * s / steps;
        int py = y0 + (y1 - y0) * s / steps;
        if (text_fields[box_idx].is_box_touched(px, py)) {
            text_fields[box_idx].set_pixel(px, py);
            GUI_DrawPoint(px, py, BLACK, DOT_PIXEL_3X3, DOT_FILL_AROUND);
        }
    }
}

void TP_DrawDigitBoard(void)
{
    if (prevent_interaction()) return;

    TP_Scan(0);
    spi_init(SPI_PORT, 10000000);

    uint32_t now_ms = to_ms_since_boot(get_absolute_time());
    if (sTP_DEV.chStatus & TP_PRESS_DOWN) {
        s_user_touched = true;
        sTP_Draw.Color = BLACK;

        if (login_button->is_pressed(sTP_Draw.Xpoint, sTP_Draw.Ypoint)) {
            s_active_box = -1;
            printf("Login button pressed.\n");
            login_button->call_cb();
        } else if (clear_button->is_pressed(sTP_Draw.Xpoint, sTP_Draw.Ypoint)) {
            s_active_box = -1;
            printf("Clear button pressed.\n");
            clear_button->call_cb();
        } else if (demo_button->is_pressed(sTP_Draw.Xpoint, sTP_Draw.Ypoint)) {
            s_active_box = -1;
            demo_button->call_cb();
        } else if (sTP_Draw.Ypoint >= BOX_START_Y && sTP_Draw.Ypoint < BOX_START_Y + BOX_SIZE) {
            for (int i = 0; i < DIGIT_INPUT_COUNT; i++) {
                if (text_fields[i].is_box_touched(sTP_Draw.Xpoint, sTP_Draw.Ypoint)) {
                    if (s_active_box == i && (now_ms - s_last_touch_ms) < 120 && s_last_x >= 0) {
                        draw_stroke_segment(i, s_last_x, s_last_y, sTP_Draw.Xpoint, sTP_Draw.Ypoint);
                    } else {
                        text_fields[i].set_pixel(sTP_Draw.Xpoint, sTP_Draw.Ypoint);
                        GUI_DrawPoint(sTP_Draw.Xpoint, sTP_Draw.Ypoint, BLACK, DOT_PIXEL_3X3, DOT_FILL_AROUND);
                    }
                    s_active_box = i;
                    s_last_x = sTP_Draw.Xpoint;
                    s_last_y = sTP_Draw.Ypoint;
                    s_last_touch_ms = now_ms;
                    break;
                }
            }
        } else {
            s_active_box = -1;
        }
        spi_init(SPI_PORT, 5000000);
    } else {
        s_active_box = -1;
        s_last_x = -1;
        s_last_y = -1;
    }
    SPI4W_Write_Byte(0xFF);
}

void TP_DrawSuccess(void)
{
    LCD_Clear(LCD_BACKGROUND);
    TP_DrawHeader();
    int screen_center_x = LCD_W / 2;
    int screen_center_y = LCD_H / 2;
    GUI_DisString_EN(screen_center_x - 110, screen_center_y - 10,
                     "Login Success!", &Font24, WHITE, GREEN);
    GUI_DisString_EN(screen_center_x - 135, screen_center_y + 25,
                     "Switching to App 2 (OCR)...", &Font16, WHITE, BLACK);
}

void Digit_Init(LCD_SCAN_DIR lcd_scan_dir, DigitInference_t* _inference)
{
    LCD_Init(lcd_scan_dir, 1000);
    TP_Init(lcd_scan_dir, &sTP_DEV, &sTP_Draw);
    TP_GetAdFac();

    inference = _inference;
    inference->state = DEFAULT;

    login_button = new Button(LOGIN_BUTTON_X0, LOGIN_BUTTON_Y0, BUTTON_W, BUTTON_H, "LOGIN", DOT_PIXEL_2X2, BLUE, WHITE, 24, 12);
    login_button->set_callback(on_login_button_pressed);
    clear_button = new Button(CLEAR_BUTTON_X0, CLEAR_BUTTON_Y0, BUTTON_W, BUTTON_H, "CLEAR", DOT_PIXEL_2X2, RED, WHITE, 24, 12);
    clear_button->set_callback(on_clear_button_pressed);
    demo_button = new Button(LCD_W - 86, 68, 76, 30, "DEMO", DOT_PIXEL_2X2, GREEN, WHITE, 12, 7);
    demo_button->set_callback(on_demo_button_pressed);
    s_user_touched = false;

    uint16_t box_start_x = (LCD_W - BOX_TOTAL_W) / 2;
    for (int i = 0; i < DIGIT_INPUT_COUNT; i++) {
        uint16_t x = box_start_x + i * (BOX_SIZE + 2 * BORDER_THICKNESS + SPACE_BETWEEN_BOXES) - BORDER_THICKNESS;
        uint16_t y = BOX_START_Y - BORDER_THICKNESS;
        text_fields[i] = TextField(x, y, BOX_SIZE, BOX_SIZE);
        reset_user_input(&inference->UserInputs[i], i);
    }

    reset_display();
}
