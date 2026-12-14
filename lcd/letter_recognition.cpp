extern "C" {
#include "DEV_Config.h"
}
#include "LCD_letter.h"
#include "context.h"

int main() {
    System_Init();
    static OCR_Inference inference;
    inference.server_enabled = false;
    Letter_Init(SCAN_DIR_DFT, &inference);
    while (!inference.logout_requested) {
        TP_DrawBoard();
        sleep_ms(5);
    }
    reboot_into_image(MNIST_APP_OFFSET);
    return 0;
}
