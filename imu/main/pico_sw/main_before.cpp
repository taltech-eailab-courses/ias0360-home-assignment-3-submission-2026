#include <cstdio>
#include "pico/stdlib.h"
#include "pico/multicore.h"
#include "pico/sync.h"
#include "LCD_Driver.h"
#include "LCD_Touch.h"
#include "LCD_GUI.h"
#include "DEV_Config.h"
#include "model.h"
#include "model_settings.h"
#include "mnist_model_data.h"
#include "context.h"

INFERENCE inference;
Model ml_model;
mutex_t mutex;

bool switch_requested = false;

#define CORE1_READY_TO_SWITCH 0xDEADBEEFu

const int password[3] = {2, 5, 8};
static_assert(DIGIT_INPUT_COUNT == 3, "Authentication requires three boxes");

bool check_authentication() {
    for (int i = 0; i < DIGIT_INPUT_COUNT; i++) {
        if (inference.UserInputs[i].PredictedDigit != password[i]) {
            return false;
        }
    }
    return true;
}

// Core 1 owns the LCD and touch interface.
void core1_entry() {

    LCD_SetBackLight(1000);

    while (true) {

        mutex_enter_blocking(&mutex);

        if (switch_requested) {

            mutex_exit(&mutex);

            LCD_Clear(WHITE);

            GUI_DisString_EN(
                30, 80,
                "ACCESS GRANTED",
                &Font24, WHITE, GREEN
            );

            GUI_DisString_EN(
                30, 120,
                "Starting Application 2...",
                &Font16, WHITE, BLACK
            );

            sleep_ms(1000);

            // Notify Core 0 that Core 1 is ready
            multicore_fifo_push_blocking(
                CORE1_READY_TO_SWITCH
            );

            // Wait until Core 0 resets Core 1
            while (true) {
                tight_loop_contents();
            }
        }

        TP_DrawBoard();

        mutex_exit(&mutex);

        sleep_ms(1);
    }
}

int main(void) {
    System_Init();
    mutex_init(&mutex);
    sleep_ms(5000);

    LCD_SCAN_DIR lcd_scan_dir = SCAN_DIR_DFT;
    LCD_Init(lcd_scan_dir, 1000);
    TP_Init(lcd_scan_dir);
    TP_GetAdFac();
    reset_inference(&inference);
    init_gui();

    if (!ml_model.setup()) {
        GUI_DisString_EN(30, 80, "MODEL INIT FAILED", &Font16, WHITE, RED);
        while (true) { tight_loop_contents(); }
    }

    multicore_launch_core1(core1_entry);

    while (true) {
        uint32_t flag = multicore_fifo_pop_blocking();
        if (flag != MULTICORE_RUN_INFERENCE_FLAG) continue;
        mutex_enter_blocking(&mutex);
        inference.IsProcessing = true;

        for (int index = 0; index < DIGIT_INPUT_COUNT; index++) {
            const uint8_t* drawn_digit = inference.UserInputs[index].InputData;
            // Do not classify an empty drawing box as a digit.
            bool has_ink = false;
            for (int i = 0; i < INPUT_IMAGE_SIZE * INPUT_IMAGE_SIZE; i++) {
                if (drawn_digit[i] != 0) { has_ink = true; break; }
            }
            if (!has_ink || !ml_model.set_input_image(drawn_digit)) {
                inference.UserInputs[index].PredictedDigit = UNKNOWN_PREDICTION;
                continue;
            }

            absolute_time_t start = get_absolute_time();
            int result = ml_model.predict();
            int64_t inference_us = absolute_time_diff_us(start, get_absolute_time());
            inference.UserInputs[index].PredictedDigit =
                (result >= 0 && result <= 9) ? result : UNKNOWN_PREDICTION;
            printf("Predicted: %d | Inference: %.3f ms\n", result, inference_us / 1000.0);
        }

        // Core 1 displays this status after the mutex is released.
        bool authenticated = check_authentication();

        inference.AuthStatus = authenticated ? 1 : -1;
        inference.IsProcessing = false;

        // Request application switching
        switch_requested = authenticated;

        mutex_exit(&mutex);

        if (authenticated) {

            // Wait for Core 1 to finish
            while (multicore_fifo_pop_blocking()
                != CORE1_READY_TO_SWITCH) {
            }

            LCD_Clear(WHITE);

            GUI_DisString_EN(
                30, 80, "CORE 1 READY",
                &Font24, WHITE, GREEN
            );

            sleep_ms(1500);

            multicore_reset_core1();

            GUI_DisString_EN(
                30, 120, "CORE 1 STOPPED",
                &Font24, WHITE, GREEN
            );

            sleep_ms(1500);

            GUI_DisString_EN(
                30, 160, "JUMPING TO APP 2",
                &Font24, WHITE, BLUE
            );

            sleep_ms(1500);

            jump_to_image(APP2_OFFSET);
        }
    }
}
