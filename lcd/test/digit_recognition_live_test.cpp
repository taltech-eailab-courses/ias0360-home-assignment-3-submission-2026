#include <cstdio>

#include "pico/stdio_usb.h"
#include "pico/stdlib.h"
#include "pico/multicore.h"

extern "C" {
#include "DEV_Config.h"
#include "LCD_Driver.h"
#include "LCD_GUI.h"
#include "LCD_Touch.h"
}

#include "model.h"
#include "model_settings.h"

namespace {

constexpr int kRequiredSamples = 50;
constexpr int kBatchSize = DIGIT_INPUT_COUNT;

INFERENCE inference{};
uint32_t inference_count = 0;
uint32_t total_correct = 0;
uint32_t class_attempts[kCategoryCount]{};
uint32_t class_correct[kCategoryCount]{};
uint64_t total_inference_us = 0;

void draw_test_hint()
{
    GUI_DisString_EN(42, 78,
                     "Draw four digits; enter their labels in the terminal",
                     &Font12, WHITE, BLACK);
}

void core1_entry()
{
    uint32_t last_hint_ms = to_ms_since_boot(get_absolute_time());
    while (true) {
        LCD_SetBackLight(1000);
        TP_DrawBoard();

        const uint32_t now_ms = to_ms_since_boot(get_absolute_time());
        if (now_ms - last_hint_ms >= 1000) {
            draw_test_hint();
            last_hint_ms = now_ms;
        }
        tight_loop_contents();
    }
}

void read_actual_digits(int actual_digits[kBatchSize])
{
    char line[64];
    static bool skip_next_lf = false;
    while (true) {
        printf("Enter actual digits for boxes 1-4 (e.g. 0 1 2 3), then press Enter: ");
        fflush(stdout);

        size_t length = 0;
        bool overflow = false;
        while (true) {
            const int character = getchar();
            if (character == PICO_ERROR_TIMEOUT) {
                continue;
            }

            if (skip_next_lf) {
                skip_next_lf = false;
                if (character == '\n') {
                    continue;
                }
            }

            if (character == '\r' || character == '\n') {
                skip_next_lf = character == '\r';
                line[length] = '\0';
                printf("\r\n");
                break;
            }
            if (character == '\b' || character == 127) {
                if (length > 0) {
                    --length;
                    printf("\b \b");
                    fflush(stdout);
                }
                continue;
            }
            if (length < sizeof(line) - 1) {
                line[length++] = static_cast<char>(character);
                putchar(character);
                fflush(stdout);
            } else {
                overflow = true;
            }
        }

        char extra;
        const int parsed = std::sscanf(
            line, " %d %d %d %d %c",
            &actual_digits[0], &actual_digits[1],
            &actual_digits[2], &actual_digits[3], &extra);
        bool valid = !overflow && parsed == kBatchSize;
        for (int i = 0; valid && i < kBatchSize; ++i) {
            valid = actual_digits[i] >= 0 &&
                    actual_digits[i] < kCategoryCount;
        }
        if (valid) {
            return;
        }

        printf("Invalid input. Enter exactly four digits from 0 to 9.\n");
    }
}

void print_summary()
{
    printf("\nCLASS,correct,total,accuracy_percent\n");
    int worst_digit = -1;
    float worst_accuracy = 101.0f;
    for (int digit = 0; digit < kCategoryCount; ++digit) {
        const float accuracy = class_attempts[digit] == 0
            ? 0.0f
            : 100.0f * class_correct[digit] / class_attempts[digit];
        printf("%d,%lu,%lu,%.1f\n", digit,
               static_cast<unsigned long>(class_correct[digit]),
               static_cast<unsigned long>(class_attempts[digit]),
               accuracy);
        if (class_attempts[digit] > 0 && accuracy < worst_accuracy) {
            worst_digit = digit;
            worst_accuracy = accuracy;
        }
    }

    printf("TOTAL,%lu,%lu,%.1f\n",
           static_cast<unsigned long>(total_correct),
           static_cast<unsigned long>(inference_count),
           100.0f * total_correct / inference_count);
    if (worst_digit >= 0) {
        printf("WORST_CLASS,%d,%lu,%lu,%.1f\n", worst_digit,
               static_cast<unsigned long>(class_correct[worst_digit]),
               static_cast<unsigned long>(class_attempts[worst_digit]),
               worst_accuracy);
    }
    printf("AVERAGE_INFERENCE_US,%llu\n",
           static_cast<unsigned long long>(
               total_inference_us / inference_count));
}

void print_image_record(uint32_t sample_index, int box, int actual,
                        int prediction, uint64_t latency_us,
                        const uint8_t* pixels)
{
    printf("IMAGE,%lu,%d,%d,%d,%llu,",
           static_cast<unsigned long>(sample_index), box, actual, prediction,
           static_cast<unsigned long long>(latency_us));
    for (int i = 0; i < kMaxImageSize; ++i) {
        printf("%02x", static_cast<unsigned int>(pixels[i]));
    }
    printf("\n");
    fflush(stdout);
}

} // namespace

