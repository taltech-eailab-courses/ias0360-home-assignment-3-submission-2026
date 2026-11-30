// Standalone Sub-application 2 test: verifies the MENU -> LOGOUT dropdown without jumping.

#include <cstdio>

#include "hardware/sync.h"
#include "pico/multicore.h"
#include "pico/stdio_usb.h"
#include "pico/stdlib.h"

extern "C" {
#include "DEV_Config.h"
}
#include "LCD_app.h"

static volatile bool g_reset_requested = false;

static void core1_entry(void) {
  while (true) {
    if (g_reset_requested) {
      g_reset_requested = false;
      LCD_reset_screen("SUB-APP 2 TEST");
    }
    TP_DrawBoard();
  }
}

int main(void) {
  System_Init();
  sleep_ms(150);

  LCD_SCAN_DIR lcd_scan_dir = SCAN_DIR_DFT;
  LCD_screen_init(lcd_scan_dir, "SUB-APP 2 TEST");

  multicore_launch_core1(core1_entry);

  bool usb_was_connected = false;

  while (true) {
    bool usb_now = stdio_usb_connected();
    if (usb_now && !usb_was_connected) {
      sleep_ms(100);
      printf("\n=== Sub-application 2: authenticated screen test ===\n");
      printf("Mode: standalone (jump disabled)\n");
    }
    usb_was_connected = usb_now;

    if (!multicore_fifo_rvalid()) {
      sleep_ms(10);
      continue;
    }
    uint32_t flag = multicore_fifo_pop_blocking();
    if (flag == CORE1_EXIT_FLAG) {
      printf("Standalone test (skipping jump)\n");
      sleep_ms(500);
      g_reset_requested = true;
    }
  }

  return 0;
}
