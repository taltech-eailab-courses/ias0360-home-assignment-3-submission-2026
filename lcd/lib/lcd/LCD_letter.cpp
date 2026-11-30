#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>
#include "pico/multicore.h"

#include "LCD_letter.h"

static OCR_Inference* inference;
static TextField* text_field;
static Button* send_button;
static Button* clear_button;
static Button* menu_button;
static Button* back_button;
static Button* logout_button;

static bool is_menu_open = false;
static int s_last_x = -1;
static int s_last_y = -1;
static uint32_t s_last_touch_ms = 0;

static char s_prog_label[56] = "";
static int s_prog_pct = 0;
static int s_prog_total_pkts = 0;
static bool s_prog_anim = false;
static uint32_t s_prog_frame = 0;
static uint32_t s_prog_last_ms = 0;
static bool s_prog_frame_drawn = false;

TP_DEV sTP_DEV;
TP_DRAW sTP_Draw;

static const uint8_t sKernel[KERNEL_SIZE * KERNEL_SIZE] = {
    58, 44, 58,
    44, 76, 44,
    58, 44, 58
};

static bool prevent_interaction(void)
{
    return (inference != NULL && (inference->state == PROCESSING || inference->state == SUCCESS));
}

// Preprocess the 380x140 TextField binary canvas (inner 360x120 region with MARGIN=10)
// into a 180x60 (10,800-byte) grayscale OCR buffer using 3x3 kernel thickening + 2x2 average pooling
// in O(1) stack memory (zero static .bss buffer, saving 86.4 KB of RP2040 SRAM).
static inline uint8_t convolve_pixel_3x3(const uint8_t* raw, int x, int y)
{
    uint16_t v = 0;
    for (int ky = -1; ky <= 1; ky++) {
        int sy = y - ky;
        if (sy < 0 || sy >= DATA_SIZE_H) continue;
        int raw_y = sy + MARGIN;
        for (int kx = -1; kx <= 1; kx++) {
            int sx = x - kx;
            if (sx < 0 || sx >= DATA_SIZE_W) continue;
            if (raw[raw_y * BOX_W + (sx + MARGIN)]) {
                v += sKernel[(ky + 1) * KERNEL_SIZE + (kx + 1)];
            }
        }
    }
    return (v > 255) ? 255 : static_cast<uint8_t>(v);
}

static void preprocess_letter_canvas(const TextField& field, uint8_t* out_180x60)
{
    const uint8_t* raw = field.data();
    for (int ry = 0; ry < RESULT_H; ry++) {
        for (int rx = 0; rx < RESULT_W; rx++) {
            uint16_t sum = static_cast<uint16_t>(convolve_pixel_3x3(raw, 2 * rx,     2 * ry))
                         + static_cast<uint16_t>(convolve_pixel_3x3(raw, 2 * rx + 1, 2 * ry))
                         + static_cast<uint16_t>(convolve_pixel_3x3(raw, 2 * rx,     2 * ry + 1))
                         + static_cast<uint16_t>(convolve_pixel_3x3(raw, 2 * rx + 1, 2 * ry + 1));
            out_180x60[ry * RESULT_W + rx] = static_cast<uint8_t>(sum / 4);
        }
    }
}

static void render_progress_bar_track(int percent, int total_packets, bool animated, uint32_t frame)
{
    const int bar_x0 = BOX_X0 + 6;
    const int bar_y0 = 244;
    const int bar_w  = BOX_W - 12; // 368 px
    const int bar_x1 = bar_x0 + bar_w;
    const int bar_y1 = 258;

    int clamped = (percent < 0) ? 0 : (percent > 100 ? 100 : percent);
    int fill_w = (bar_w * clamped) / 100;
    COLOR fill_col = (percent < 0) ? RED : (clamped >= 100 ? GREEN : BLUE);

    if (fill_w > 0) {
        LCD_SetArealColor(bar_x0, bar_y0, bar_x0 + fill_w, bar_y1, fill_col);
    }
    if (fill_w < bar_w) {
        LCD_SetArealColor(bar_x0 + fill_w, bar_y0, bar_x1, bar_y1, WHITE);
    }

    if (animated && percent >= 0 && clamped < 100) {
        const int pulse_w = 32;
        int travel = bar_w - pulse_w;
        int offset = static_cast<int>((frame * 24u) % static_cast<uint32_t>(travel + 1));
        int px0 = bar_x0 + offset;
        int px1 = px0 + pulse_w;
        int fill_end = bar_x0 + fill_w;

        // Bright cyan packet pulse gliding across filled/pending track
        if (px0 < fill_end) {
            int seg_end = (px1 < fill_end) ? px1 : fill_end;
            LCD_SetArealColor(px0, bar_y0 + 1, seg_end, bar_y1 - 1, CYAN);
        }
        if (px1 > fill_end) {
            int seg_start = (px0 > fill_end) ? px0 : fill_end;
            LCD_SetArealColor(seg_start, bar_y0 + 2, px1, bar_y1 - 2, GBLUE);
        }
    }

    // Subtle vertical packet slot dividers so chunked transfers are visibly segmented
    if (total_packets > 1 && total_packets <= 48) {
        for (int i = 1; i < total_packets; i++) {
            int tx = bar_x0 + (i * bar_w) / total_packets;
            COLOR tick_col = (tx < bar_x0 + fill_w) ? WHITE : GRAY;
            LCD_SetArealColor(tx, bar_y0, tx + 1, bar_y1, tick_col);
        }
    }
}