int main()
{
    System_Init();
    while (!stdio_usb_connected()) {
        tight_loop_contents();
    }

    printf("Touchscreen digit evaluation: collect at least %d samples.\n",
           kRequiredSamples);
    Model model;
    if (!model.setup()) {
        printf("FAIL: model initialization\n");
        while (true) {
            tight_loop_contents();
        }
    }

    const LCD_SCAN_DIR scan_dir = SCAN_DIR_DFT;
    LCD_Init(scan_dir, 1000);
    TP_Init(scan_dir);
    TP_GetAdFac();
    reset_inference(&inference);
    init_gui();
    draw_test_hint();
    multicore_launch_core1(core1_entry);
    printf("Draw one digit in each of the four boxes and press LOGIN.\n");
    printf("SAMPLE,index,box,actual,predicted,correct,latency_us\n");
    printf("IMAGE_FORMAT,hex,28,28,row-major\n");
    printf("IMAGE_COLUMNS,index,box,actual,predicted,latency_us,pixels_hex\n");

    while (inference_count < kRequiredSamples) {
        const uint32_t signal = multicore_fifo_pop_blocking();
        if (signal != MULTICORE_RUN_INFERENCE_FLAG) {
            continue;
        }

        inference.IsProcessing = true;
        int actual_digits[kBatchSize];
        read_actual_digits(actual_digits);

        for (int box = 0; box < kBatchSize; ++box) {
            const uint8_t* pixels = inference.UserInputs[box].InputData;
            const bool input_ready = model.set_input_image(pixels);
            if (!input_ready) {
                printf("Input preparation failed for box %d\n", box + 1);
            }
            const uint64_t started_us = time_us_64();
            const int prediction = input_ready ? model.predict() : -1;
            if (prediction < 0) {
                printf("Inference failed for box %d\n", box + 1);
            }
            const uint64_t latency_us = time_us_64() - started_us;
            const bool correct = prediction == actual_digits[box];

            inference.UserInputs[box].PredictedDigit =
                prediction < 0 ? UNKNOWN_PREDICTION : prediction;
            ++inference_count;
            ++class_attempts[actual_digits[box]];
            class_correct[actual_digits[box]] += correct ? 1 : 0;
            total_correct += correct ? 1 : 0;
            total_inference_us += latency_us;

            printf("SAMPLE,%lu,%d,%d,%d,%d,%llu\n",
                   static_cast<unsigned long>(inference_count),
                   box + 1, actual_digits[box], prediction, correct ? 1 : 0,
                   static_cast<unsigned long long>(latency_us));
            print_image_record(inference_count, box + 1,
                               actual_digits[box], prediction, latency_us,
                               pixels);
        }

        inference.IsProcessing = false;
        printf("Progress: %lu/%d touchscreen samples\n",
               static_cast<unsigned long>(inference_count),
               kRequiredSamples);
    }

    print_summary();
    printf("Evaluation complete. Device remains available on USB serial.\n");
    fflush(stdout);
    while (true) {
        tight_loop_contents();
    }
}
