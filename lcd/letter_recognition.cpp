#include <cstdio>
#include <cstdlib>

#include "hardware/timer.h"
#include "pico/cyw43_arch.h"
#include "pico/multicore.h"
#include "pico/stdlib.h"

extern "C" {
#include "DEV_Config.h"
}

#include "LCD_letter.h"
#include "context.h"
#include "ocr_pipeline.hpp"
#include "request.hpp"

static OCR_Inference inference = {};

static bool connect_to_wifi()
{
    if (cyw43_arch_init() != 0) {
        printf("Wi-Fi initialization failed.\n");
        return false;
    }
    if (HOST[0] == '\0' || WIFI_SSID[0] == '\0') {
        printf("Set OCR_SERVER_HOST and OCR_WIFI_SSID to enable OCR requests.\n");
        return false;
    }

    cyw43_arch_enable_sta_mode();
    int result = -1;
    for (int attempt = 1; attempt <= 4 && result != 0; ++attempt) {
        result = cyw43_arch_wifi_connect_timeout_ms(
            WIFI_SSID, WIFI_PASSWORD, CYW43_AUTH_WPA2_AES_PSK, 20000);
    }
    if (result != 0) {
        printf("Could not connect to the configured Wi-Fi network (%d).\n", result);
        return false;
    }
    printf("Wi-Fi connected.\n");
    return true;
}

static void lcd_core()
{
    while (true) {
        LCD_SetBackLight(1000);
        TP_DrawBoard();
    }
}

static void report_upload(const OcrUploadSummary& summary)
{
    const uint64_t average_us = summary.request_count == 0
        ? 0
        : summary.request_time_us / summary.request_count;
    printf("OCR requests: %u, failures: %u, average request: %llu us, "
           "transfer: %llu us\n",
           static_cast<unsigned>(summary.request_count),
           static_cast<unsigned>(summary.failed_requests),
           static_cast<unsigned long long>(average_us),
           static_cast<unsigned long long>(summary.transfer_time_us));
}

int main()
{
    System_Init();
    timer_hw->dbgpause = 0;
    Letter_Init(SCAN_DIR_DFT, &inference);
    multicore_launch_core1(lcd_core);
    const bool wifi_ready = connect_to_wifi();
    SD_CardWrapper sd_card;
    HttpRequest request(URL_REQUEST);

    printf("OCR chunk size: %d bytes; delay: %d ms.\n",
           OCR_CHUNK_SIZE, OCR_CHUNK_DELAY_MS);

    while (true) {
        const uint32_t message = multicore_fifo_pop_blocking();
        if (message == CORE1_EXIT_FLAG) {
            multicore_reset_core1();
            jump_to_image(MNIST_APP_OFFSET);
        }
        if (message != OCR_MULTICORE_RUN_INFERENCE_FLAG) continue;

        inference.state = PROCESSING;
        const bool preprocessed =
            preprocess_letter(inference.raw_data, inference.data);
        const bool saved = preprocessed &&
            save_letter_to_sd(sd_card, OCR_DATA_FILENAME,
                              inference.data, sizeof(inference.data));
        if (!saved) {
            printf("Could not preprocess or save the drawing to the SD card.\n");
            inference.state = DEFAULT;
            continue;
        }
        if (!wifi_ready) {
            printf("Drawing saved to SD; OCR upload skipped because Wi-Fi is unavailable.\n");
            inference.state = DEFAULT;
            continue;
        }

        OcrUploadSummary summary{};
        const bool uploaded = upload_letter_from_sd(
            sd_card, request, OCR_DATA_FILENAME, sizeof(inference.data),
            OCR_CHUNK_SIZE, OCR_CHUNK_DELAY_MS, OCR_STUDENT_ID, &summary);
        report_upload(summary);
        if (uploaded) {
            inference.response = summary.response;
            summary.response = nullptr;
            inference.state = SUCCESS;
        } else {
            printf("OCR upload failed. The drawing remains saved on the SD card.\n");
            free(summary.response);
            inference.state = DEFAULT;
        }
    }
}
