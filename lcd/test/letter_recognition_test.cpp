#include <stdio.h>
#include <stdlib.h>
#include <cstring>
#include <sstream>
#include <string>
#include <vector>

#include "pico/cyw43_arch.h"
#include "pico/stdlib.h"
#include "pico/multicore.h"
#include "pico/sync.h"
#include "hardware/watchdog.h"
#include "hardware/sync.h"
#include "hardware/structs/timer.h"

extern "C" {
    #include "LCD_Driver.h"
    #include "LCD_Touch.h"
    #include "LCD_GUI.h"
    #include "DEV_Config.h"
}

#include "LCD_letter.h"
#include "request.hpp"
#include "sd_card_wrapper.hpp"

#define SD_CARD_FILENAME   "letter_ocr_data.bin"
#define REQUEST_CHUNK_SIZE 1024   // Vary across 256, 512, 1024, 2048 for experiments
#define CHUNK_SLEEP_MS     100    // Vary sleep time between chunked requests for experiments
#define REQUEST_ID_PREFIX  "262762IV"

mutex_t mutex;
OCR_Inference inference;
static uint32_t g_request_seq = 0;

static inline void debug_unpause_timer(void) {
    timer_hw->dbgpause = 0;
}

void core1_entry() {
    while (true) {
        LCD_SetBackLight(1000);
        TP_DrawBoard();
    }
}

int write_data_to_sd_card(SD_CardWrapper &sd_card, uint8_t* data) {
    if (!sd_card.isMounted() || data == nullptr) {
        printf("[SD] Card not mounted or null data pointer\n");
        return -1;
    }

    if (!sd_card.createFile(SD_CARD_FILENAME)) {
        printf("[SD] Failed to create file %s\n", SD_CARD_FILENAME);
        return -1;
    }

    if (!sd_card.clearFile(SD_CARD_FILENAME)) {
        printf("[SD] Failed to clear file %s\n", SD_CARD_FILENAME);
        return -1;
    }

    if (!sd_card.writeFile(SD_CARD_FILENAME, data, DATA_SIZE)) {
        printf("[SD] Failed to write %d bytes to %s\n", DATA_SIZE, SD_CARD_FILENAME);
        return -1;
    }

    size_t written_size = sd_card.getFileSize(SD_CARD_FILENAME);
    printf("[SD] Verified file %s size: %zu / %d bytes\n", SD_CARD_FILENAME, written_size, DATA_SIZE);
    if (written_size != DATA_SIZE) {
        printf("[SD] File size mismatch!\n");
        return -1;
    }

    return 0;
}

