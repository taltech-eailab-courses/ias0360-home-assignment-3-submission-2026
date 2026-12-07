#include <cstdio>
#include <cstdint>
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

// Cumulative successful model invocations since app 1 started.
// Core 0 writes and core 1 reads under the existing mutex.
static uint32_t measured_count = 0;
static uint64_t total_inference_us = 0;
static uint64_t min_inference_us = 0;
static uint64_t max_inference_us = 0;
static unsigned long arena_used_bytes = 0;

extern "C" { extern LCD_DIS sLCD_DIS; }

static void record_inference(uint64_t us) {
    if (measured_count == 0 || us < min_inference_us) min_inference_us = us;
    if (measured_count == 0 || us > max_inference_us) max_inference_us = us;
    total_inference_us += us;
    ++measured_count;
}

// Called only by the LCD core with the shared mutex held.
// Existing buttons end at y=274 on the 480x320 authentication screen.
static void draw_measurements() {
    const int y = BOX_START_Y + BOX_SIZE + 76;
    if (sLCD_DIS.LCD_Dis_Page < y + 32 || sLCD_DIS.LCD_Dis_Column < 320) return;
    LCD_SetArealColor(0, y, sLCD_DIS.LCD_Dis_Column,
                     sLCD_DIS.LCD_Dis_Page, WHITE);
    char line[80];
    snprintf(line, sizeof(line), "N: %lu  Arena: %lu B",
             (unsigned long)measured_count, arena_used_bytes);
    GUI_DisString_EN(6, y + 1, line, &Font12, WHITE, BLACK);
    if (measured_count == 0) {
        GUI_DisString_EN(6, y + 17, "Avg / Min / Max: waiting", &Font12, WHITE, BLACK);
        return;
    }
    uint64_t avg = total_inference_us / measured_count;
    snprintf(line, sizeof(line),
             "Avg %lu.%03lu  Min %lu.%03lu  Max %lu.%03lu ms",
             (unsigned long)(avg / 1000), (unsigned long)(avg % 1000),
             (unsigned long)(min_inference_us / 1000), (unsigned long)(min_inference_us % 1000),
             (unsigned long)(max_inference_us / 1000), (unsigned long)(max_inference_us % 1000));
    GUI_DisString_EN(6, y + 17, line, &Font12, WHITE, BLACK);
}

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
    uint32_t last_count = UINT32_MAX;
    int last_status = -127;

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

        // Redraw once after a new inference batch (or after CLEAR).
        if (last_count != measured_count || last_status != inference.AuthStatus) {
            draw_measurements();
            last_count = measured_count;
            last_status = inference.AuthStatus;
        }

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

    arena_used_bytes = (unsigned long)ml_model.interpreter->arena_used_bytes();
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
            if (result >= 0 && result <= 9 && inference_us >= 0) {
                record_inference((uint64_t)inference_us);
            }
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
