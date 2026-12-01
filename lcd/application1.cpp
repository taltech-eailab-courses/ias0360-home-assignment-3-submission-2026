#include "pico/stdlib.h"
#include "pico/multicore.h"

#include "context.h"
#include "digit_recognition.hpp"

int main()
{
    System_Init();
    sleep_ms(3000);

    INFERENCE inference{};
    Model model;
    if (!model.setup()) {
        printf("Failed to initialize the MNIST model\n");
        while (true) {
            tight_loop_contents();
        }
    }

    digit_recognition_init(&inference);
    multicore_launch_core1(digit_recognition_core1);

    while (true) {
        const uint32_t signal = multicore_fifo_pop_blocking();
        if (signal != MULTICORE_RUN_INFERENCE_FLAG) {
            continue;
        }

        if (digit_recognition_authenticate(model, inference)) {
            printf("Sign-in sequence recognized; switching to application 2\n");
            multicore_reset_core1();
            sleep_ms(100);
            jump_to_image(APP2_OFFSET);
        }
        printf("Login rejected; draw 1, 2, and 3 in boxes 1-3, then press LOGIN\n");
    }
}