void TP_ClearOcrStatus(void)
{
    DEV_Digital_Write(SD_CS_PIN, 1);
    DEV_Digital_Write(TP_CS_PIN, 1);
    LCD_SetArealColor(BOX_X0, 223, BOX_X0 + BOX_W, 266, WHITE);
    s_prog_anim = false;
    s_prog_frame_drawn = false;
}

void TP_ShowOcrProgress(const char* label, int percent, int packet_idx, int total_packets, bool animated_wait)
{
    (void)packet_idx;
    if (text_field == NULL) return;
    DEV_Digital_Write(SD_CS_PIN, 1);
    DEV_Digital_Write(TP_CS_PIN, 1);

    snprintf(s_prog_label, sizeof(s_prog_label), "%.43s", label ? label : "");
    s_prog_pct = percent;
    s_prog_total_pkts = total_packets;
    s_prog_anim = animated_wait;
    s_prog_last_ms = to_ms_since_boot(get_absolute_time());

    // Clear text header line
    LCD_SetArealColor(BOX_X0, 223, BOX_X0 + BOX_W, 241, WHITE);

    COLOR txt_col = (percent < 0) ? RED : (percent >= 100 ? GREEN : BLUE);
    GUI_DisString_EN(BOX_X0 + 4, 226, s_prog_label, &Font12, WHITE, txt_col);

    int clamped = (percent < 0) ? 0 : (percent > 100 ? 100 : percent);
    char pct_buf[8];
    snprintf(pct_buf, sizeof(pct_buf), "%3d%%", clamped);
    GUI_DisString_EN(BOX_X0 + BOX_W - 34, 226, pct_buf, &Font12, WHITE, BLACK);

    if (!s_prog_frame_drawn) {
        LCD_SetArealColor(BOX_X0, 241, BOX_X0 + BOX_W, 265, WHITE);
        GUI_DrawRectangle(BOX_X0 + 4, 242, BOX_X0 + BOX_W - 4, 260,
                          BLACK, DRAW_EMPTY, DOT_PIXEL_1X1);
        s_prog_frame_drawn = true;
    }

    render_progress_bar_track(percent, total_packets, animated_wait, s_prog_frame);
}

void TP_TickOcrProgressAnim(void)
{
    if (!s_prog_anim || text_field == NULL) return;
    uint32_t now_ms = to_ms_since_boot(get_absolute_time());
    if (now_ms - s_prog_last_ms < 105) return;

    s_prog_last_ms = now_ms;
    s_prog_frame++;

    DEV_Digital_Write(SD_CS_PIN, 1);
    DEV_Digital_Write(TP_CS_PIN, 1);

    static const char* kDots[4] = {"   ", ".  ", ".. ", "..."};
    size_t len = strlen(s_prog_label);
    int dot_x = BOX_X0 + 4 + static_cast<int>(len) * static_cast<int>(Font12.Width);
    if (dot_x + 24 < BOX_X0 + BOX_W - 36) {
        GUI_DisString_EN(dot_x, 226, kDots[s_prog_frame & 3u], &Font12, WHITE, BLUE);
    }

    render_progress_bar_track(s_prog_pct, s_prog_total_pkts, true, s_prog_frame);
}

