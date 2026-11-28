// IAS0360 Home Assignment 3 - Application 1 (digit_recognition.cpp)
// Student: Joosep Parts (UNI-ID: jopart, 256780IAXD)
//
// Runs local handwritten digit inference on RP2040 using the optimized HA2 MobileNetV2-Micro
// int8 model (14,106 params, 30.9 KB model, 42.9 KB tensor arena).
// Supports:
//   - Interactive 4-digit touchscreen PIN ("2567") -> bare-metal jump to App 2 (0x10080000)
//   - Visual E2E auto-play proof on cold boot (4 s touch-cancellable window), via touchscreen
//     [DEMO] button, or via USB serial `DEMO_E2E`
//   - USB serial `INFO`, `EVAL,<784 uint8s>`, `JUMP`, `DEMO_E2E`

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "pico/stdlib.h"
#include "pico/multicore.h"
#include "pico/sync.h"
#include "hardware/watchdog.h"
#include "hardware/structs/watchdog.h"
#include "hardware/sync.h"
#include "hardware/structs/scb.h"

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
#include "demo_pin_digits.h"

#define HALT_FOREVER() while (1) { tight_loop_contents(); }
#define SERIAL_LINE_MAX 4096

DigitInference_t inference;
Model ml_model;
mutex_t mutex;

static char s_serial_buf[SERIAL_LINE_MAX];
static int s_serial_len = 0;
static volatile bool g_stop_core1 = false;
static volatile bool g_core1_parked = false;
static volatile bool g_serial_activity = false;
static volatile bool g_trigger_demo_e2e = false;

void core1_entry()
{
    while (!g_stop_core1) {
        LCD_SetBackLight(1000);
        TP_DrawDigitBoard();
        sleep_ms(2);
    }
    g_core1_parked = true;
    while (true) {
        __wfi();
    }
}

static int parse_pixel_csv(const char* line, uint8_t* out_values, int max_count)
{
    int count = 0;
    const char* p = line;
    while (*p != '\0' && count < max_count) {
        while (*p == ',' || *p == ' ' || *p == '\t') p++;
        if (*p == '\0') break;
        char* end = nullptr;
        long v = strtol(p, &end, 10);
        if (end == p) break;
        if (v < 0) v = 0;
        if (v > 255) v = 255;
        out_values[count++] = static_cast<uint8_t>(v);
        p = end;
    }
    return count;
}

static void perform_context_switch_to_app2(bool is_e2e_demo)
{
    inference.state = SUCCESS;
    g_stop_core1 = true;
    absolute_time_t park_deadline = make_timeout_time_ms(200);
    while (!g_core1_parked && absolute_time_diff_us(get_absolute_time(), park_deadline) > 0) {
        tight_loop_contents();
    }

    absolute_time_t sw_start = get_absolute_time();
    multicore_reset_core1();
    int64_t core1_reset_us = absolute_time_diff_us(sw_start, get_absolute_time());

    watchdog_hw->scratch[0] = is_e2e_demo ? E2E_AUTOPLAY_MAGIC : 0u;

    TP_DrawSuccess();
    sleep_ms(800);

    printf("CTX_SWITCH_TO_APP2,core1_reset_us=%lld,target_addr=0x%08X,demo=%d\n",
           (long long)core1_reset_us, (unsigned)(XIP_BASE + OCR_APP_OFFSET), is_e2e_demo ? 1 : 0);
    stdio_flush();

    jump_to_image(OCR_APP_OFFSET);
}

static bool run_four_box_inference(void)
{
    bool all_matched = true;
    for (int index = 0; index < DIGIT_INPUT_COUNT; index++) {
        int expected = inference.UserInputs[index].ExpectedDigit - '0';
        if (inference.UserInputs[index].PredictedDigit == UNKNOWN_PREDICTION) {
            printf("Box %d is empty (expected %d)\n", index, expected);
            all_matched = false;
            continue;
        }

        ml_model.set_input_image(inference.UserInputs[index].InputData);

        absolute_time_t inference_start = get_absolute_time();
        int result = ml_model.predict();
        int64_t inference_time_us = absolute_time_diff_us(inference_start, get_absolute_time());
        float inference_time_ms = inference_time_us / 1000.0f;

        float scores[kCategoryCount] = {};
        ml_model.get_output_scores(scores, kCategoryCount);

        if (result < 0) {
            printf("Box %d: inference failed\n", index);
            inference.UserInputs[index].PredictedDigit = UNKNOWN_PREDICTION;
            all_matched = false;
        } else {
            inference.UserInputs[index].PredictedDigit = static_cast<int8_t>(result);
            bool match = (result == expected);
            if (!match) {
                all_matched = false;
            }
            printf("Box %d: expected=%d predicted=%d conf=%.1f%% time=%.2f ms (%s)\n",
                   index, expected, result, scores[result] * 100.0f, inference_time_ms,
                   match ? "MATCH" : "MISMATCH");
        }
    }
    TP_DrawPredictedResult();
    return all_matched;
}

static void execute_visual_demo_e2e(void)
{
    mutex_enter_blocking(&mutex);
    inference.state = PROCESSING;
    sleep_ms(30); // Ensure Core 1 is idle on SPI1
    printf("DEMO_E2E_START,pin=%s\n", FIRST_FOUR_DIGIT_STUDENT_CODE);
    TP_PopulateDemoDigits(DEMO_PIN_2567);
    bool ok = run_four_box_inference();
    sleep_ms(900);
    if (ok) {
        printf("PIN %s verified! Switching context to Application 2...\n",
               FIRST_FOUR_DIGIT_STUDENT_CODE);
        perform_context_switch_to_app2(true);
    } else {
        inference.state = DEFAULT;
    }
    mutex_exit(&mutex);
}

