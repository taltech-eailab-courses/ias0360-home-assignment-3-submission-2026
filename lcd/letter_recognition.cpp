// Sub-application 2 (linked at 0x10140000): authenticated screen with Logout jump back to App 1.

#include <cstdio>

#include "hardware/sync.h"
#include "pico/multicore.h"
#include "pico/stdlib.h"

extern "C" {
#include "DEV_Config.h"
}
#include "LCD_app.h"
#include "context.h"

static void core1_entry(void) {
  while (true) {
    TP_DrawBoard();
  }
}

int main(void) {
  System_Init();
  sleep_ms(150);

  LCD_SCAN_DIR lcd_scan_dir = SCAN_DIR_DFT;
  LCD_screen_init(lcd_scan_dir, "SUB-APP 2");

  multicore_launch_core1(core1_entry);

  printf("\n=== Sub-application 2: authenticated screen ===\n");
  printf("Flash slot: 0x%X | Jump target: 0x%X\n",
         XIP_BASE + APP2_OFFSET, XIP_BASE + APP1_OFFSET);

  while (true) {
    uint32_t flag = multicore_fifo_pop_blocking();
    if (flag == CORE1_EXIT_FLAG) {
      break;
    }
  }

  printf("Resetting Core 1\n");
  multicore_reset_core1();
  sleep_ms(50);

  jump_to_image(APP1_OFFSET);
  return 0;
}
