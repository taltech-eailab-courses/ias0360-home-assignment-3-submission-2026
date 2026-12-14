#pragma once
#include <cmath>
#include <cstdio>
extern "C" {
#include "DEV_Config.h"
}
#include "LCD_digit.h"
#include "model.h"
#ifdef ENABLE_APP_SWITCH
#include "context.h"
#endif

inline int run_digit_application() {
#ifdef ENABLE_APP_SWITCH
    const int boot_result = dispatch_boot_image();
#endif
    System_Init();
    static DigitInference_t inference;
    static Model model;
    sleep_ms(2000);
    Digit_Init(SCAN_DIR_DFT, &inference);
#ifdef ENABLE_APP_SWITCH
    GUI_DisString_EN(14, 75, boot_result < 0 ? "Letter app missing in flash" :
                     "Letter app found in flash", &Font16, WHITE, BLACK);
#endif
    if (!model.setup()) {
        printf("Model initialization failed\n");
        return 1;
    }
    printf("attempt_slot,predicted,inference_us\n");
    for (;;) {
        TP_DrawDigitBoard();
        if (inference.state != PROCESSING) continue;
        bool matched = true;
        for (int slot = 0; slot < DIGIT_INPUT_COUNT; ++slot) {
            auto& digit = inference.UserInputs[slot];
            bool has_ink = false;
            const auto scale = model.input->params.scale;
            const auto zero = model.input->params.zero_point;
            for (int i = 0; i < model.byte_size(); ++i) {
                const auto pixel = digit.InputData[i];
                has_ink |= pixel != 0;
                int value = std::lround(pixel / (255.0f * scale)) + zero;
                model.input_data()[i] = value < 0 ? 0 : value > 255 ? 255 : value;
            }
            auto start = time_us_64();
            int predicted = has_ink ? model.predict() : -1;
            auto elapsed = time_us_64() - start;
            digit.PredictedDigit = predicted >= 0 ? predicted : UNKNOWN_PREDICTION;
            matched &= predicted == digit.ExpectedDigit - '0';
            if (has_ink) printf("%d,%d,%llu\n", slot + 1, predicted, (unsigned long long)elapsed);
        }
        inference.state = DEFAULT;
        TP_DrawPredictedResult();
#ifdef ENABLE_APP_SWITCH
        if (matched && boot_result >= 0) {
            inference.state = SUCCESS;
            TP_DrawSuccess();
            sleep_ms(3000);
            reboot_into_image(OCR_APP_OFFSET);
        }
#endif
    }
}
