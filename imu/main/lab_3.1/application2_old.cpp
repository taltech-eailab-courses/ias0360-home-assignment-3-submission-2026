#include "pico/stdlib.h"
#include "pico/multicore.h"

extern "C" {
    #include "DEV_Config.h"
}

#include "LCD_app.h"
#include "LCD_GUI.h"
#include "context.h"

static TP_DEV touch_device;
static TP_DRAW touch_draw;

int main(void)
{
    System_Init();

    // Initialize LCD and touchscreen
    LCD_Init(SCAN_DIR_DFT, 1000);

    TP_Init(SCAN_DIR_DFT, &touch_device, &touch_draw);

    TP_GetAdFac();

    LCD_Clear(WHITE);

    // Display application title
    GUI_DisString_EN(
        30, 40,
        "APPLICATION 2",
        &Font24, WHITE, GREEN
    );

    GUI_DisString_EN(
        30, 80,
        "Authentication successful!",
        &Font16, WHITE, BLACK
    );

    // Create Logout button
    Button logout_button(
        BUTTON_X0,
        BUTTON_Y0,
        BUTTON_W,
        BUTTON_H,
        "LOGOUT",
        DOT_PIXEL_2X2,
        RED,
        WHITE,
        24,
        13
    );

    logout_button.draw();

    while (true) {

        TP_Scan(0);

        if (touch_device.chStatus & TP_PRESS_DOWN) {

            if (logout_button.is_pressed(
                    touch_draw.Xpoint,
                    touch_draw.Ypoint)) {

                LCD_Clear(WHITE);

                GUI_DisString_EN(
                    30, 80,
                    "Logging out...",
                    &Font24, WHITE, BLUE
                );

                sleep_ms(1000);

                // Return to authentication application
                jump_to_image(APP1_OFFSET);
            }
        }

        SPI4W_Write_Byte(0xFF);

        sleep_ms(10);
    }

    return 0;
}