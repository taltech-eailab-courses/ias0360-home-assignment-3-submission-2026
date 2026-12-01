#include <cstdio>

#include "pico/stdio_usb.h"
#include "pico/stdlib.h"

#include "model.h"
#include "model_settings.h"
#include "mnist_image_data.h"

namespace {

const uint8_t* const images[kCategoryCount] = {
    mnist_image_data_0,
    mnist_image_data_1,
    mnist_image_data_2,
    mnist_image_data_3,
    mnist_image_data_4,
    mnist_image_data_5,
    mnist_image_data_6,
    mnist_image_data_7,
    mnist_image_data_8,
    mnist_image_data_9,
};

} // namespace

int main()
{
    stdio_init_all();
    while (!stdio_usb_connected()) {
        tight_loop_contents();
    }

    printf("USB serial connected; starting MNIST smoke test\n");
    Model model;
    if (!model.setup()) {
        printf("FAIL: model initialization\n");
        while (true) {
            tight_loop_contents();
        }
    }

    int correct = 0;
    uint64_t total_inference_us = 0;
    for (int expected = 0; expected < kCategoryCount; ++expected) {
        if (!model.set_input_image(images[expected])) {
            printf("FAIL: could not set input for class %d\n", expected);
            while (true) {
                tight_loop_contents();
            }
        }
        const uint64_t inference_started_us = time_us_64();
        const int prediction = model.predict();
        const uint64_t inference_duration_us =
            time_us_64() - inference_started_us;
        if (prediction < 0) {
            printf("FAIL: inference for class %d\n", expected);
            while (true) {
                tight_loop_contents();
            }
        }
        correct += prediction == expected;
        total_inference_us += inference_duration_us;
        printf("actual=%d predicted=%d inference_us=%llu %s\n",
               expected, prediction,
               static_cast<unsigned long long>(inference_duration_us),
               prediction == expected ? "PASS" : "FAIL");
    }

    printf("MNIST smoke test: %d/%d correct\n", correct, kCategoryCount);
    printf("Average inference: %llu us\n",
           static_cast<unsigned long long>(
               total_inference_us / kCategoryCount));
    printf("Smoke test complete; device will remain available on USB serial\n");
    while (true) {
        tight_loop_contents();
    }
}
