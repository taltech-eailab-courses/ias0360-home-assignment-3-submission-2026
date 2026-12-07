#include <cmath>
#include <cstdlib>
#include <iostream>
#include <stdio.h>

#include "pico/stdlib.h"
#include "pico/multicore.h"
#include "pico/sync.h"
#include "hardware/watchdog.h"
#include "hardware/sync.h"

#include "LCD_Driver.h"
#include "LCD_Touch.h"
#include "LCD_GUI.h"
#include "DEV_Config.h"

#include "model.h"
#include "model_settings.h"
#include "mnist_model_data.h"

using namespace std;
#define HALT_CORE_1() while (1) { tight_loop_contents(); }

INFERENCE inference;
Model ml_model;

mutex_t mutex;  // Declare a mutex

// Authentication password
const int password[3] = {2, 5, 8};

// Check if the predicted digits match the password
bool check_authentication() {

    if (DIGIT_INPUT_COUNT != 3) {
        return false;
    }

    for (int i = 0; i < 3; i++) {

        if (inference.UserInputs[i].PredictedDigit
            != password[i]) {

            return false;
        }
    }

    return true;
}

// Existing Core 1 function


// run core1 loop that displays UI and handles user touch input
void core1_entry() {
    uint16_t cnt = 0;
    while (true) {
      for (cnt = 1000; cnt > 2; cnt--)
      {
        LCD_SetBackLight(1000);

        // pass the ML inputs, output, and semaphore
        TP_DrawBoard();
      }
    }
}

int main(void)
{
    System_Init();
    mutex_init(&mutex);  // Initialize the mutex

    sleep_ms(5000);

    // initialize LCD display
    LCD_SCAN_DIR  lcd_scan_dir = SCAN_DIR_DFT;
    LCD_Init(lcd_scan_dir, 1000);
    TP_Init(lcd_scan_dir);
    LCD_SCAN_DIR bmp_scan_dir = D2U_R2L;
    TP_GetAdFac();
    reset_inference(&inference);
    init_gui();

    // run core1 loop that handles user interface
    multicore_launch_core1(core1_entry);

    // initialize ML model
    if (!ml_model.setup()) {
        printf("Failed to initialize ML model!\n");
        HALT_CORE_1();
    }
    printf("Model initialized\n");

    while (true) {
        // Block the process until data being filled
        uint32_t g = multicore_fifo_pop_blocking();

        // Acquire the mutex (blocking)
        mutex_enter_blocking(&mutex);

        inference.IsProcessing = true;

        // Run inference on each of the DIGIT_INPUT_COUNT boxes the user drew.
        for (int index = 0; index < DIGIT_INPUT_COUNT; index++) {
          const uint8_t* drawn_digit = inference.UserInputs[index].InputData;

          // Print the drawn digit to the serial console for debugging.
          for (int i = 0; i < INPUT_IMAGE_SIZE; i++) {
              for (int j = 0; j < INPUT_IMAGE_SIZE; j++) {
                  printf("%3d", drawn_digit[i * INPUT_IMAGE_SIZE + j]);
              }
              printf("\n");
          }

          if (!ml_model.set_input_image(drawn_digit)) {
              printf("Failed to set input image\n");
              inference.UserInputs[index].PredictedDigit = UNKNOWN_PREDICTION;
              continue;
          }

        //   int result = ml_model.predict();

        absolute_time_t start = get_absolute_time();

        int result = ml_model.predict();

        int64_t inference_us = absolute_time_diff_us(
            start,
            get_absolute_time()
        );

        printf("Predicted digit: %d\n", result);
        printf("Inference time: %.3f ms\n",
            inference_us / 1000.0);


          if (result == -1) {
              printf("Failed to run inference\n");
              inference.UserInputs[index].PredictedDigit = UNKNOWN_PREDICTION;
          } else {
              printf("Predicted: %d\n", result);
              inference.UserInputs[index].PredictedDigit = result;
          }
          sleep_ms(200);
        }

        // printf("Inference pass finished.\n");

        // inference.IsProcessing = false;

        // // Return the resource
        // mutex_exit(&mutex);

        printf("Inference pass finished.\n");

        // Check authentication after all digits are predicted
        bool authenticated = check_authentication();

        if (authenticated) {
            printf("Authentication successful!\n");
        } else {
            printf("Authentication failed!\n");
        }

        inference.IsProcessing = false;

        // Release the mutex
        mutex_exit(&mutex);

        // Application context switching
        if (authenticated) {
            // TODO: Call the context-switching
            // function from Lab 3.1 here.
        }
    }
    return 0;
}
