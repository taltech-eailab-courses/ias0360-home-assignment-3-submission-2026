#include <stdio.h>
#include <stdint.h>

#include "pico/stdlib.h"
#include "pico/multicore.h"
#include "hardware/pio.h"

#include "model.h"
#include "model_settings.h"
#include "data_preprocessor.hpp"
#include "context.h"

// Included last: this header defines `true`/`false` as macros.
#include "icm20948.h"
#include "ws2812.pio.h"

#define HALT() while (1) { tight_loop_contents(); }

enum Gesture { NEGATIVE, RING, SLOPE, WING };
static const char* const class_labels[CLASS_COUNT] = CLASS_LABELS;

// Gestures that unlock sub-application 2, in this order.
static const int PASSWORD[] = {RING, SLOPE, WING};
static const int PASSWORD_LENGTH = sizeof(PASSWORD) / sizeof(PASSWORD[0]);

const uint WS2812_PIN = 4;
const uint32_t SAMPLE_PERIOD_US = 500;                 // 2 kHz, same as the training data
const uint32_t CAPTURE_TIME_US = 2 * 1000 * 1000;      // 4000 samples
const uint32_t GET_READY_MS = 1500;

// Core 1 -> core 0 messages; a result is the class index itself.
constexpr uint32_t MSG_CORE1_READY = 0xA0000000u;
constexpr uint32_t MSG_CORE1_FAILED = 0xAFFFFFFFu;
constexpr uint32_t MSG_RESULT_ERROR = 0xBFFFFFFFu;

// TFLite Micro needs more stack than the default core 1 stack.
static uint32_t core1_stack[4096] __attribute__((aligned(8)));

// Raw samples interleaved as (ax, ay, az) per time step.
static int16_t raw_samples[MAX_GESTURE_RAW_DATA_LEN * GESTURE_DATA_IMU_AXIS];

Model ml_model;
DataPreprocessor preprocessor;

static void show_color_rgb(uint8_t r, uint8_t g, uint8_t b)
{
    pio_sm_put_blocking(pio0, 0, (((uint32_t)g << 16) | ((uint32_t)r << 8) | (uint32_t)b) << 8u);
}

static void init_pio_for_ws2812()
{
    uint offset = pio_add_program(pio0, &ws2812_program);
    ws2812_program_init(pio0, 0, offset, WS2812_PIN, 800000, true);
}

static void core1_fail(const char* msg)
{
    printf("%s\n", msg);
    multicore_fifo_push_blocking(MSG_CORE1_FAILED);
    HALT();
}

// Core 1: preprocess and classify every gesture recorded by core 0.
static void core1_entry(void)
{
    if (!ml_model.setup()) {
        core1_fail("Failed to initialize ML model!");
    }
    uint8_t* input_tensor = ml_model.input_data();
    const TfLiteTensor* output = ml_model.output_tensor();
    if (input_tensor == nullptr || output == nullptr) {
        core1_fail("Cannot get model tensors");
    }
    if (ml_model.byte_size() != GESTURE_DATA_MAX_LEN * GESTURE_DATA_IMU_AXIS) {
        core1_fail("Input tensor mismatch");
    }
    printf("Model initialized, tensor arena used %u bytes\n",
           (unsigned)ml_model.interpreter->arena_used_bytes());
    multicore_fifo_push_blocking(MSG_CORE1_READY);

    for (;;) {
        uint32_t sample_count = multicore_fifo_pop_blocking();

        if (!preprocessor.preprocess(raw_samples, sample_count, input_tensor,
                                     ml_model.input->params.scale,
                                     ml_model.input->params.zero_point)) {
            multicore_fifo_push_blocking(MSG_RESULT_ERROR);
            continue;
        }

        absolute_time_t start = get_absolute_time();
        int result = ml_model.predict();
        float inference_ms = absolute_time_diff_us(start, get_absolute_time()) / 1000.0f;
        if (result < 0) {
            multicore_fifo_push_blocking(MSG_RESULT_ERROR);
            continue;
        }

        for (int c = 0; c < CLASS_COUNT; c++) {
            float probability = output->params.scale * (output->data.uint8[c] - output->params.zero_point);
            printf("  %-20s %.3f\n", class_labels[c], probability);
        }
        printf("Inference time: %.2f ms\n", inference_ms);
        multicore_fifo_push_blocking((uint32_t)result);
    }
}

