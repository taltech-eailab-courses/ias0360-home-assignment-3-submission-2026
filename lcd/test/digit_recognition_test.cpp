#include <cstdint>
#include <cstdio>

#include "pico/cyw43_arch.h"
#include "pico/stdlib.h"
#include "pico/multicore.h"
#include "pico/sync.h"

extern "C" {
    #include "LCD_Driver.h"
    #include "LCD_Touch.h"
    #include "LCD_GUI.h"
    #include "DEV_Config.h"
}

#include "model.h"
#include "LCD_digit.h"
#include "model_settings.h"
#include "mnist_model_data.h"
#include "mnist_preprocessing.h"
#define HALT_CORE_1() while (1) { tight_loop_contents(); }

DigitInference_t inference;
Model ml_model;

uint32_t class_attempts[kCategoryCount] = {};
uint32_t class_correct[kCategoryCount] = {};
uint32_t total_attempts = 0;
uint32_t total_correct = 0;
uint64_t total_inference_us = 0;
uint32_t inference_count = 0;

void core1_entry() {
    while(true) {
        LCD_SetBackLight(1000);
        TP_DrawDigitBoard();
    }
}

static void record_result(int expected, int predicted)
{
    if (expected < 0 || expected >= kCategoryCount) return;
    ++class_attempts[expected];
    ++total_attempts;
    if (predicted == expected) {
        ++class_correct[expected];
        ++total_correct;
    }
}

static void print_statistics()
{
    printf("Correct: %u/%u\n", total_correct, total_attempts);
    if (inference_count > 0) {
        printf("Average inference latency: %llu us\n",
               static_cast<unsigned long long>(total_inference_us / inference_count));
    }
    int worst_class = -1;
    for (int digit = 0; digit < kCategoryCount; ++digit) {
        if (class_attempts[digit] == 0) {
            printf("Digit %d: no samples\n", digit);
            continue;
        }
        printf("Digit %d: %u/%u correct (%u%%)\n", digit,
               class_correct[digit], class_attempts[digit],
               100 * class_correct[digit] / class_attempts[digit]);
        if (worst_class < 0 ||
            class_correct[digit] * class_attempts[worst_class] <
                class_correct[worst_class] * class_attempts[digit]) {
            worst_class = digit;
        }
    }
    if (worst_class >= 0) {
        printf("Worst observed digit: %d\n", worst_class);
    }
    if (total_attempts < 50) {
        printf("Collect at least %u more samples for the 50-sample test.\n",
               50 - total_attempts);
    }
}

int main(void) 
{
    System_Init();
    sleep_ms(3000);

    LCD_SCAN_DIR lcd_scan_dir = SCAN_DIR_DFT;
    Digit_EnableTestLabels();
    Digit_Init(lcd_scan_dir, &inference);

    if (!ml_model.setup()) {
        printf("Failed to initialize ML model!\n");
        HALT_CORE_1();
    }
    int8_t* model_input = ml_model.input_data();
    if (model_input == nullptr) {
        printf("Cannot access model input.\n");
        HALT_CORE_1();
    }
    int byte_size = ml_model.byte_size();
    if (byte_size != kMaxImageSize) {
        printf("Unexpected model input size: %d\n", byte_size);
        HALT_CORE_1();
    }
    printf("Model: %d bytes; arena used: %u bytes\n", mnist_model_data_len,
           static_cast<unsigned>(ml_model.interpreter->arena_used_bytes()));
    printf("Input int8: scale=%u/1000000, zero_point=%d\n",
           static_cast<unsigned>(ml_model.input->params.scale * 1000000.0f),
           ml_model.input->params.zero_point);
    multicore_launch_core1(core1_entry);

    while (true) {
        multicore_fifo_pop_blocking();
        Digit_LockDisplay();

        inference.state = PROCESSING;

        for (int index = 0; index < DIGIT_INPUT_COUNT; ++index) {
            if (!quantize_mnist_image(
                    inference.UserInputs[index].InputData, byte_size,
                    model_input, byte_size, ml_model.input->params.scale,
                    ml_model.input->params.zero_point)) {
                inference.UserInputs[index].PredictedDigit = UNKNOWN_PREDICTION;
                record_result(inference.UserInputs[index].ExpectedDigit - '0', -1);
                continue;
            }

            absolute_time_t inference_start = get_absolute_time();
            int result = ml_model.predict();
            int64_t inference_time_us = absolute_time_diff_us(inference_start, get_absolute_time());
            total_inference_us += static_cast<uint64_t>(inference_time_us);
            ++inference_count;
            int expected = inference.UserInputs[index].ExpectedDigit - '0';

            if (result < 0 || result >= kCategoryCount) {
                printf("Inference failed for sample %d.\n", index + 1);
                inference.UserInputs[index].PredictedDigit = UNKNOWN_PREDICTION;
            } else {
                inference.UserInputs[index].PredictedDigit = result;
                printf("Expected: %d, predicted: %d, latency: %lld us\n",
                       expected, result, static_cast<long long>(inference_time_us));
            }
            record_result(expected, result);
            sleep_ms(200);
        }

        inference.state = DEFAULT;
        TP_DrawPredictedResult();
        print_statistics();
        Digit_UnlockDisplay();
    }
    return 0;
}
