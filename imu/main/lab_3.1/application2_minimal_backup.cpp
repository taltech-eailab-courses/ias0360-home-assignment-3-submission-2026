#include "pico/stdlib.h"

extern "C" {
    #include "DEV_Config.h"
}

#include "LCD_app.h"
#include "LCD_GUI.h"

int main(void)
{
    System_Init();

    LCD_Init(SCAN_DIR_DFT, 1000);

    LCD_Clear(WHITE);

    GUI_DisString_EN(
        30, 60,
        "APPLICATION 2",
        &Font24, WHITE, GREEN
    );

    GUI_DisString_EN(
        30, 100,
        "Context switching OK!",
        &Font20, WHITE, BLACK
    );

    while (true) {
        tight_loop_contents();
    }

    return 0;
}