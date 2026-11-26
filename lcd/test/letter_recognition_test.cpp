#include <cstdio>
#include <cstdlib>

#include "pico/cyw43_arch.h"
#include "pico/multicore.h"
#include "pico/stdlib.h"
#include "hardware/timer.h"

extern "C" {
#include "DEV_Config.h"
}

#include "LCD_letter.h"
#include "ocr_pipeline.hpp"
#include "request.hpp"

static OCR_Inference inference = {};

static void debug_unpause_timer()
{
    timer_hw->dbgpause = 0;
}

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
        if (result != 0) printf("Wi-Fi attempt %d failed (%d).\n", attempt, result);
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

int main()
{
    System_Init();
    debug_unpause_timer();
    for (int i = 0; i < 300 && !stdio_usb_connected(); ++i) sleep_ms(100);
    sleep_ms(500);
    const bool wifi_ready = connect_to_wifi();
    SD_CardWrapper sd_card;
    printf("SD card: %s\n", sd_card.isMounted() ? "mounted OK" : "NOT mounted");
    HttpRequest request(URL_REQUEST);

    printf("OCR test: each drawing is sent with chunk sizes 256/512/1024/2048 "
           "and delays 0/100/250 ms.\n");
    Letter_Init(SCAN_DIR_DFT, &inference);
    multicore_launch_core1(lcd_core);

    while (true) {
        const uint32_t message = multicore_fifo_pop_blocking();
        if (message == CORE1_EXIT_FLAG) {
            printf("Logout received. Test application is stopping.\n");
            multicore_reset_core1();
            while (true) tight_loop_contents();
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
        for (int y = 0; y < RESULT_H; y += 2) {
            for (int x = 0; x < RESULT_W; x += 2) {
                putchar(inference.data[y * RESULT_W + x] ? '#' : '.');
            }
            putchar('\n');
        }
        if (!wifi_ready) {
            printf("Drawing saved to SD; OCR upload skipped because Wi-Fi is unavailable.\n");
            inference.state = DEFAULT;
            continue;
        }

        // The same drawing is sent with every chunk size / delay combination.
        static const size_t chunk_sizes[] = {256, 512, 1024, 2048};
        static const uint32_t delays_ms[] = {0, 100, 250};
        char *last_response = nullptr;
        for (const size_t chunk_size : chunk_sizes) {
            for (const uint32_t delay_ms : delays_ms) {
                OcrUploadSummary summary{};
                const bool uploaded = upload_letter_from_sd(
                    sd_card, request, OCR_DATA_FILENAME, sizeof(inference.data),
                    chunk_size, delay_ms, OCR_STUDENT_ID, &summary);
                const uint64_t average_us = summary.request_count == 0
                    ? 0
                    : summary.request_time_us / summary.request_count;
                printf("RESULT chunk=%u delay=%u requests=%u failures=%u "
                       "avg_request_us=%llu transfer_us=%llu ok=%d\n",
                       static_cast<unsigned>(chunk_size),
                       static_cast<unsigned>(delay_ms),
                       static_cast<unsigned>(summary.request_count),
                       static_cast<unsigned>(summary.failed_requests),
                       static_cast<unsigned long long>(average_us),
                       static_cast<unsigned long long>(summary.transfer_time_us),
                       uploaded ? 1 : 0);
                if (uploaded) {
                    free(last_response);
                    last_response = summary.response;
                    summary.response = nullptr;
                }
                free(summary.response);
            }
        }
        if (last_response != nullptr) {
            inference.response = last_response;
            inference.state = SUCCESS;
        } else {
            printf("OCR upload failed. The drawing remains saved on the SD card.\n");
            inference.state = DEFAULT;
        }
    }
}
