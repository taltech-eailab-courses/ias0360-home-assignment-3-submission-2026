#include <cstdio>

#include "pico/multicore.h"
#include "pico/stdlib.h"

extern "C" {
#include "DEV_Config.h"
#include "LCD_Driver.h"
#include "LCD_Touch.h"
}

#include "digit_recognition.hpp"
#include "model_settings.h"

namespace {

constexpr int kSignInSequence[] = {1, 2, 3};

void draw_sign_in_hint()
{
    GUI_DisString_EN(42, 78,
                     "Enter 1, 2, 3 in boxes 1-3; box 4 is ignored",
                     &Font12, WHITE, BLACK);
}

int run_inference(Model& model, const uint8_t* input, int index)
{
    if (!model.set_input_image(input)) {
        printf("Failed to prepare digit in box %d\n", index + 1);
        return -1;
    }

    const uint64_t started_us = time_us_64();
    const int prediction = model.predict();
    const uint64_t duration_us = time_us_64() - started_us;
    if (prediction < 0 || prediction >= kCategoryCount) {
        printf("Inference failed for box %d\n", index + 1);
        return -1;
    }

    static uint32_t sample_count = 0;
    ++sample_count;
    printf("LOGIN_SAMPLE,%lu,%d,%llu\n",
           static_cast<unsigned long>(sample_count), prediction,
           static_cast<unsigned long long>(duration_us));
    return prediction;
}

} // namespace

void digit_recognition_init(INFERENCE* inference)
{
    const LCD_SCAN_DIR scan_dir = SCAN_DIR_DFT;
    LCD_Init(scan_dir, 1000);
    TP_Init(scan_dir);
    TP_GetAdFac();
    reset_inference(inference);
    init_gui();
    draw_sign_in_hint();
}

void digit_recognition_core1()
{
    uint32_t last_hint_draw_ms = to_ms_since_boot(get_absolute_time());
    while (true) {
        LCD_SetBackLight(1000);
        TP_DrawBoard();
        const uint32_t now_ms = to_ms_since_boot(get_absolute_time());
        if (now_ms - last_hint_draw_ms >= 1000) {
            draw_sign_in_hint();
            last_hint_draw_ms = now_ms;
        }
        tight_loop_contents();
    }
}

bool digit_recognition_authenticate(Model& model, INFERENCE& inference)
{
    inference.IsProcessing = true;
    bool sequence_matches = true;

    for (int index = 0; index < DIGIT_INPUT_COUNT; ++index) {
        const int prediction = run_inference(
            model, inference.UserInputs[index].InputData, index);
        inference.UserInputs[index].PredictedDigit =
            prediction < 0 ? UNKNOWN_PREDICTION : prediction;

        if (index < 3 && prediction != kSignInSequence[index]) {
            sequence_matches = false;
        }
    }

    inference.IsProcessing = false;
    return sequence_matches;
}
