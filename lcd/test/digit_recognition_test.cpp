// Standalone Sub-application 1 test: logs real-time touch predictions over USB serial.

#include <cstdio>

#include "DEV_Config.h"
#include "LCD_Driver.h"
#include "LCD_GUI.h"
#include "LCD_Touch.h"
#include "hardware/sync.h"
#include "mnist_model_data.h"
#include "model.h"
#include "model_settings.h"
#include "pico/multicore.h"
#include "pico/stdio_usb.h"
#include "pico/stdlib.h"

INFERENCE inference;
Model ml_model;

static void core1_entry(void) {
  while (true) {
    TP_DrawBoard();
  }
}

static void print_ascii_preview(const uint8_t* pixels) {
  static const char* kShade = " .:-=+*#%@";
  for (int r = 0; r < INPUT_IMAGE_SIZE; ++r) {
    printf("  ");
    for (int c = 0; c < INPUT_IMAGE_SIZE; ++c) {
      int v = pixels[r * INPUT_IMAGE_SIZE + c];
      printf("%c", kShade[(v * 9) / 255]);
    }
    printf("\n");
  }
}

int main(void) {
  System_Init();
  sleep_ms(200);

  LCD_SCAN_DIR lcd_scan_dir = SCAN_DIR_DFT;
  LCD_Init(lcd_scan_dir, 1000);
  TP_Init(lcd_scan_dir);
  TP_GetAdFac();

  reset_inference(&inference);
  set_gui_header("DIGIT TEST MODE", "Draw 1-3 digits and tap LOGIN");
  init_gui();

  if (!ml_model.setup()) {
    printf("ERROR: Failed to initialize ML model!\n");
    snprintf(inference.StatusMsg, sizeof(inference.StatusMsg),
             "Model init failed!");
    inference.StatusColor = RED;
    inference.StatusDirty = true;
    while (true) {
      tight_loop_contents();
    }
  }

  multicore_launch_core1(core1_entry);

  int total_samples = 0;
  bool usb_was_connected = false;

  while (true) {
    bool usb_now = stdio_usb_connected();
    if (usb_now && !usb_was_connected) {
      sleep_ms(100);
      printf("\n=== Sub-application 1: digit recognition test ===\n");
      printf("Mode: standalone (jump disabled)\n");
      printf("Model: %d B | Arena used: %zu/%d B\n", mnist_model_data_len,
             ml_model.arena_used_bytes(), arena_size);
      printf("CSV: SAMPLE,sample_num,box,pred,latency_us,s0,s1,s2,s3,s4,s5,s6,s7,s8,s9\n");
    }
    usb_was_connected = usb_now;

    if (!multicore_fifo_rvalid()) {
      sleep_ms(10);
      continue;
    }
    uint32_t flag = multicore_fifo_pop_blocking();
    if (flag != MULTICORE_RUN_INFERENCE_FLAG) {
      continue;
    }

    int batch_count = 0;
    int64_t batch_us = 0;

    for (int idx = 0; idx < DIGIT_INPUT_COUNT; ++idx) {
      if (!inference.UserInputs[idx].HasStroke) {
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

      if (pred < 0) {
        inference.UserInputs[idx].PredictedDigit = UNKNOWN_PREDICTION;
        continue;
      }

      inference.UserInputs[idx].PredictedDigit = static_cast<int8_t>(pred);
      total_samples++;
      batch_count++;
      batch_us += infer_us;

      float scores[kCategoryCount] = {0};
      ml_model.get_output_scores(scores, kCategoryCount);

      printf("SAMPLE,%d,%d,%d,%lld", total_samples, idx, pred,
             (long long)infer_us);
      for (int c = 0; c < kCategoryCount; ++c) {
        printf(",%.3f", scores[c]);
      }
      printf("\n");
      print_ascii_preview(drawn);
    }

    if (batch_count > 0) {
      snprintf(inference.StatusMsg, sizeof(inference.StatusMsg),
               "Logged +%d (Total: %d | %lld us)", batch_count, total_samples,
               (long long)(batch_us / batch_count));
      inference.StatusColor = BLUE;
    } else {
      snprintf(inference.StatusMsg, sizeof(inference.StatusMsg),
               "Draw a digit before LOGIN!");
      inference.StatusColor = RED;
    }
    inference.StatusDirty = true;

    __dmb();
    inference.IsProcessing = false;
  }

  return 0;
}
