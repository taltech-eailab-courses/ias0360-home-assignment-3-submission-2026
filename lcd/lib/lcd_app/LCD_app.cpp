#include "LCD_app.h"

#include <stdio.h>
#include <string.h>

#include "pico/multicore.h"

static Button* menu_button = nullptr;
static Button* logout_button = nullptr;
static Button* close_button = nullptr;

static TP_DEV sTP_DEV;
static TP_DRAW sTP_Draw;

static bool dropdown_open = false;
static const char* current_title = "SUB-APP 2";

// Header and dropdown geometry (flush right at x = 470, equal 8 px padding)
static constexpr int kHeaderH = 48;
static constexpr int kMenuW = 110;
static constexpr int kMenuH = 34;
static constexpr int kMenuX = LCD_W - kMenuW - 10;  // 360..470
static constexpr int kMenuY = (kHeaderH - kMenuH) / 2;  // 7..41

static constexpr int kDropPad = 8;
static constexpr int kDropBtnW = 120;
static constexpr int kDropBtnH = 36;
static constexpr int kDropW = kDropBtnW + 2 * kDropPad;  // 136
static constexpr int kDropH = 2 * kDropBtnH + 3 * kDropPad;  // 96
static constexpr int kDropX = (kMenuX + kMenuW) - kDropW;  // 334..470
static constexpr int kDropY = kHeaderH + 2;

static void draw_centered_text(int bx, int by, int bw, int bh,
                               const char* text, sFONT* font,
                               COLOR bg, COLOR fg) {
    int text_w = static_cast<int>(strlen(text)) * font->Width;
    int tx = bx + (bw - text_w) / 2;
    int ty = by + (bh - font->Height) / 2;
    if (tx < 2) tx = 2;
    if (ty < 0) ty = 0;
    GUI_DisString_EN(tx, ty, text, font, bg, fg);
}

static uint8_t btn_center_x(int btn_w, const char* label) {
    int text_w = static_cast<int>(strlen(label)) * Font20.Width;
    return static_cast<uint8_t>((btn_w - text_w) / 2);
}

static uint8_t btn_center_y(int btn_h) {
    return static_cast<uint8_t>((btn_h - Font20.Height) / 2);
}

static void draw_main_body(void) {
    GUI_DrawRectangle(0, kHeaderH, LCD_W, LCD_H, WHITE, DRAW_FULL, DOT_PIXEL_1X1);

    // Vertically center the 4-line block (140 px tall) inside body [48, 320)
    const int body_h = LCD_H - kHeaderH;  // 272 px
    const int block_h = 24 + 20 + 20 + 34 + 16 + 10 + 16;  // 140 px
    const int y0 = kHeaderH + (body_h - block_h) / 2;  // 114 px

    draw_centered_text(0, y0, LCD_W, Font24.Height,
                       "ACCESS GRANTED", &Font24, WHITE, GREEN);
    draw_centered_text(0, y0 + 44, LCD_W, Font20.Height,
                       "Sub-application 2 active", &Font20, WHITE, BLACK);
    draw_centered_text(0, y0 + 98, LCD_W, Font16.Height,
                       "Tap MENU -> LOGOUT to return", &Font16, WHITE, BLUE);
    draw_centered_text(0, y0 + 124, LCD_W, Font16.Height,
                       "to sub-application 1", &Font16, WHITE, BLUE);
}

static void draw_dropdown(void) {
    GUI_DrawRectangle(kDropX, kDropY, kDropX + kDropW, kDropY + kDropH,
                      WHITE, DRAW_FULL, DOT_PIXEL_1X1);
    GUI_DrawRectangle(kDropX, kDropY, kDropX + kDropW, kDropY + kDropH,
                      BLACK, DRAW_EMPTY, DOT_PIXEL_2X2);
    logout_button->draw();
    close_button->draw();
}

