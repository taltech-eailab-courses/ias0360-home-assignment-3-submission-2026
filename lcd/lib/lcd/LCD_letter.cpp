#include <string.h>
#include <stdio.h>
#include <cstdint>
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

TP_DEV sTP_DEV;
TP_DRAW sTP_Draw;

static bool prevent_interaction(void) 
{
    return (inference != NULL && (inference->state == PROCESSING || inference->state == SUCCESS));
}


void draw_ocr_prediction(void)
{
    if (inference != NULL && inference->state == SUCCESS &&
        inference->response != NULL)
    {
        int result_y0 = text_field->get_y() + BOX_H + 8;
        GUI_DrawRectangle(text_field->get_x(), result_y0,
                        text_field->get_x() + BOX_W, result_y0 + 36,
                        GREEN, DRAW_EMPTY, DOT_PIXEL_2X2);
        
        char display_text[128];
        snprintf(display_text, sizeof(display_text), "Predicted: %.117s",
                 inference->response);
        GUI_DisString_EN(text_field->get_x() + 20, result_y0 + 8,
                         display_text, &Font20, WHITE, BLACK);
        free(inference->response);
        inference->response = NULL;
        inference->state = DEFAULT;
    }
}


void on_send_button_pressed(void)
{
    if (prevent_interaction()) return;
    // The text field is not modified while the state is PROCESSING.
    inference->raw_data = text_field->data();
    inference->state = PROCESSING;
    printf("Letter captured. Saving and sending for OCR.\n");

    multicore_fifo_push_blocking(OCR_MULTICORE_RUN_INFERENCE_FLAG);
}

void reset_user_input(void) 
{
    if (inference != NULL) {
        inference->raw_data = nullptr;
        memset(inference->data, 0, sizeof(inference->data));
        free(inference->response);
        inference->response = NULL;
        inference->state = DEFAULT;
    }
    text_field->clear_data();
}

void reset_display(void) {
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

    reset_display();
    reset_user_input();
}

void on_menu_button_pressed(void)
{
    if (prevent_interaction()) return;

    printf("Menu button pressed. (Not implemented)\n");
    reset_user_input();

    LCD_Clear(LCD_BACKGROUND);
    back_button->draw();
    logout_button->draw();
    is_menu_open = true;
}

void on_back_button_pressed(void)
{
    if (prevent_interaction()) return;
    printf("Back button pressed.\n");

    reset_display();
    is_menu_open = false;
}

void on_logout_button_pressed(void)
{
    if (prevent_interaction()) return;

    printf("Logging out...\n");
    inference->state = PROCESSING;
    LCD_Clear(LCD_BACKGROUND);
    int screen_center_x = LCD_W / 2;
    int screen_center_y = LCD_H / 2;
    GUI_DisString_EN(screen_center_x - (screen_center_x / 2), screen_center_y, "Logged out!", &Font24, WHITE, BLACK);
    GUI_DisString_EN(screen_center_x - (screen_center_x / 2), screen_center_y + 26, "Goodbye!", &Font20, WHITE, BLACK);
    sleep_ms(1000);
    multicore_fifo_push_blocking(CORE1_EXIT_FLAG);
}

void TP_DrawBoard(void)
{
    draw_ocr_prediction();
    if (prevent_interaction()) return;
    TP_Scan(0);
    if (sTP_DEV.chStatus & TP_PRESS_DOWN)
    { 
        spi_init(SPI_PORT, 10000000);
        sTP_Draw.Color = BLACK;

        // printf("horizontal x:%d,y:%d\n", sTP_Draw.Xpoint, sTP_Draw.Ypoint);
        if (is_menu_open) {
            printf("Menu touch x=%d y=%d\n", sTP_Draw.Xpoint, sTP_Draw.Ypoint);
            if (back_button->is_pressed(sTP_Draw.Xpoint, sTP_Draw.Ypoint))
            {
                printf("Back button pressed\n");
                back_button->call_cb();
            }
            else if (logout_button->is_pressed(sTP_Draw.Xpoint, sTP_Draw.Ypoint))
            {
                printf("Logout button pressed\n");
                logout_button->call_cb();
            }
        }
        else
        {
            if (clear_button->is_pressed(sTP_Draw.Xpoint, sTP_Draw.Ypoint))
            { 
                printf("Clear button pressed\n");
                clear_button->call_cb();
            }
            else if (send_button->is_pressed(sTP_Draw.Xpoint, sTP_Draw.Ypoint))
            { 
                printf("Send button pressed\n");
                send_button->call_cb();

            } 
            else if (menu_button->is_pressed(sTP_Draw.Xpoint, sTP_Draw.Ypoint))
            {
                printf("Menu button pressed\n");
                menu_button->call_cb();
            }
            else if (text_field->is_box_touched(sTP_Draw.Xpoint, sTP_Draw.Ypoint))
            {
                text_field->set_pixel(sTP_Draw.Xpoint, sTP_Draw.Ypoint);
                GUI_DrawPoint(sTP_Draw.Xpoint, sTP_Draw.Ypoint, BLACK, DOT_PIXEL_5X5, DOT_FILL_RIGHTUP);
            }
        }
        spi_init(SPI_PORT, 5000000);
    }
    SPI4W_Write_Byte(0xFF);
}


void Letter_Init(LCD_SCAN_DIR lcd_scan_dir, OCR_Inference* _inference)
{
    LCD_Init(lcd_scan_dir, 1000);
    TP_Init(lcd_scan_dir, &sTP_DEV, &sTP_Draw);

    TP_GetAdFac();

    inference = _inference;
    inference->state = DEFAULT;

    TP_DrawHeader();

    send_button = new Button(SEND_X0, SEND_Y0, BUTTON_W, BUTTON_H, "SEND", DOT_PIXEL_2X2, BLUE, WHITE, 22, 13);
    send_button->set_callback(on_send_button_pressed);
    clear_button = new Button(CLEAR_X0, CLEAR_Y0, BUTTON_W, BUTTON_H, "CLEAR", DOT_PIXEL_2X2, RED, WHITE, 18, 13);
    clear_button->set_callback(on_clear_button_pressed);

    menu_button = new Button(MENU_X0, MENU_Y0, 60, BUTTON_H, "MENU", DOT_PIXEL_2X2, GREEN, WHITE, 4, 13);
    menu_button->set_callback(on_menu_button_pressed);

    back_button = new Button(BACK_X0, BACK_Y0, MENU_BUTTON_W, BUTTON_H, "BACK", DOT_PIXEL_2X2, BLACK, WHITE, 30, 13);
    back_button->set_callback(on_back_button_pressed);

    logout_button = new Button(LOGOUT_X0, LOGOUT_Y0, MENU_BUTTON_W, BUTTON_H, "LOGOUT", DOT_PIXEL_2X2, RED, WHITE, 24, 13);
    logout_button->set_callback(on_logout_button_pressed);


    text_field = new TextField(BOX_X0, BOX_Y0, BOX_W, BOX_H);

    reset_display();
}
