#include <stdio.h>
#include <stdint.h>
#include <string.h>

#include "pico/stdlib.h"
#include "pico/multicore.h"
#include "pico/util/queue.h"
#include "hardware/pio.h"

#include "model.h"
#include "model_settings.h"
#include "gesture_model_data.h"
#include "data_preprocessor.hpp"
#include "icm20948.h"
#include "ws2812.pio.h"
#include "context.h"

#define HALT() while (1) { tight_loop_contents(); }

static const char* const class_labels[CLASS_COUNT] = CLASS_LABELS;

static_assert(MAX_GESTURE_RAW_DATA_LEN == kInputWindowLength, "Raw gesture length must match preprocessing window");
static_assert(GESTURE_DATA_MAX_LEN == kTargetLength, "Model input length must match preprocessing target");

const uint WS2812_PIN = 4;
const uint32_t MAX_DATA_COLLECTION_TIME_US = 3 * 1000 * 1000; // 3 seconds
const uint32_t GESTURE_TIMEOUT_MS = 20000; // Timeout for entering all 3 gestures

// Context switching target gestures.
// TEMPORARY: only "ring" is active for debugging the switch. Restore the full sequence by uncommenting.
const char* target_gestures[] = {"ring"/*, "triangle", "wing"*/};
#define GESTURE_COUNT (sizeof(target_gestures) / sizeof(target_gestures[0]))
static int gesture_index = 0;
static uint32_t last_gesture_time_ms = 0;

typedef struct __attribute__((packed))
{
    int16_t ax, ay, az;
    uint8_t end_of_gesture;
    uint8_t _pad;
} imu_sample_t;

#define QUEUE_DEPTH (2048)
static queue_t sample_q;

constexpr uint32_t MSG_CORE1_READY = 0xA0000000u;
constexpr uint32_t MSG_CORE1_FAILED = 0xAFFFFFFFu;
constexpr uint32_t MSG_RESULT_BASE = 0xB0000000u;
constexpr uint32_t MSG_RESULT_ERROR = 0xBFFFFFFFu;
constexpr uint32_t MSG_SWITCH_APP = 0xC0000000u;

static volatile uint32_t dropped_samples = 0;
static uint32_t core1_stack[4096] __attribute__((aligned(8)));
static int16_t raw_interleaved[MAX_GESTURE_RAW_DATA_LEN * GESTURE_DATA_IMU_AXIS];

Model ml_model;
DataPreprocessor preprocessor;

static inline void show_color_rgb(uint8_t r, uint8_t g, uint8_t b)
{
    pio_sm_put_blocking(pio0, 0, (((uint32_t)g << 16) | ((uint32_t)r << 8) | (uint32_t)b) << 8u);
}

static void init_pio_for_ws2812()
{
    PIO pio = pio0;
    int sm = 0;
    uint offset = pio_add_program(pio, &ws2812_program);
    ws2812_program_init(pio, sm, offset, WS2812_PIN, 800000, true);
}

static void core1_fail(const char* msg)
{
    printf("%s\n", msg);
    multicore_fifo_push_blocking(MSG_CORE1_FAILED);
    HALT();
}

