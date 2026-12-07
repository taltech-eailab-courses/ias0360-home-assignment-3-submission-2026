#include <cmath>
#include <cstdlib>
#include <cstring>
#include <stdio.h>

#include "pico/stdlib.h"
#include "pico/multicore.h"
#include "pico/sync.h"
#include "hardware/watchdog.h"
#include "hardware/sync.h"

extern "C" {
    #include "LCD_Driver.h"
    #include "LCD_Touch.h"
    #include "LCD_GUI.h"
    #include "DEV_Config.h"
}

#include "context.h"
#include "model.h"
#include "LCD_digit.h"
#include "model_settings.h"
#include "mnist_model_data.h"

DigitInference_t inference;
Model ml_model;
mutex_t mutex;

static void core1_entry()
{
    while (true) {
        TP_DrawDigitBoard();
        busy_wait_ms(2);
    }
}

int main(void)
{
    System_Init();
    mutex_init(&mutex);

    sleep_ms(2000);
    printf("=== Sub-application 1: Digit Authentication ===\n");

    LCD_SCAN_DIR lcd_scan_dir = SCAN_DIR_DFT;
    Digit_Init(lcd_scan_dir, &inference);

    if (!ml_model.setup()) {
        printf("Failed to initialize ML model!\n");
        while (true) {
            tight_loop_contents();
        }
    }
    printf("Model initialized (arena used: %zu bytes)\n",
           ml_model.interpreter->arena_used_bytes());

    // Launch Core 1 for touchscreen UI handling
    multicore_launch_core1(core1_entry);

    uint32_t attempt_count = 0;

    while (true) {
        uint32_t g = multicore_fifo_pop_blocking();
        if (g == MULTICORE_DEMO_LOGIN_FLAG) {
            printf("Demo Login SUCCESS! Redirecting to Sub-application 2...\n");
            mutex_enter_blocking(&mutex);
            inference.state = SUCCESS;
            inference.result_ready = false;
            mutex_exit(&mutex);

            multicore_reset_core1();
            sleep_ms(20);
            TP_DrawSuccess();

            sleep_ms(3000);
            jump_to_image(OCR_APP_OFFSET);
        }
        if (g != MULTICORE_RUN_INFERENCE_FLAG) {
            continue;
        }

        mutex_enter_blocking(&mutex);
        inference.state = PROCESSING;
        attempt_count++;

        bool all_matched = true;
        printf("\n--- Authentication Attempt #%lu ---\n", (unsigned long)attempt_count);

        for (int index = 0; index < DIGIT_INPUT_COUNT; index++) {
            if (!ml_model.set_input_image(inference.UserInputs[index].InputData)) {
                printf("Box %d: Failed to load input tensor\n", index);
                inference.UserInputs[index].PredictedDigit = UNKNOWN_PREDICTION;
                all_matched = false;
                continue;
            }

            absolute_time_t inference_start = get_absolute_time();
            float confidence = 0.0f;
            int result = ml_model.predict(&confidence);
            int64_t inference_time_us = absolute_time_diff_us(inference_start, get_absolute_time());
            float inference_time_ms = inference_time_us / 1000.0f;

            if (result < 0) {
                printf("Box %d: Inference failed\n", index);
                inference.UserInputs[index].PredictedDigit = UNKNOWN_PREDICTION;
                all_matched = false;
            } else {
                int expected = inference.UserInputs[index].ExpectedDigit - '0';
                printf("Box %d: Expected=%d, Predicted=%d (conf=%.2f%%, latency=%.2f ms)\n",
                       index, expected, result, confidence * 100.0f, inference_time_ms);
                inference.UserInputs[index].PredictedDigit = static_cast<int8_t>(result);
                if (result != expected) {
                    all_matched = false;
                }
            }
            sleep_ms(50);
        }

        if (all_matched) {
            printf("Authentication SUCCESS! Redirecting to Sub-application 2...\n");
            inference.state = SUCCESS;
            inference.result_ready = false;
            mutex_exit(&mutex);

            // Stop Core 1 before drawing success screen so Core 0 has exclusive SPI1/LCD access
            multicore_reset_core1();
            sleep_ms(20);
            TP_DrawPredictedResult();
            TP_DrawSuccess();

            sleep_ms(3000);
            jump_to_image(OCR_APP_OFFSET);
        } else {
            printf("Authentication failed. Press CLEAR and try again.\n");
            inference.result_ready = true;
            inference.state = DEFAULT;
            mutex_exit(&mutex);
        }
    }

    return 0;
}
