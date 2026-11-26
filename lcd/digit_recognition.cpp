#include <cstddef>
#include <cstdint>
#include <cstdio>

#include "pico/multicore.h"
#include "pico/stdlib.h"
#include "pico/sync.h"

extern "C" {
#include "DEV_Config.h"
}

#include "LCD_digit.h"
#include "context.h"
#include "mnist_preprocessing.h"
#include "model.h"
#include "model_settings.h"

#define HALT() while (true) { tight_loop_contents(); }

static DigitInference_t inference;
static Model model;

static bool context_sequence_complete(int digit)
{
    static const int sequence[] = {
        FIRST_FOUR_DIGIT_STUDENT_CODE[0] - '0',
        FIRST_FOUR_DIGIT_STUDENT_CODE[1] - '0',
        FIRST_FOUR_DIGIT_STUDENT_CODE[2] - '0'
    };
    static size_t matched = 0;

    if (digit == sequence[matched]) {
        if (++matched == 3) {
            matched = 0;
            return true;
        }
    } else {
        matched = digit == sequence[0] ? 1 : 0;
    }
    return false;
}

static void lcd_core()
{
    while (true) {
        LCD_SetBackLight(1000);
        TP_DrawDigitBoard();
    }
}

int main()
{
    System_Init();
    sleep_ms(3000);

    Digit_Init(SCAN_DIR_DFT, &inference);
    if (!model.setup()) {
        printf("Failed to initialize the MNIST model.\n");
        HALT();
    }
    int8_t* model_input = model.input_data();
    if (model_input == nullptr || model.byte_size() != kMaxImageSize) {
        printf("Unexpected model input tensor.\n");
        HALT();
    }

    multicore_launch_core1(lcd_core);

    while (true) {
        multicore_fifo_pop_blocking();
        Digit_LockDisplay();
        inference.state = PROCESSING;
        bool sequence_recognized = false;
        int correct_digits = 0;

        for (int i = 0; i < DIGIT_INPUT_COUNT; ++i) {
            const UserInput_t& sample = inference.UserInputs[i];
            const int expected = sample.ExpectedDigit - '0';
            if (!quantize_mnist_image(
                    sample.InputData, kMaxImageSize, model_input,
                    model.byte_size(), model.input->params.scale,
                    model.input->params.zero_point)) {
                inference.UserInputs[i].PredictedDigit = UNKNOWN_PREDICTION;
                context_sequence_complete(-1);
                continue;
            }

            const int result = model.predict();
            inference.UserInputs[i].PredictedDigit =
                result >= 0 && result < kCategoryCount ? result : UNKNOWN_PREDICTION;
            if (result < 0 || result >= kCategoryCount) {
                context_sequence_complete(-1);
            } else {
                if (result == expected) ++correct_digits;
                if (context_sequence_complete(result)) sequence_recognized = true;
            }
        }

        const bool authenticated = correct_digits == DIGIT_INPUT_COUNT;
        if (authenticated && sequence_recognized) {
            inference.state = SUCCESS;
            TP_DrawSuccess();
        } else {
            inference.state = DEFAULT;
            TP_DrawPredictedResult();
            printf("Authentication failed: %d/%d digits matched.\n",
                   correct_digits, DIGIT_INPUT_COUNT);
        }
        Digit_UnlockDisplay();

        if (authenticated && sequence_recognized) {
            printf("Authentication succeeded. Opening the letter application.\n");
            multicore_reset_core1();
            sleep_ms(3000);
            jump_to_image(OCR_APP_OFFSET);
        }
    }
}