int read_data_from_sd_card_and_post_request(SD_CardWrapper &sd_card, HttpRequest *request) {
    if (!sd_card.isMounted() || request == nullptr) {
        printf("[HTTP] SD card not mounted or null request\n");
        return -1;
    }

    size_t file_size = sd_card.getFileSize(SD_CARD_FILENAME);
    if (file_size == 0) {
        printf("[HTTP] Empty or missing SD card file %s\n", SD_CARD_FILENAME);
        return -1;
    }

    g_request_seq++;
    std::string req_id = std::string(REQUEST_ID_PREFIX) + "_" + std::to_string(g_request_seq);

    size_t total_packets = (file_size + REQUEST_CHUNK_SIZE - 1) / REQUEST_CHUNK_SIZE;
    size_t offset = 0;
    int failed_requests = 0;
    std::vector<uint8_t> chunk_buf;

    printf("[OCR] Starting chunked upload: file=%zu B, chunk=%d B, packets=%zu, sleep=%d ms, req_id=%s\n",
           file_size, REQUEST_CHUNK_SIZE, total_packets, CHUNK_SLEEP_MS, req_id.c_str());

    absolute_time_t req_start = get_absolute_time();

    for (size_t packet_index = 0; packet_index < total_packets; packet_index++) {
        size_t remaining = file_size - offset;
        size_t chunk_elems = (remaining > REQUEST_CHUNK_SIZE) ? REQUEST_CHUNK_SIZE : remaining;

        chunk_buf.clear();
        chunk_buf.resize(chunk_elems);
        if (!sd_card.readChunkedFile(SD_CARD_FILENAME, chunk_buf, chunk_elems, offset)) {
            printf("[SD] Failed to read chunk %zu/%zu at offset %zu\n",
                   packet_index + 1, total_packets, offset);
            failed_requests++;
            return -1;
        }

        std::ostringstream chunk_stream;
        for (size_t i = 0; i < chunk_elems; i++) {
            chunk_stream << static_cast<unsigned>(chunk_buf[i]);
            if (offset + i < file_size - 1) {
                chunk_stream << ",";
            }
        }

        std::string json_str;
        json_str.reserve(chunk_elems * 4 + 128);
        json_str.append("{\"x\": \"");
        json_str.append(chunk_stream.str());
        json_str.append("\", \"request_id\": \"");
        json_str.append(req_id);
        json_str.append("\", \"packet_index\": ");
        json_str.append(std::to_string(packet_index));
        json_str.append(", \"total_packets\": ");
        json_str.append(std::to_string(total_packets));
        json_str.append("}");

        request->reinitialize();
        request->set_body_raw(json_str.c_str(), json_str.size());

        ResponseDataStr response = request->post();
        if (!response.status_ok) {
            printf("[HTTP] Packet %zu/%zu failed!\n", packet_index + 1, total_packets);
            failed_requests++;
            if (response.y) {
                free(response.y);
                response.y = NULL;
            }
            offset += chunk_elems;
            if (CHUNK_SLEEP_MS > 0) {
                sleep_ms(CHUNK_SLEEP_MS);
            }
            continue;
        }

        if (packet_index == total_packets - 1) {
            printf("[HTTP] Final packet %zu/%zu -> OCR Response: \"%s\"\n",
                   packet_index + 1, total_packets, response.y ? response.y : "");
            if (inference.response != NULL) {
                free(inference.response);
                inference.response = NULL;
            }
            const char* text = (response.y && response.y[0] != '\0') ? response.y : "(empty)";
            size_t len = strlen(text);
            inference.response = (char*)malloc(len + 1);
            if (inference.response != NULL) {
                memcpy(inference.response, text, len + 1);
            }
        } else {
            printf("[HTTP] Packet %zu/%zu ack: %s\n",
                   packet_index + 1, total_packets, response.y ? response.y : "ok");
        }

        if (response.y) {
            free(response.y);
            response.y = NULL;
        }

        offset += chunk_elems;
        if (CHUNK_SLEEP_MS > 0 && packet_index < total_packets - 1) {
            sleep_ms(CHUNK_SLEEP_MS);
        }
    }

    int64_t elapsed_us = absolute_time_diff_us(req_start, get_absolute_time());
    float elapsed_ms = elapsed_us / 1000.0f;
    printf("[OCR BENCHMARK] chunk_size=%d B, sleep=%d ms, total_packets=%zu, failed=%d, total_time=%.2f ms\n",
           REQUEST_CHUNK_SIZE, CHUNK_SLEEP_MS, total_packets, failed_requests, elapsed_ms);

    return (failed_requests == 0) ? 0 : -1;
}

int main(void)
{
    System_Init();
    debug_unpause_timer();

    mutex_init(&mutex);
    inference.response = NULL;
    inference.state = DEFAULT;

    sleep_ms(3000);

    if (cyw43_arch_init()) {
        printf("Wi-Fi chip init failed\n");
        return -1;
    }
    printf("Wi-Fi chip initialized successfully\n");

    cyw43_arch_enable_sta_mode();

    printf("Connecting to WiFi '%s'...\n", WIFI_SSID);
    while (cyw43_arch_wifi_connect_timeout_ms(WIFI_SSID, WIFI_PASSWORD, CYW43_AUTH_WPA2_AES_PSK, 30000) != 0) {
        printf("Attempting to connect...\n");
    }
    printf("WiFi connected successfully!\n");

    LCD_SCAN_DIR lcd_scan_dir = SCAN_DIR_DFT;
    Letter_Init(lcd_scan_dir, &inference);

    HttpRequest request(URL_REQUEST);
    SD_CardWrapper sd_card;

    multicore_launch_core1(core1_entry);

    while (1) {
        uint32_t g = multicore_fifo_pop_blocking();
        if (g != OCR_MULTICORE_RUN_INFERENCE_FLAG) {
            continue;
        }

        mutex_enter_blocking(&mutex);
        inference.state = PROCESSING;

        printf("Writing data to SD card...\n");
        if (write_data_to_sd_card(sd_card, inference.data) != 0) {
            printf("Failed to write data to SD card.\n");
            inference.state = DEFAULT;
            mutex_exit(&mutex);
            continue;
        }
        printf("Data written to SD card.\n");

        printf("Sending chunked OCR request...\n");
        if (read_data_from_sd_card_and_post_request(sd_card, &request) != 0) {
            printf("POST request with chunked body encountered failures.\n");
        } else {
            printf("POST request with chunked body from SD card sent successfully.\n");
        }

        inference.state = DEFAULT;
        mutex_exit(&mutex);
    }

    return 0;
}
