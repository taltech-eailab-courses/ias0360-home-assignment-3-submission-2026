#include <cmath> 
#include<iostream>
#include <cstdlib> 
#include <iostream>
#include <stdio.h>

#include "pico/cyw43_arch.h"
#include "pico/stdlib.h"
#include "pico/multicore.h"
#include "pico/sync.h"
#include "hardware/watchdog.h"
#include "hardware/sync.h"

extern "C" {
    #include "LCD_Driver.h"
    #include "LCD_Touch.h"
    #include "LCD_GUI.h"
    #include "DEV_Config.h"
}

#include "model.h"
#include "LCD_digit.h"
#include "model_settings.h"
#include "mnist_model_data.h"

using namespace std; 
#define HALT_CORE_1() while (1) { tight_loop_contents(); }

DigitInference_t inference;
Model ml_model;

mutex_t mutex;  // Declare a mutex


int count_digits(int number) {
    if (number == 0) {
        return 1; // Special case for 0, which has 1 digit
    }

    number = abs(number); // Handle negative numbers
    return std::floor(std::log10(number)) + 1;
}


// run core0 loop that displays UI and handle user interaction
void core1_entry() {
    while(true) {
		LCD_SetBackLight(1000);
        TP_DrawDigitBoard();
    }
}

int main(void) 
{
    System_Init();
    mutex_init(&mutex);  // Initialize the mutex

    sleep_ms(3000);

    LCD_SCAN_DIR  lcd_scan_dir = SCAN_DIR_DFT;
    Digit_Init(lcd_scan_dir, &inference);

    // run core1 loop that handles user interface
    multicore_launch_core1(core1_entry);

        // initialize ML model
    if (!ml_model.setup()) {
        printf("Failed to initialize ML model!\n");
        HALT_CORE_1();
    }
    printf("Model initialized\n");
    
    uint8_t* test_image_input = ml_model.input_data();
    if (test_image_input == nullptr) {
        printf("Cannot set input\n");
        HALT_CORE_1();
    }
    
    int byte_size = ml_model.byte_size();
    if (!byte_size) {
        printf("Byte size not found\n");
        HALT_CORE_1();
    }

    while (true) {

        // Block the process until data being filled
        uint32_t g = multicore_fifo_pop_blocking();

        // Acquire the mutex (blocking)
        mutex_enter_blocking(&mutex);  

        inference.state = PROCESSING;

        // Run inference and set predicted result
        for (int index = 0; index < DIGIT_INPUT_COUNT; index++) {
            for (int i = 0; i < INPUT_IMAGE_SIZE; i++) {
                for (int j = 0; j < INPUT_IMAGE_SIZE; j++) {
                    uint8_t num = inference.UserInputs[index].InputData[i * INPUT_IMAGE_SIZE + j];
                    int space = 3 - count_digits(num);
                    printf("%d", num);
                    for (int s = 0; s < space; ++s) {
                        printf(" ");
                    }
                }
                printf("\n");
            }

            if (!ml_model.set_input_image(inference.UserInputs[index].InputData)) {
                printf("Failed to set model input for box %d\n", index);
                inference.UserInputs[index].PredictedDigit = UNKNOWN_PREDICTION;
                continue;
            }

            absolute_time_t inference_start = get_absolute_time();

            float confidence = 0.0f;
            int result = ml_model.predict(&confidence);

            int64_t inference_time_us = absolute_time_diff_us(inference_start, get_absolute_time());
            float inference_time_ms = inference_time_us / 1000.0f;

            if (result == -1) {
                printf("Failed to run inference\n");
                inference.UserInputs[index].PredictedDigit = UNKNOWN_PREDICTION;
            } else {
                printf("Box %d -> Expected: %c, Predicted: %d (conf=%.2f%%, latency=%.2f ms)\n",
                       index, inference.UserInputs[index].ExpectedDigit, result,
                       confidence * 100.0f, inference_time_ms);
                inference.UserInputs[index].PredictedDigit = result;
            }
            sleep_ms(200);
        }

        printf("Login process finished.\n");

        inference.result_ready = true;
        inference.state = DEFAULT;

        //Return the resource
        mutex_exit(&mutex);
    }
    return 0;
}