void draw_ocr_prediction(void)
{
    if (inference != NULL && inference->response != NULL) {
        s_prog_anim = false;
        s_prog_frame_drawn = false;
        int result_y0 = text_field->get_y() + BOX_H + 4;
        LCD_SetArealColor(text_field->get_x(), 223,
                          text_field->get_x() + BOX_W, 266, WHITE);
        GUI_DrawRectangle(text_field->get_x(), result_y0,
                          text_field->get_x() + BOX_W, result_y0 + 34,
                          GREEN, DRAW_EMPTY, DOT_PIXEL_2X2);

        char display_buf[64];
        snprintf(display_buf, sizeof(display_buf), "Predicted: %.40s", inference->response);
        GUI_DisString_EN(text_field->get_x() + 12, result_y0 + 7,
                         display_buf, &Font20, WHITE, BLACK);
        free(inference->response);
        inference->response = NULL;
    }
}

void on_send_button_pressed(void)
{
    if (prevent_interaction()) return;
    TP_ShowOcrProgress("1/4 Compress 360x120->180x60 (10.8KB)", 10, 0, 0, false);
    preprocess_letter_canvas(*text_field, inference->data);
    TP_ShowOcrProgress("1/4 Compressed 10,800B -> SD next", 18, 0, 0, false);
    printf("Letter canvas preprocessed to %dx%d (%d bytes). Starting SD + chunked HTTP.\r\n",
           RESULT_W, RESULT_H, DATA_SIZE);

    // Park Core 1 out of SPI before waking Core 0 for SD + animated HTTP transfer
    inference->state = PROCESSING;
    multicore_fifo_push_blocking(OCR_MULTICORE_RUN_INFERENCE_FLAG);
}

void reset_user_input(void)
{
    if (inference != NULL) {
        memset(inference->data, 0, sizeof(inference->data));
        if (inference->response != NULL) {
            free(inference->response);
            inference->response = NULL;
        }
        inference->state = DEFAULT;
    }
    s_last_x = -1;
    s_last_y = -1;
    text_field->clear_data();
}

void reset_display(void)
{
    s_prog_anim = false;
    s_prog_frame_drawn = false;
    LCD_Clear(LCD_BACKGROUND);
    TP_DrawHeader();
    menu_button->draw();
    send_button->draw();
    clear_button->draw();
    text_field->draw_box();
}

void on_clear_button_pressed(void)
{
    if (prevent_interaction()) return;
    reset_user_input();
    reset_display();
}

void on_menu_button_pressed(void)
{
    if (prevent_interaction()) return;
    printf("Menu button pressed.\n");
    reset_user_input();
    LCD_Clear(LCD_BACKGROUND);
    TP_DrawHeader();
    back_button->draw();
    logout_button->draw();
    is_menu_open = true;
}

void on_back_button_pressed(void)
{
    if (prevent_interaction()) return;
    printf("Back button pressed.\n");
    is_menu_open = false;
    reset_display();
}

void on_logout_button_pressed(void)
{
    if (prevent_interaction()) return;
    printf("Logging out...\n");
    inference->state = PROCESSING;
    LCD_Clear(LCD_BACKGROUND);
    int screen_center_x = LCD_W / 2;
    int screen_center_y = LCD_H / 2;
    GUI_DisString_EN(screen_center_x - 95, screen_center_y - 10, "Logged out!", &Font24, WHITE, BLACK);
    GUI_DisString_EN(screen_center_x - 130, screen_center_y + 24, "Returning to App 1...", &Font16, WHITE, BLACK);
    sleep_ms(600);
    multicore_fifo_push_blocking(CORE1_EXIT_FLAG);
}

static void draw_letter_segment(int x0, int y0, int x1, int y1)
{
    int steps = std::max(std::abs(x1 - x0), std::abs(y1 - y0)) / 2 + 1;
    for (int s = 0; s <= steps; s++) {
        int px = x0 + (x1 - x0) * s / steps;
        int py = y0 + (y1 - y0) * s / steps;
        if (text_field->is_box_touched(px, py)) {
            text_field->set_pixel(px, py);
            GUI_DrawPoint(px, py, BLACK, DOT_PIXEL_3X3, DOT_FILL_AROUND);
        }
    }
}