// Samples the accelerometer at 2 kHz for CAPTURE_TIME_US.
static uint32_t record_gesture()
{
    IMU_ST_SENSOR_DATA gyro, accel;
    uint32_t count = 0;
    uint64_t next = time_us_64();
    const uint64_t end = next + CAPTURE_TIME_US;

    while (next < end && count < MAX_GESTURE_RAW_DATA_LEN) {
        while (time_us_64() < next) {
            tight_loop_contents();
        }
        next += SAMPLE_PERIOD_US;

        imuDataAccGyrGet(&gyro, &accel);
        raw_samples[count * GESTURE_DATA_IMU_AXIS + 0] = accel.s16X;
        raw_samples[count * GESTURE_DATA_IMU_AXIS + 1] = accel.s16Y;
        raw_samples[count * GESTURE_DATA_IMU_AXIS + 2] = accel.s16Z;
        count++;
    }
    return count;
}

static void switch_to_letter_recognition()
{
    printf("Password accepted, starting letter recognition...\n");
    show_color_rgb(255, 255, 255);
    sleep_ms(1000);

    multicore_reset_core1();
    pio_sm_set_enabled(pio0, 0, false);
    jump_to_image(LETTER_APP_OFFSET);
}

int main(void)
{
    stdio_init_all();
    init_pio_for_ws2812();
    show_color_rgb(255, 0, 0); // red: initializing

    sleep_ms(3000);
    printf("Starting gesture recognition (sub-application 1)...\n");

    IMU_EN_SENSOR_TYPE sensor_type;
    imuInit(&sensor_type);
    if (sensor_type == IMU_EN_SENSOR_TYPE_NULL) {
        printf("IMU not found\n");
        HALT();
    }

    multicore_launch_core1_with_stack(core1_entry, core1_stack, sizeof(core1_stack));
    if (multicore_fifo_pop_blocking() != MSG_CORE1_READY) {
        printf("Core 1 failed to initialize\n");
        HALT();
    }

    printf("Password: %s -> %s -> %s\n", class_labels[PASSWORD[0]], class_labels[PASSWORD[1]],
           class_labels[PASSWORD[2]]);

    int progress = 0;
    for (;;) {
        printf("\nGesture %d/%d: get ready...\n", progress + 1, PASSWORD_LENGTH);
        show_color_rgb(0, 0, 255); // blue: get ready
        sleep_ms(GET_READY_MS);

        printf("Perform the gesture now\n");
        show_color_rgb(0, 255, 0); // green: recording
        uint32_t sample_count = record_gesture();

        show_color_rgb(255, 255, 0); // yellow: classifying
        multicore_fifo_push_blocking(sample_count);
        uint32_t result = multicore_fifo_pop_blocking();
        if (result >= CLASS_COUNT) {
            printf("Gesture recognition failed\n");
            show_color_rgb(255, 0, 0);
            sleep_ms(1000);
            continue;
        }
        printf("Predicted: %s\n", class_labels[result]);

        if ((int)result == PASSWORD[progress]) {
            progress++;
        } else {
            progress = ((int)result == PASSWORD[0]) ? 1 : 0;
        }

        if (progress == PASSWORD_LENGTH) {
            switch_to_letter_recognition();
        }

        if (progress > 0) {
            printf("Correct, %d/%d done\n", progress, PASSWORD_LENGTH);
            show_color_rgb(0, 255, 255); // cyan: step accepted
        } else {
            printf("Wrong gesture, start again\n");
            show_color_rgb(255, 0, 0);   // red: sequence reset
        }
        sleep_ms(1000);
    }
    return 0;
}