static void core1_entry(void)
{
    printf("[CORE1] started, setting up model\n");
    if (!ml_model.setup()) {
        core1_fail("Failed to initialize ML model!");
    }
    printf("Model initialized\n");

    uint8_t* input_tensor = ml_model.input_data();
    if (input_tensor == nullptr) {
        core1_fail("Cannot set input");
    }

    int byte_size = ml_model.byte_size();
    if (!byte_size) {
        core1_fail("Byte size not found");
    }

    const TfLiteTensor* output = ml_model.output_tensor();
    if (output == nullptr) {
        core1_fail("Cannot get output");
    }
    const int output_count = output->dims->data[output->dims->size - 1];
    if (output->type != kTfLiteUInt8 || output_count != CLASS_COUNT) {
        printf("Unexpected output tensor: type=%d, classes=%d\n", output->type, output_count);
        core1_fail("Output tensor mismatch");
    }

    constexpr int kInputBytes = GESTURE_DATA_MAX_LEN * GESTURE_DATA_IMU_AXIS;
    if (byte_size != kInputBytes) {
        printf("Input size mismatch: model expects %d bytes, gesture has %d\n", byte_size, kInputBytes);
        core1_fail("Input tensor mismatch");
    }

    printf("[CORE1] tensors validated (input %d bytes, %d classes), signalling ready\n", byte_size, output_count);
    multicore_fifo_push_blocking(MSG_CORE1_READY);

    for (;;) {
        printf("[CORE1] waiting for samples\n");
        size_t sample_count = 0;
        size_t received = 0;
        imu_sample_t s;
        do {
            queue_remove_blocking(&sample_q, &s);
            if (s.end_of_gesture) {
                break;
            }
            received++;
            if (sample_count < MAX_GESTURE_RAW_DATA_LEN) {
                raw_interleaved[sample_count * GESTURE_DATA_IMU_AXIS + 0] = s.ax;
                raw_interleaved[sample_count * GESTURE_DATA_IMU_AXIS + 1] = s.ay;
                raw_interleaved[sample_count * GESTURE_DATA_IMU_AXIS + 2] = s.az;
                sample_count++;
            }
        } while (true);

        printf("Received %u samples (%u dropped), using %u\n",
               (unsigned)received, (unsigned)dropped_samples, (unsigned)sample_count);

        if (!preprocessor.preprocess(raw_interleaved, sample_count, input_tensor,
                                     ml_model.input->params.scale,
                                     ml_model.input->params.zero_point)) {
            printf("Preprocessing failed\n");
            multicore_fifo_push_blocking(MSG_RESULT_ERROR);
            continue;
        }

        printf("[CORE1] preprocessing done, running inference\n");
        absolute_time_t inference_start = get_absolute_time();
        int result = ml_model.predict();
        float inference_time_ms = absolute_time_diff_us(inference_start, get_absolute_time()) / 1000.0f;

        if (result < 0 || result >= CLASS_COUNT) {
            printf("Failed to run inference\n");
            multicore_fifo_push_blocking(MSG_RESULT_ERROR);
            continue;
        }

        for (int c = 0; c < CLASS_COUNT; c++) {
            float probability = output->params.scale
                * (static_cast<int32_t>(output->data.uint8[c]) - output->params.zero_point);
            printf("  %-20s raw=%3u prob=%.3f\n", class_labels[c], output->data.uint8[c], probability);
        }
        printf("Predicted: %s (class %d)\n", class_labels[result], result);
        printf("Inference time: %.2f ms\n\n", inference_time_ms);

        multicore_fifo_push_blocking(MSG_RESULT_BASE + (uint32_t)result);
    }
}

