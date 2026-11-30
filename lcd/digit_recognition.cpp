// Sub-application 1: 3-digit touchscreen authentication, then jump to App 2.

#include <cstdio>

#include "DEV_Config.h"
#include "LCD_Driver.h"
#include "LCD_GUI.h"
#include "LCD_Touch.h"
#include "context.h"
#include "hardware/sync.h"
#include "mnist_model_data.h"
#include "model.h"
#include "model_settings.h"
#include "pico/multicore.h"
#include "pico/stdlib.h"

// Predefined 3-digit authentication sequence (change if desired)
static constexpr int AUTH_PASSCODE[DIGIT_INPUT_COUNT] = {1, 2, 3};

INFERENCE inference;
Model ml_model;

static void core1_entry(void) {
  while (true) {
    TP_DrawBoard();
  }
}

int main(void) {
  System_Init();
  sleep_ms(150);

  LCD_SCAN_DIR lcd_scan_dir = SCAN_DIR_DFT;
  LCD_Init(lcd_scan_dir, 1000);
  TP_Init(lcd_scan_dir);
  TP_GetAdFac();

  reset_inference(&inference);
  set_gui_header("SUB-APP 1: AUTH", "Draw 3-digit PIN and tap LOGIN");
  init_gui();

  if (!ml_model.setup()) {
    printf("ERROR: Failed to initialize ML model!\n");
    while (true) {
      tight_loop_contents();
    }
  }

  multicore_launch_core1(core1_entry);

  printf("\n=== Sub-application 1: digit authentication ===\n");
  printf("Flash slot: 0x%X | Jump target: 0x%X\n",
         XIP_BASE, XIP_BASE + APP2_OFFSET);
  printf("Model: %d B | Arena used: %zu/%d B\n",
         mnist_model_data_len, ml_model.arena_used_bytes(), arena_size);

  bool authenticated = false;

  while (!authenticated) {
    uint32_t flag = multicore_fifo_pop_blocking();
    if (flag != MULTICORE_RUN_INFERENCE_FLAG) {
      continue;
    }

    int preds[DIGIT_INPUT_COUNT] = {-1, -1, -1};
    bool all_drawn = true;

    for (int idx = 0; idx < DIGIT_INPUT_COUNT; ++idx) {
      if (!inference.UserInputs[idx].HasStroke) {
        all_drawn = false;
        inference.UserInputs[idx].PredictedDigit = UNKNOWN_PREDICTION;
        continue;
      }

      const uint8_t* drawn = inference.UserInputs[idx].InputData;
      if (!ml_model.set_input_image(drawn)) {
        inference.UserInputs[idx].PredictedDigit = UNKNOWN_PREDICTION;
        continue;
      }

      absolute_time_t t0 = get_absolute_time();
      int pred = ml_model.predict();
      int64_t infer_us = absolute_time_diff_us(t0, get_absolute_time());

      preds[idx] = pred;
      inference.UserInputs[idx].PredictedDigit =
          (pred >= 0) ? static_cast<int8_t>(pred) : UNKNOWN_PREDICTION;

      printf("Box %d -> predicted=%d (%lld us)\n", idx, pred,
             (long long)infer_us);
    }

    if (!all_drawn) {
      snprintf(inference.StatusMsg, sizeof(inference.StatusMsg),
               "Draw all 3 digits first!");
      inference.StatusColor = RED;
    } else if (preds[0] == AUTH_PASSCODE[0] && preds[1] == AUTH_PASSCODE[1] &&
               preds[2] == AUTH_PASSCODE[2]) {
      authenticated = true;
      snprintf(inference.StatusMsg, sizeof(inference.StatusMsg),
               "AUTH OK (%d-%d-%d) | Switching...", preds[0], preds[1],
               preds[2]);
      inference.StatusColor = GREEN;
      inference.RequestExit = true;
      printf("Authentication succeeded (switching...)\n");
    } else {
      snprintf(inference.StatusMsg, sizeof(inference.StatusMsg),
               "Denied (got %d-%d-%d) | Retry!", preds[0], preds[1], preds[2]);
      inference.StatusColor = RED;
      printf("Authentication failed (got %d-%d-%d, expected %d-%d-%d)\n",
             preds[0], preds[1], preds[2], AUTH_PASSCODE[0], AUTH_PASSCODE[1],
             AUTH_PASSCODE[2]);
    }

    inference.StatusDirty = true;
    __dmb();
    inference.IsProcessing = false;
  }

  // Wait for Core 1 to finish drawing confirmation banner and park cleanly
  while (true) {
    uint32_t ack = multicore_fifo_pop_blocking();
    if (ack == CORE1_EXIT_ACK_FLAG) {
      break;
    }
  }

  printf("Resetting Core 1\n");
  multicore_reset_core1();
  sleep_ms(50);

  jump_to_image(APP2_OFFSET);
  return 0;
}