static void handle_serial_command(const char* cmd)
{
    g_serial_activity = true;
    if (strcmp(cmd, "INFO") == 0) {
        printf("APP1_READY,arena_used=%zu,vtor=0x%08X,pin=%s,ocr_addr=0x%08X,demo_e2e=1\n",
               ml_model.interpreter->arena_used_bytes(),
               (unsigned)scb_hw->vtor,
               FIRST_FOUR_DIGIT_STUDENT_CODE,
               (unsigned)(XIP_BASE + OCR_APP_OFFSET));
        return;
    }

    if (strcmp(cmd, "DEMO_E2E") == 0) {
        g_trigger_demo_e2e = true;
        return;
    }

    if (strcmp(cmd, "JUMP") == 0) {
        mutex_enter_blocking(&mutex);
        perform_context_switch_to_app2(false);
        mutex_exit(&mutex);
        return;
    }

    if (strncmp(cmd, "EVAL,", 5) == 0) {
        static uint8_t pixels[kMaxImageSize];
        int n = parse_pixel_csv(cmd + 5, pixels, kMaxImageSize);
        if (n != kMaxImageSize) {
            printf("ERROR,expected_%d_got_%d\n", kMaxImageSize, n);
            return;
        }
        if (!ml_model.set_input_image(pixels)) {
            printf("ERROR,set_input_failed\n");
            return;
        }
        absolute_time_t t0 = get_absolute_time();
        int pred = ml_model.predict();
        int64_t infer_us = absolute_time_diff_us(t0, get_absolute_time());
        if (pred < 0) {
            printf("ERROR,invoke_failed\n");
            return;
        }
        float scores[kCategoryCount];
        ml_model.get_output_scores(scores, kCategoryCount);
        printf("OK,%d,%lld", pred, (long long)infer_us);
        for (int i = 0; i < kCategoryCount; i++) {
            printf(",%.4f", scores[i]);
        }
        printf("\n");
        return;
    }
}

static void poll_serial_nonblocking(void)
{
    int c = getchar_timeout_us(0);
    while (c != PICO_ERROR_TIMEOUT) {
        if (c == '\n' || c == '\r') {
            if (s_serial_len > 0) {
                s_serial_buf[s_serial_len] = '\0';
                handle_serial_command(s_serial_buf);
                s_serial_len = 0;
            }
            c = getchar_timeout_us(0);
        } else {
            if (s_serial_len < SERIAL_LINE_MAX - 1) {
                s_serial_buf[s_serial_len++] = static_cast<char>(c);
            }
            c = getchar_timeout_us(25000);
        }
    }
}

int main(void)
{
    System_Init();
    mutex_init(&mutex);

    sleep_ms(1200);

    bool returned_from_logout = (watchdog_hw->scratch[1] == E2E_DONE_MAGIC);
    watchdog_hw->scratch[1] = 0u;

    LCD_SCAN_DIR lcd_scan_dir = U2D_R2L;
    Digit_Init(lcd_scan_dir, &inference);

    if (!ml_model.setup()) {
        printf("Failed to initialize ML model!\n");
        HALT_FOREVER();
    }

    printf("APP1_BOOT,model=MobileNetV2-Micro-int8,arena_used=%zu,vtor=0x%08X,ocr_addr=0x%08X,returned=%d\n",
           ml_model.interpreter->arena_used_bytes(),
           (unsigned)scb_hw->vtor,
           (unsigned)(XIP_BASE + OCR_APP_OFFSET),
           returned_from_logout ? 1 : 0);

    multicore_launch_core1(core1_entry);

    // Cold-restart Auto-Play E2E window (4.0 s): if the Pico was just powered on or reset
    // (not returning from App 2 LOGOUT) and neither touchscreen nor serial host interrupts it,
    // automatically play the full visual E2E proof across App 1 -> App 2 -> LOGOUT!
    bool autoplay_armed = !returned_from_logout;
    uint32_t boot_ms = to_ms_since_boot(get_absolute_time());

    while (true) {
        poll_serial_nonblocking();

        if (g_trigger_demo_e2e) {
            g_trigger_demo_e2e = false;
            autoplay_armed = false;
            execute_visual_demo_e2e();
            continue;
        }

        if (autoplay_armed) {
            if (TP_HasUserTouchedSinceBoot() || g_serial_activity) {
                autoplay_armed = false;
            } else if (to_ms_since_boot(get_absolute_time()) - boot_ms >= 4000) {
                autoplay_armed = false;
                execute_visual_demo_e2e();
                continue;
            }
        }

        uint32_t g = 0;
        if (!multicore_fifo_pop_timeout_us(1000, &g)) {
            continue;
        }

        if (g == MULTICORE_RUN_DEMO_FLAG) {
            autoplay_armed = false;
            execute_visual_demo_e2e();
            continue;
        }

        if (g != MULTICORE_RUN_INFERENCE_FLAG) {
            continue;
        }

        autoplay_armed = false;
        mutex_enter_blocking(&mutex);
        inference.state = PROCESSING;

        bool all_matched = run_four_box_inference();

        if (all_matched) {
            printf("PIN %s verified! Switching context to Application 2...\n",
                   FIRST_FOUR_DIGIT_STUDENT_CODE);
            perform_context_switch_to_app2(false);
        } else {
            printf("PIN mismatch. Press CLEAR and redraw digits (%s).\n",
                   FIRST_FOUR_DIGIT_STUDENT_CODE);
            inference.state = DEFAULT;
        }

        mutex_exit(&mutex);
    }

    return 0;
}