void TP_DrawBoard(void)
{
    if (prevent_interaction()) return;

    draw_ocr_prediction();
    TP_Scan(0);
    uint32_t now_ms = to_ms_since_boot(get_absolute_time());
    if (sTP_DEV.chStatus & TP_PRESS_DOWN) {
        spi_init(SPI_PORT, 10000000);
        sTP_Draw.Color = BLACK;

        if (is_menu_open) {
            s_last_x = -1;
            if (back_button->is_pressed(sTP_Draw.Xpoint, sTP_Draw.Ypoint)) {
                back_button->call_cb();
            } else if (logout_button->is_pressed(sTP_Draw.Xpoint, sTP_Draw.Ypoint)) {
                logout_button->call_cb();
            }
        } else {
            if (clear_button->is_pressed(sTP_Draw.Xpoint, sTP_Draw.Ypoint)) {
                s_last_x = -1;
                clear_button->call_cb();
            } else if (send_button->is_pressed(sTP_Draw.Xpoint, sTP_Draw.Ypoint)) {
                s_last_x = -1;
                send_button->call_cb();
            } else if (menu_button->is_pressed(sTP_Draw.Xpoint, sTP_Draw.Ypoint)) {
                s_last_x = -1;
                menu_button->call_cb();
            } else if (text_field->is_box_touched(sTP_Draw.Xpoint, sTP_Draw.Ypoint)) {
                if (s_last_x >= 0 && (now_ms - s_last_touch_ms) < 120) {
                    draw_letter_segment(s_last_x, s_last_y, sTP_Draw.Xpoint, sTP_Draw.Ypoint);
                } else {
                    text_field->set_pixel(sTP_Draw.Xpoint, sTP_Draw.Ypoint);
                    GUI_DrawPoint(sTP_Draw.Xpoint, sTP_Draw.Ypoint, BLACK, DOT_PIXEL_3X3, DOT_FILL_AROUND);
                }
                s_last_x = sTP_Draw.Xpoint;
                s_last_y = sTP_Draw.Ypoint;
                s_last_touch_ms = now_ms;
            } else {
                s_last_x = -1;
            }
        }
        spi_init(SPI_PORT, 5000000);
    } else {
        s_last_x = -1;
        s_last_y = -1;
    }
    SPI4W_Write_Byte(0xFF);
}

void TP_RenderOcrSampleOnBox(const uint8_t* img180x60)
{
    if (text_field == NULL || img180x60 == NULL) return;
    text_field->clear_data();
    text_field->draw_box();
    int bx = text_field->get_x() + MARGIN;
    int by = text_field->get_y() + MARGIN;
    for (int ry = 0; ry < RESULT_H; ry++) {
        for (int rx = 0; rx < RESULT_W; rx++) {
            if (img180x60[ry * RESULT_W + rx] > 48) {
                GUI_DrawPoint(bx + rx * 2, by + ry * 2, BLACK, DOT_PIXEL_2X2, DOT_FILL_AROUND);
            }
        }
    }
}

void Letter_Init(LCD_SCAN_DIR lcd_scan_dir, OCR_Inference* _inference)
{
    LCD_Init(lcd_scan_dir, 1000);
    TP_Init(lcd_scan_dir, &sTP_DEV, &sTP_Draw);
    TP_GetAdFac();

    inference = _inference;
    inference->state = DEFAULT;
    inference->response = NULL;
    is_menu_open = false;

    send_button = new Button(SEND_X0, SEND_Y0, BUTTON_W, BUTTON_H, "SEND", DOT_PIXEL_2X2, BLUE, WHITE, 22, 12);
    send_button->set_callback(on_send_button_pressed);
    clear_button = new Button(CLEAR_X0, CLEAR_Y0, BUTTON_W, BUTTON_H, "CLEAR", DOT_PIXEL_2X2, RED, WHITE, 18, 12);
    clear_button->set_callback(on_clear_button_pressed);

    menu_button = new Button(MENU_X0, MENU_Y0, 68, BUTTON_H, "MENU", DOT_PIXEL_2X2, GREEN, WHITE, 6, 12);
    menu_button->set_callback(on_menu_button_pressed);

    back_button = new Button(BACK_X0, BACK_Y0, MENU_BUTTON_W, BUTTON_H, "BACK", DOT_PIXEL_2X2, BLACK, WHITE, 30, 12);
    back_button->set_callback(on_back_button_pressed);

    logout_button = new Button(LOGOUT_X0, LOGOUT_Y0, MENU_BUTTON_W, BUTTON_H, "LOGOUT", DOT_PIXEL_2X2, RED, WHITE, 20, 12);
    logout_button->set_callback(on_logout_button_pressed);

    text_field = new TextField(BOX_X0, BOX_Y0, BOX_W, BOX_H);
    reset_display();
}