int main(void)
{
    stdio_init_all();

    // Give the host time to open the USB serial port so early logs are not lost
    for (int i = 0; i < 100 && !stdio_usb_connected(); i++) {
        sleep_ms(100);
    }
    sleep_ms(500);
    printf("[APP1] stdio initialised (usb connected: %d)\n", (int)stdio_usb_connected());
    printf("[APP1] main() running at %u ms since boot\n", (unsigned)to_ms_since_boot(get_absolute_time()));
    printf("=== Sub-application 1: Gesture Recognition ===\n");
    printf("Target gesture sequence: ring -> triangle -> wing\n");
    printf("After correct sequence, context switch to App2 will occur\n\n");

    printf("[APP1] init ws2812 (disabled)\n");
    init_pio_for_ws2812();
    show_color_rgb(255, 0, 0); // red: initializing

    printf("[APP1] init sample queue (depth %d)\n", QUEUE_DEPTH);
    queue_init(&sample_q, sizeof(imu_sample_t), QUEUE_DEPTH);
    printf("[APP1] launching core1\n");
    multicore_launch_core1_with_stack(core1_entry, core1_stack, sizeof(core1_stack));
    printf("[APP1] core1 launched\n");

    IMU_EN_SENSOR_TYPE enMotionSensorType;
    IMU_ST_SENSOR_DATA stGyroRawData, stAccelRawData;
    printf("[APP1] init IMU\n");
    imuInit(&enMotionSensorType);
    if (enMotionSensorType == IMU_EN_SENSOR_TYPE_NULL) {
        printf("IMU not found\n");
        HALT();
    }
    printf("Device setup complete on core0\n");

    printf("[APP1] waiting for core1 ready message\n");
    if (multicore_fifo_pop_blocking() != MSG_CORE1_READY) {
        printf("Core 1 failed to initialize\n");
        HALT();
    }
    printf("Device setup complete on core1\n");
    printf("Ready to recognize gestures. Waiting for user input...\n\n");

    for (;;) {
        // Display instructions
        uint32_t current_time_ms = to_ms_since_boot(get_absolute_time());
        if (current_time_ms - last_gesture_time_ms > GESTURE_TIMEOUT_MS && gesture_index > 0) {
            printf("Gesture sequence timeout. Resetting...\n");
            gesture_index = 0;
        }

        // Give the user time to get ready
        show_color_rgb(0, 0, 255); // blue
        printf("--- Gesture %d/%d: %s ---\n", gesture_index + 1, (int)GESTURE_COUNT, target_gestures[gesture_index]);
        sleep_ms(2000);

        printf("Perform gesture now (%u ms)...\n", (unsigned)(MAX_DATA_COLLECTION_TIME_US / 1000));
        show_color_rgb(0, 255, 0); // green: recording

        dropped_samples = 0;
        printf("[APP1] recording started\n");
        uint64_t start_time = time_us_64();
        while (time_us_64() < start_time + MAX_DATA_COLLECTION_TIME_US) {
            imuDataAccGyrGet(&stGyroRawData, &stAccelRawData);

            imu_sample_t s = {};
            s.ax = stAccelRawData.s16X;
            s.ay = stAccelRawData.s16Y;
            s.az = stAccelRawData.s16Z;

            if (!queue_try_add(&sample_q, &s)) {
                dropped_samples = dropped_samples + 1;
            }
        }

        printf("[APP1] recording finished, sending end marker\n");
        // Tell core 1 that the gesture is complete
        imu_sample_t end = {};
        end.end_of_gesture = 1;
        queue_add_blocking(&sample_q, &end);

        show_color_rgb(255, 255, 0); // yellow: processing

        printf("[APP1] waiting for classification result\n");
        uint32_t msg = multicore_fifo_pop_blocking();
        printf("[APP1] got result message 0x%08X\n", (unsigned)msg);
        if (msg >= MSG_RESULT_BASE && msg < MSG_RESULT_BASE + CLASS_COUNT) {
            int predicted_class = msg - MSG_RESULT_BASE;
            const char* predicted_gesture = class_labels[predicted_class];
            
            printf("Predicted gesture: %s\n", predicted_gesture);

            // Check if predicted gesture matches the expected target
            if (strcmp(predicted_gesture, target_gestures[gesture_index]) == 0) {
                printf("CORRECT! Gesture %d matched.\n", gesture_index + 1);
                show_color_rgb(0, 255, 0); // green: correct
                gesture_index++;
                last_gesture_time_ms = to_ms_since_boot(get_absolute_time());

                if (gesture_index >= GESTURE_COUNT) {
                    printf("\n=== All %d gestures recognized correctly! ===\n", (int)GESTURE_COUNT);
                    printf("Switching to Sub-application 2 (Air-Writing)...\n");
                    sleep_ms(2000);
                    
                    printf("[APP1] resetting core1\n");
                    multicore_reset_core1();
                    sleep_ms(1000);
                    printf("[APP1] jumping to APP2 at offset 0x%08X\n", (unsigned)APP2_OFFSET);
                    
                    jump_to_image(APP2_OFFSET);
                    return 0; // Should not reach here
                }
            } else {
                printf("INCORRECT! Expected '%s' but got '%s'. Resetting...\n",
                       target_gestures[gesture_index], predicted_gesture);
                show_color_rgb(255, 0, 0); // red: incorrect
                gesture_index = 0; // Reset sequence
            }
        } else {
            printf("Gesture recognition failed\n");
            show_color_rgb(255, 0, 0); // red
            gesture_index = 0;
        }
        sleep_ms(2000);
    }

    return 0;
}