static void on_menu_pressed(void) {
    dropdown_open = !dropdown_open;
    if (dropdown_open) {
        printf("Dropdown menu opened\n");
        draw_dropdown();
    } else {
        printf("Dropdown menu closed\n");
        draw_main_body();
    }
}

static void on_close_pressed(void) {
    dropdown_open = false;
    printf("Dropdown menu closed\n");
    draw_main_body();
}

static void on_logout_pressed(void) {
    dropdown_open = false;
    printf("Logout button pressed\n");

    LCD_Clear(LCD_BACKGROUND);
    // Vertically center 2-line block (24 + 16 + 20 = 60 px) on 320 px screen
    const int y0 = (LCD_H - 60) / 2;  // 130 px
    draw_centered_text(0, y0, LCD_W, Font24.Height,
                       "Logging out...", &Font24, WHITE, RED);
    draw_centered_text(0, y0 + 40, LCD_W, Font20.Height,
                       "Switching to sub-application 1", &Font20, WHITE, BLACK);
    sleep_ms(800);

    multicore_fifo_push_blocking(CORE1_EXIT_FLAG);
}

void LCD_reset_screen(const char* title) {
    if (title != nullptr) {
        current_title = title;
    }
    dropdown_open = false;
    LCD_Clear(LCD_BACKGROUND);

    // Top header bar (title vertically centered at y = 14)
    GUI_DrawRectangle(0, 0, LCD_W, kHeaderH, BLUE, DRAW_FULL, DOT_PIXEL_1X1);
    GUI_DisString_EN(14, (kHeaderH - Font20.Height) / 2,
                     current_title, &Font20, BLUE, WHITE);
    menu_button->draw();

    draw_main_body();
}

void TP_DrawBoard(void) {
    TP_Scan(0);
    if (!(sTP_DEV.chStatus & TP_PRESS_DOWN)) {
        return;
    }

    int tx = sTP_Draw.Xpoint;
    int ty = sTP_Draw.Ypoint;
    if (tx >= LCD_W || ty >= LCD_H) {
        return;
    }

    if (menu_button->is_pressed(tx, ty)) {
        menu_button->call_cb();
        return;
    }

    if (dropdown_open) {
        if (logout_button->is_pressed(tx, ty)) {
            logout_button->call_cb();
        } else if (close_button->is_pressed(tx, ty)) {
            close_button->call_cb();
        }
    }
}

void LCD_screen_init(LCD_SCAN_DIR lcd_scan_dir, const char* title) {
    LCD_Init(lcd_scan_dir, 1000);
    TP_Init(lcd_scan_dir, &sTP_DEV, &sTP_Draw);
    TP_GetAdFac();

    if (menu_button == nullptr) {
        menu_button = new Button(kMenuX, kMenuY, kMenuW, kMenuH,
                                 "MENU", DOT_PIXEL_1X1, WHITE, BLUE,
                                 btn_center_x(kMenuW, "MENU"),
                                 btn_center_y(kMenuH));
        menu_button->set_callback(on_menu_pressed);
    }

    if (logout_button == nullptr) {
        logout_button = new Button(kDropX + kDropPad, kDropY + kDropPad,
                                   kDropBtnW, kDropBtnH,
                                   "LOGOUT", DOT_PIXEL_1X1, RED, WHITE,
                                   btn_center_x(kDropBtnW, "LOGOUT"),
                                   btn_center_y(kDropBtnH));
        logout_button->set_callback(on_logout_pressed);
    }

    if (close_button == nullptr) {
        close_button = new Button(kDropX + kDropPad,
                                  kDropY + kDropBtnH + 2 * kDropPad,
                                  kDropBtnW, kDropBtnH,
                                  "CLOSE", DOT_PIXEL_1X1, BLUE, WHITE,
                                  btn_center_x(kDropBtnW, "CLOSE"),
                                  btn_center_y(kDropBtnH));
        close_button->set_callback(on_close_pressed);
    }

    LCD_reset_screen(title);
}
