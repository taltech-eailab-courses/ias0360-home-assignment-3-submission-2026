// IAS0360 Home Assignment 3 - Application 2 (letter_recognition.cpp)
// Student: Joosep Parts (UNI-ID: jopart, 256780IAXD)
//
// Deployed at XIP_BASE + OCR_APP_OFFSET in RP2040 Flash (no boot2 header).
// Features:
//   - Multi-location Wi-Fi manager: loads saved 2.4 GHz profiles from `wifi_list.cfg` on microSD,
//     then compiled `WIFI_SSID`, then open `"TalTech"` campus Wi-Fi (manage via `WIFI_ADD`, `WIFI_LIST`)
//   - SD-buffered chunked HTTP POST client to `/api/v1/ocr_chunked`
//   - Seamless USB-HTTP chunk bridge (`BRIDGE_PKT` / `BRIDGE_RESP`) when run at a 5/6 GHz-only
//     location via `prove_ha3_e2e.py`
//   - Visual E2E auto-play continuation when jumped from App 1 with `E2E_AUTOPLAY_MAGIC`

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "pico/cyw43_arch.h"
#include "pico/stdlib.h"
#include "pico/multicore.h"
#include "pico/sync.h"
#include "hardware/watchdog.h"
#include "hardware/structs/watchdog.h"
#include "hardware/sync.h"
#include "hardware/structs/scb.h"
#include "hardware/structs/timer.h"

extern "C" {
    #include "LCD_Driver.h"
    #include "LCD_Touch.h"
    #include "LCD_GUI.h"
    #include "DEV_Config.h"
}

#include "context.h"
#include "LCD_letter.h"
#include "request.hpp"
#include "sd_card_wrapper.hpp"
#include "ocr_benchmark_sample.h"

#define SD_CARD_FILENAME "large_request_data_test.bin"
#define WIFI_CFG_FILENAME "wifi_list.cfg"
#define DEFAULT_REQUEST_CHUNK_SIZE 2048
#define DEFAULT_CHUNK_SLEEP_MS 0
#define STUDENT_REQUEST_PREFIX "id_256780IAXD"
#define SERIAL_LINE_MAX 256

#define E2E_AUTOPLAY_MAGIC 0xE2EA7701u
#define E2E_DONE_MAGIC     0xE2ED09E1u

struct WifiProfile {
    std::string ssid;
    std::string pass;
};

struct ChunkedTransferMetrics {
    size_t chunk_size;
    uint32_t sleep_ms;
    size_t total_packets;
    size_t failed_packets;
    double sd_write_ms;
    double total_request_ms;
    bool ok;
    char ocr_result[64];
};

mutex_t mutex;
OCR_Inference inference;

static bool g_cyw43_ready = false;
static bool g_wifi_connected = false;
static char g_connected_ssid[48] = "";
static uint32_t g_request_seq = 1;
static size_t g_active_chunk_size = DEFAULT_REQUEST_CHUNK_SIZE;
static uint32_t g_active_sleep_ms = DEFAULT_CHUNK_SLEEP_MS;
static char s_serial_buf[SERIAL_LINE_MAX];
static int s_serial_len = 0;
static volatile bool g_stop_core1 = false;
static volatile bool g_core1_parked = false;

static inline void debug_unpause_timer(void)
{
    timer_hw->dbgpause = 0;
}

void core1_entry()
{
    while (!g_stop_core1) {
        LCD_SetBackLight(1000);
        TP_DrawBoard();
        sleep_ms(2);
    }
    g_core1_parked = true;
    while (true) {
        __wfi();
    }
}

static std::vector<WifiProfile> load_sd_wifi_profiles(SD_CardWrapper* sd_card)
{
    std::vector<WifiProfile> list;
    if (sd_card == nullptr || !sd_card->isMounted()) return list;
    std::vector<uint8_t> raw;
    if (sd_card->getFileSize(WIFI_CFG_FILENAME) == 0) return list;
    if (!sd_card->readFile(WIFI_CFG_FILENAME, raw) || raw.empty()) return list;

    std::string text(reinterpret_cast<const char*>(raw.data()), raw.size());
    size_t pos = 0;
    while (pos < text.size()) {
        size_t end = text.find('\n', pos);
        if (end == std::string::npos) end = text.size();
        std::string line = text.substr(pos, end - pos);
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (!line.empty()) {
            size_t tab = line.find('\t');
            WifiProfile p;
            if (tab == std::string::npos) {
                p.ssid = line;
            } else {
                p.ssid = line.substr(0, tab);
                p.pass = line.substr(tab + 1);
            }
            if (!p.ssid.empty()) list.push_back(p);
        }
        pos = end + 1;
    }
    return list;
}

static bool save_sd_wifi_profile(SD_CardWrapper* sd_card, const std::string& ssid, const std::string& pass)
{
    if (sd_card == nullptr || !sd_card->isMounted() || ssid.empty()) return false;
    std::vector<WifiProfile> existing = load_sd_wifi_profiles(sd_card);
    std::string out = ssid + "\t" + pass + "\n";
    for (const auto& p : existing) {
        if (p.ssid != ssid && out.size() < 512) {
            out += p.ssid + "\t" + p.pass + "\n";
        }
    }
    sd_card->createFile(WIFI_CFG_FILENAME);
    sd_card->clearFile(WIFI_CFG_FILENAME);
    return sd_card->writeFile(WIFI_CFG_FILENAME, out.data(), out.size());
}

static bool try_one_wifi(const char* ssid, const char* pass, uint32_t timeout_ms)
{
    if (ssid == nullptr || ssid[0] == '\0') return false;
    uint32_t auth = (pass != nullptr && pass[0] != '\0') ? CYW43_AUTH_WPA2_AES_PSK : CYW43_AUTH_OPEN;
    printf("Trying Wi-Fi '%s' (%s)...\n", ssid, (auth == CYW43_AUTH_OPEN) ? "open" : "WPA2");
    if (cyw43_arch_wifi_connect_timeout_ms(ssid, pass ? pass : "", auth, timeout_ms) == 0) {
        snprintf(g_connected_ssid, sizeof(g_connected_ssid), "%s", ssid);
        printf("Wi-Fi connected to '%s'\n", ssid);
        g_wifi_connected = true;
        return true;
    }
    return false;
}

static bool connect_wifi_with_fallback(SD_CardWrapper* sd_card)
{
    if (!g_cyw43_ready) {
        if (cyw43_arch_init()) {
            printf("Wi-Fi chip init failed\n");
            return false;
        }
        g_cyw43_ready = true;
        cyw43_arch_enable_sta_mode();
    }

    std::vector<WifiProfile> candidates = load_sd_wifi_profiles(sd_card);
    if (WIFI_SSID[0] != '\0') {
        bool seen = false;
        for (const auto& c : candidates) if (c.ssid == WIFI_SSID) seen = true;
        if (!seen) candidates.push_back({WIFI_SSID, WIFI_PASSWORD});
    }
    bool taltech_seen = false;
    for (const auto& c : candidates) if (c.ssid == "TalTech") taltech_seen = true;
    if (!taltech_seen) candidates.push_back({"TalTech", ""});

    for (const auto& c : candidates) {
        if (try_one_wifi(c.ssid.c_str(), c.pass.c_str(), 5500)) {
            return true;
        }
    }

    printf("No 2.4 GHz Wi-Fi in range; SD buffering & USB chunk bridge remain active.\n");
    g_wifi_connected = false;
    g_connected_ssid[0] = '\0';
    return false;
}

int write_data_to_sd_card(SD_CardWrapper &sd_card, uint8_t* data)
{
    if (!sd_card.isMounted() || data == nullptr) return -1;
    if (!sd_card.createFile(SD_CARD_FILENAME)) return -1;
    if (!sd_card.clearFile(SD_CARD_FILENAME)) return -1;
    if (!sd_card.writeFile(SD_CARD_FILENAME, data, DATA_SIZE)) return -1;
    if (sd_card.getFileSize(SD_CARD_FILENAME) != DATA_SIZE) return -1;
    printf("SD_WRITE_OK,bytes=%d\n", DATA_SIZE);
    return 0;
}

static void format_chunk_json(const std::vector<uint8_t>& chunk_buf,
                              size_t chunk_elems,
                              size_t offset,
                              size_t file_size,
                              const char* req_id,
                              size_t packet_idx,
                              size_t total_packets,
                              std::string& json_body)
{
    json_body.clear();
    json_body.append("{\"x\": \"");
    char num_buf[8];
    for (size_t i = 0; i < chunk_elems; i++) {
        int n = snprintf(num_buf, sizeof(num_buf), "%u", static_cast<unsigned>(chunk_buf[i]));
        json_body.append(num_buf, static_cast<size_t>(n));
        if (offset + i + 1 < file_size) {
            json_body.push_back(',');
        }
    }
    char meta_buf[128];
    snprintf(meta_buf, sizeof(meta_buf),
             "\", \"request_id\": \"%s\", \"packet_index\": %zu, \"total_packets\": %zu}",
             req_id, packet_idx, total_packets);
    json_body.append(meta_buf);
}

static void set_lcd_prediction_text(const char* text)
{
    if (inference.response != NULL) {
        free(inference.response);
        inference.response = NULL;
    }
    size_t len = strlen(text);
    inference.response = static_cast<char*>(malloc(len + 1));
    if (inference.response != NULL) {
        memcpy(inference.response, text, len + 1);
    }
}

static void http_wait_anim_cb(void* /*user*/)
{
    TP_TickOcrProgressAnim();
}

static int read_sd_and_post_chunked(SD_CardWrapper &sd_card,
                                    HttpRequest *request,
                                    size_t chunk_size,
                                    uint32_t sleep_time_ms,
                                    ChunkedTransferMetrics *metrics_out,
                                    bool show_ui = true)
{
    size_t file_size = sd_card.getFileSize(SD_CARD_FILENAME);
    if (file_size != DATA_SIZE) return -1;

    size_t total_packets = (file_size + chunk_size - 1) / chunk_size;
    size_t failed_packets = 0;

    char req_id[48];
    snprintf(req_id, sizeof(req_id), "%s_%lu", STUDENT_REQUEST_PREFIX, (unsigned long)(g_request_seq++));

    std::vector<uint8_t> chunk_buf;
    std::string json_body;
    json_body.reserve(chunk_size * 4 + 160);

    char final_text[64] = "";
    absolute_time_t req_start = get_absolute_time();

    if (show_ui) {
        request->set_wait_callback(http_wait_anim_cb, nullptr);
    } else {
        request->set_wait_callback(nullptr, nullptr);
    }

    size_t offset = 0;
    for (size_t packet_idx = 0; packet_idx < total_packets; packet_idx++) {
        size_t remaining = file_size - offset;
        size_t chunk_elems = (remaining > chunk_size) ? chunk_size : remaining;

        if (!sd_card.readChunkedFile(SD_CARD_FILENAME, chunk_buf, chunk_elems, offset)) {
            failed_packets++;
            offset += chunk_elems;
            continue;
        }

        if (show_ui) {
            char msg[56];
            int pct = 28 + static_cast<int>((packet_idx * 62u) / total_packets);
            if (packet_idx + 1 == total_packets) {
                snprintf(msg, sizeof(msg), "4/4 POST pkt %zu/%zu -> wait OCR",
                         packet_idx + 1, total_packets);
                pct = 90;
            } else {
                snprintf(msg, sizeof(msg), "3/4 POST pkt %zu/%zu (%zuB) -> server",
                         packet_idx + 1, total_packets, chunk_elems);
            }
            TP_ShowOcrProgress(msg, pct, static_cast<int>(packet_idx + 1),
                               static_cast<int>(total_packets), true);
        }

        format_chunk_json(chunk_buf, chunk_elems, offset, file_size, req_id, packet_idx, total_packets, json_body);

        request->reinitialize();
        request->set_body_raw(json_body.c_str(), json_body.size());

        ResponseDataStr resp = request->post();
        if (!resp.status_ok) {
            failed_packets++;
            if (show_ui) {
                char err_msg[56];
                snprintf(err_msg, sizeof(err_msg), "HTTP error on pkt %zu/%zu",
                         packet_idx + 1, total_packets);
                TP_ShowOcrProgress(err_msg, -1, static_cast<int>(packet_idx + 1),
                                   static_cast<int>(total_packets), false);
            }
        } else {
            if (packet_idx == total_packets - 1 && resp.y != NULL) {
                snprintf(final_text, sizeof(final_text), "%s", resp.y);
            }
            printf("Packet %zu/%zu OK -> %s\n", packet_idx + 1, total_packets, resp.y ? resp.y : "");
            if (show_ui && packet_idx + 1 < total_packets) {
                int pct_done = 28 + static_cast<int>(((packet_idx + 1) * 62u) / total_packets);
                char ok_msg[56];
                snprintf(ok_msg, sizeof(ok_msg), "3/4 Ack pkt %zu/%zu OK",
                         packet_idx + 1, total_packets);
                TP_ShowOcrProgress(ok_msg, pct_done, static_cast<int>(packet_idx + 1),
                                   static_cast<int>(total_packets), true);
            }
        }

        if (resp.y != NULL) {
            free(resp.y);
            resp.y = NULL;
        }

        offset += chunk_elems;
        if (sleep_time_ms > 0 && packet_idx + 1 < total_packets) {
            sleep_ms(sleep_time_ms);
        }
    }

    request->set_wait_callback(nullptr, nullptr);

    double total_req_ms = absolute_time_diff_us(req_start, get_absolute_time()) / 1000.0;
    if (metrics_out != nullptr) {
        metrics_out->chunk_size = chunk_size;
        metrics_out->sleep_ms = sleep_time_ms;
        metrics_out->total_packets = total_packets;
        metrics_out->failed_packets = failed_packets;
        metrics_out->total_request_ms = total_req_ms;
        metrics_out->ok = (failed_packets == 0 && final_text[0] != '\0');
        snprintf(metrics_out->ocr_result, sizeof(metrics_out->ocr_result), "%s", final_text);
    }

    if (failed_packets == 0 && final_text[0] != '\0') {
        if (show_ui) {
            TP_ShowOcrProgress("4/4 OCR response received!", 100,
                               static_cast<int>(total_packets),
                               static_cast<int>(total_packets), false);
            sleep_ms(180);
        }
        set_lcd_prediction_text(final_text);
        return 0;
    }
    return -1;
}

static bool try_usb_bridge_chunked_ocr(SD_CardWrapper &sd_card, size_t chunk_size, char* out_text, size_t out_sz)
{
    size_t file_size = sd_card.getFileSize(SD_CARD_FILENAME);
    if (file_size != DATA_SIZE) return false;
    size_t total_packets = (file_size + chunk_size - 1) / chunk_size;

    char req_id[48];
    snprintf(req_id, sizeof(req_id), "%s_br_%lu", STUDENT_REQUEST_PREFIX, (unsigned long)(g_request_seq++));

    std::vector<uint8_t> chunk_buf;
    std::string json_body;
    json_body.reserve(chunk_size * 4 + 160);

    size_t offset = 0;
    for (size_t p = 0; p < total_packets; p++) {
        size_t rem = file_size - offset;
        size_t elems = (rem > chunk_size) ? chunk_size : rem;
        if (!sd_card.readChunkedFile(SD_CARD_FILENAME, chunk_buf, elems, offset)) return false;

        char msg[56];
        int pct = 28 + static_cast<int>((p * 62u) / total_packets);
        if (p + 1 == total_packets) {
            snprintf(msg, sizeof(msg), "4/4 POST pkt %zu/%zu -> wait OCR", p + 1, total_packets);
            pct = 90;
        } else {
            snprintf(msg, sizeof(msg), "3/4 POST pkt %zu/%zu (%zuB) -> server", p + 1, total_packets, elems);
        }
        TP_ShowOcrProgress(msg, pct, static_cast<int>(p + 1), static_cast<int>(total_packets), true);

        format_chunk_json(chunk_buf, elems, offset, file_size, req_id, p, total_packets, json_body);
        printf("BRIDGE_PKT,%zu,%zu,%s\n", p, total_packets, json_body.c_str());
        stdio_flush();
        offset += elems;

        // Flow-controlled per-packet ACK (1200 ms on pkt 0 detects standalone battery mode quickly!)
        uint32_t wait_ms = (p == 0) ? 1200 : 8000;
        absolute_time_t pkt_dl = make_timeout_time_ms(wait_ms);
        char ack_buf[128];
        int ack_len = 0;
        bool got_ack = false;
        while (absolute_time_diff_us(get_absolute_time(), pkt_dl) > 0) {
            int c = getchar_timeout_us(5000);
            if (c == PICO_ERROR_TIMEOUT) {
                TP_TickOcrProgressAnim();
                continue;
            }
            if (c == '\n' || c == '\r') {
                if (ack_len > 0) {
                    ack_buf[ack_len] = '\0';
                    if (strcmp(ack_buf, "ACK") == 0) {
                        got_ack = true;
                        break;
                    }
                    if (strncmp(ack_buf, "BRIDGE_RESP,", 12) == 0) {
                        snprintf(out_text, out_sz, "%s", ack_buf + 12);
                        TP_ShowOcrProgress("4/4 OCR response received!", 100,
                                           static_cast<int>(total_packets),
                                           static_cast<int>(total_packets), false);
                        sleep_ms(180);
                        return true;
                    }
                    ack_len = 0;
                }
            } else if (ack_len < (int)sizeof(ack_buf) - 1) {
                ack_buf[ack_len++] = static_cast<char>(c);
            }
        }
        if (!got_ack) {
            return false; // No USB host bridge listening (e.g. standalone battery mode)
        }
        if (p + 1 < total_packets) {
            int pct_done = 28 + static_cast<int>(((p + 1) * 62u) / total_packets);
            char ok_msg[56];
            snprintf(ok_msg, sizeof(ok_msg), "3/4 Ack pkt %zu/%zu OK", p + 1, total_packets);
            TP_ShowOcrProgress(ok_msg, pct_done, static_cast<int>(p + 1),
                               static_cast<int>(total_packets), true);
        }
    }

    TP_ShowOcrProgress("4/4 Waiting server OCR response", 94,
                       static_cast<int>(total_packets),
                       static_cast<int>(total_packets), true);

    char line[128];
    int len = 0;
    absolute_time_t deadline = make_timeout_time_ms(6000);
    while (absolute_time_diff_us(get_absolute_time(), deadline) > 0) {
        int c = getchar_timeout_us(5000);
        if (c == PICO_ERROR_TIMEOUT) {
            TP_TickOcrProgressAnim();
            continue;
        }
        if (c == '\n' || c == '\r') {
            if (len > 0) {
                line[len] = '\0';
                if (strncmp(line, "BRIDGE_RESP,", 12) == 0) {
                    snprintf(out_text, out_sz, "%s", line + 12);
                    TP_ShowOcrProgress("4/4 OCR response received!", 100,
                                       static_cast<int>(total_packets),
                                       static_cast<int>(total_packets), false);
                    sleep_ms(180);
                    return true;
                }
                len = 0;
            }
        } else if (len < (int)sizeof(line) - 1) {
            line[len++] = static_cast<char>(c);
        }
    }
    return false;
}

int read_data_from_sd_card_and_post_request(SD_CardWrapper &sd_card, HttpRequest *request)
{
    ChunkedTransferMetrics m = {};
    int rc = read_sd_and_post_chunked(sd_card, request, g_active_chunk_size, g_active_sleep_ms, &m);
    printf("OCR_TRANSFER_SUMMARY,chunk=%zu,sleep_ms=%lu,packets=%zu,failed=%zu,req_ms=%.2f,ok=%d,text=%s\n",
           m.chunk_size, (unsigned long)m.sleep_ms, m.total_packets, m.failed_packets,
           m.total_request_ms, m.ok ? 1 : 0, m.ocr_result);
    return rc;
}

static void perform_logout_to_app1(SD_CardWrapper* sd_card, bool mark_e2e_done)
{
    inference.state = PROCESSING;
    g_stop_core1 = true;
    absolute_time_t park_deadline = make_timeout_time_ms(200);
    while (!g_core1_parked && absolute_time_diff_us(get_absolute_time(), park_deadline) > 0) {
        tight_loop_contents();
    }

    absolute_time_t t0 = get_absolute_time();
    multicore_reset_core1();
    if (g_cyw43_ready) {
        cyw43_arch_deinit();
        g_cyw43_ready = false;
        g_wifi_connected = false;
    }
    if (sd_card != nullptr) {
        delete sd_card;
    }

    watchdog_hw->scratch[0] = 0u;
    watchdog_hw->scratch[1] = mark_e2e_done ? E2E_DONE_MAGIC : 0u;

    int64_t teardown_us = absolute_time_diff_us(t0, get_absolute_time());
    printf("CTX_SWITCH_TO_APP1,teardown_us=%lld,target_addr=0x%08X\n",
           (long long)teardown_us, (unsigned)(XIP_BASE + MNIST_APP_OFFSET));
    stdio_flush();

    jump_to_image(MNIST_APP_OFFSET);
}

static void run_visual_demo_ocr_and_logout(SD_CardWrapper* sd_card, HttpRequest* request)
{
    mutex_enter_blocking(&mutex);
    inference.state = PROCESSING;
    sleep_ms(30);

    printf("DEMO_OCR_START,wifi_up=%d\n", g_wifi_connected ? 1 : 0);
    TP_RenderOcrSampleOnBox(TEST_OCR_REQUEST);
    TP_ShowOcrProgress("1/4 Compress 360x120->180x60 (10.8KB)", 14, 0, 0, false);
    sleep_ms(320);

    TP_ShowOcrProgress("2/4 Buffering 10,800B -> microSD", 22, 0, 0, true);
    char shown_text[64] = "SD OK (Offline)";
    if (write_data_to_sd_card(*sd_card, const_cast<uint8_t*>(TEST_OCR_REQUEST)) == 0) {
        TP_ShowOcrProgress("2/4 microSD buffered (10,800B OK)", 26, 0, 0, false);
        sleep_ms(180);
        if (g_wifi_connected) {
            if (read_data_from_sd_card_and_post_request(*sd_card, request) == 0 && inference.response != NULL) {
                snprintf(shown_text, sizeof(shown_text), "%s", inference.response);
            }
        } else {
            char bridged[64] = "";
            if (try_usb_bridge_chunked_ocr(*sd_card, g_active_chunk_size, bridged, sizeof(bridged))) {
                snprintf(shown_text, sizeof(shown_text), "%s", bridged);
                set_lcd_prediction_text(shown_text);
            } else {
                set_lcd_prediction_text(shown_text);
            }
        }
    }

    printf("DEMO_OCR_DONE,text=%s\n", shown_text);
    inference.state = DEFAULT; // Let Core 1 render `Predicted: <text>` onto LCD!
    mutex_exit(&mutex);

    sleep_ms(3200);

    mutex_enter_blocking(&mutex);
    perform_logout_to_app1(sd_card, true);
    mutex_exit(&mutex);
}

static void run_sd_benchmark(SD_CardWrapper &sd_card)
{
    static const size_t kChunkSizes[] = {256, 512, 1024, 2048};
    printf("SD_BENCH_BEGIN,bytes=%d\n", DATA_SIZE);
    for (size_t cs : kChunkSizes) {
        absolute_time_t w0 = get_absolute_time();
        int wrc = write_data_to_sd_card(sd_card, const_cast<uint8_t*>(TEST_OCR_REQUEST));
        double write_ms = absolute_time_diff_us(w0, get_absolute_time()) / 1000.0;

        size_t packets = (DATA_SIZE + cs - 1) / cs;
        std::vector<uint8_t> buf;
        bool verified = (wrc == 0);
        absolute_time_t r0 = get_absolute_time();
        size_t offset = 0;
        for (size_t p = 0; p < packets && verified; p++) {
            size_t rem = DATA_SIZE - offset;
            size_t n = (rem > cs) ? cs : rem;
            if (!sd_card.readChunkedFile(SD_CARD_FILENAME, buf, n, offset) ||
                memcmp(buf.data(), TEST_OCR_REQUEST + offset, n) != 0) {
                verified = false;
                break;
            }
            offset += n;
        }
        double read_ms = absolute_time_diff_us(r0, get_absolute_time()) / 1000.0;
        printf("SD_CSV,%zu,%zu,%.2f,%.2f,%d\n", cs, packets, write_ms, read_ms, verified ? 1 : 0);
    }
    printf("SD_BENCH_END\n");
}

static void run_http_benchmark(SD_CardWrapper &sd_card, HttpRequest *request, int trials)
{
    static const size_t kChunkSizes[] = {256, 512, 1024, 2048};
    static const uint32_t kSleepMs[] = {0, 50, 100, 250};

    if (!g_wifi_connected && !connect_wifi_with_fallback(&sd_card)) {
        printf("HTTP_BENCH_ERROR,wifi_not_connected\n");
        return;
    }

    printf("HTTP_BENCH_BEGIN,trials=%d,bytes=%d,host=%s\n", trials, DATA_SIZE, HOST);
    for (size_t cs : kChunkSizes) {
        for (uint32_t slp : kSleepMs) {
            for (int t = 1; t <= trials; t++) {
                absolute_time_t w0 = get_absolute_time();
                int wrc = write_data_to_sd_card(sd_card, const_cast<uint8_t*>(TEST_OCR_REQUEST));
                double sd_write_ms = absolute_time_diff_us(w0, get_absolute_time()) / 1000.0;
                if (wrc != 0) {
                    printf("HTTP_CSV,%d,%zu,%lu,0,%.2f,0.00,1,0,SD_ERR\n",
                           t, cs, (unsigned long)slp, sd_write_ms);
                    continue;
                }
                ChunkedTransferMetrics m = {};
                read_sd_and_post_chunked(sd_card, request, cs, slp, &m, false);
                printf("HTTP_CSV,%d,%zu,%lu,%zu,%.2f,%.2f,%zu,%d,%s\n",
                       t, cs, (unsigned long)slp, m.total_packets,
                       sd_write_ms, m.total_request_ms, m.failed_packets,
                       m.ok ? 1 : 0, m.ocr_result[0] ? m.ocr_result : "ERR");
                sleep_ms(300);
            }
        }
    }
    printf("HTTP_BENCH_END\n");
}

static void handle_serial_command(const char* cmd, SD_CardWrapper* sd_card, HttpRequest* request)
{
    if (strcmp(cmd, "INFO") == 0) {
        printf("APP2_READY,sd_mounted=%d,wifi_up=%d,ssid=%s,vtor=0x%08X,app1_addr=0x%08X,demo_e2e=1\n",
               (sd_card && sd_card->isMounted()) ? 1 : 0,
               g_wifi_connected ? 1 : 0,
               g_connected_ssid[0] ? g_connected_ssid : "none",
               (unsigned)scb_hw->vtor,
               (unsigned)(XIP_BASE + MNIST_APP_OFFSET));
        return;
    }
    if (strncmp(cmd, "WIFI_ADD,", 9) == 0) {
        std::string rest(cmd + 9);
        size_t sep = rest.find('\t');
        if (sep == std::string::npos) sep = rest.find(',');
        std::string ssid = (sep == std::string::npos) ? rest : rest.substr(0, sep);
        std::string pass = (sep == std::string::npos) ? "" : rest.substr(sep + 1);
        bool saved = save_sd_wifi_profile(sd_card, ssid, pass);
        bool conn = try_one_wifi(ssid.c_str(), pass.c_str(), 7000);
        printf("WIFI_SAVED,ssid=%s,saved=%d,connected=%d\n", ssid.c_str(), saved ? 1 : 0, conn ? 1 : 0);
        return;
    }
    if (strcmp(cmd, "WIFI_LIST") == 0) {
        auto profs = load_sd_wifi_profiles(sd_card);
        printf("WIFI_LIST_BEGIN,count=%zu\n", profs.size());
        for (const auto& p : profs) {
            printf("WIFI_PROFILE,ssid=%s,auth=%s\n", p.ssid.c_str(), p.pass.empty() ? "OPEN" : "WPA2");
        }
        printf("WIFI_PROFILE,ssid=TalTech,auth=OPEN_BUILTIN\n");
        printf("WIFI_LIST_END\n");
        return;
    }
    if (strcmp(cmd, "WIFI_RETRY") == 0) {
        bool ok = connect_wifi_with_fallback(sd_card);
        printf("WIFI_STATUS,connected=%d,ssid=%s\n", ok ? 1 : 0, g_connected_ssid);
        return;
    }
    if (strcmp(cmd, "DEMO_OCR") == 0) {
        run_visual_demo_ocr_and_logout(sd_card, request);
        return;
    }
    if (strcmp(cmd, "BENCH_SD") == 0) {
        mutex_enter_blocking(&mutex);
        inference.state = PROCESSING;
        run_sd_benchmark(*sd_card);
        inference.state = DEFAULT;
        mutex_exit(&mutex);
        return;
    }
    if (strncmp(cmd, "BENCH_HTTP", 10) == 0) {
        int trials = 2;
        if (cmd[10] == ',') {
            int parsed = atoi(cmd + 11);
            if (parsed >= 1 && parsed <= 10) trials = parsed;
        }
        mutex_enter_blocking(&mutex);
        inference.state = PROCESSING;
        run_http_benchmark(*sd_card, request, trials);
        inference.state = DEFAULT;
        mutex_exit(&mutex);
        return;
    }
    if (strcmp(cmd, "LOGOUT") == 0) {
        mutex_enter_blocking(&mutex);
        perform_logout_to_app1(sd_card, true);
        mutex_exit(&mutex);
        return;
    }
}

static void poll_serial_nonblocking(SD_CardWrapper* sd_card, HttpRequest* request)
{
    int c;
    while ((c = getchar_timeout_us(0)) != PICO_ERROR_TIMEOUT) {
        if (c == '\n' || c == '\r') {
            if (s_serial_len > 0) {
                s_serial_buf[s_serial_len] = '\0';
                handle_serial_command(s_serial_buf, sd_card, request);
                s_serial_len = 0;
            }
        } else if (s_serial_len < SERIAL_LINE_MAX - 1) {
            s_serial_buf[s_serial_len++] = static_cast<char>(c);
        }
    }
}

int main(void)
{
    System_Init();
    debug_unpause_timer();
    mutex_init(&mutex);

    bool continue_e2e_demo = (watchdog_hw->scratch[0] == E2E_AUTOPLAY_MAGIC);
    watchdog_hw->scratch[0] = 0u;

    sleep_ms(1200);

    // IMPORTANT: Initialize and mount SD card BEFORE cyw43_arch_init() to prevent PIO/CYW43 hang.
    SD_CardWrapper* sd_card = new SD_CardWrapper();

    LCD_SCAN_DIR lcd_scan_dir = U2D_R2L;
    Letter_Init(lcd_scan_dir, &inference);
    TP_ShowOcrProgress("Connecting 2.4 GHz Wi-Fi...", 25, 0, 0, true);

    connect_wifi_with_fallback(sd_card);

    Letter_Init(lcd_scan_dir, &inference);
    char hdr[64];
    if (g_wifi_connected) {
        snprintf(hdr, sizeof(hdr), "App 2: Wi-Fi OK (%.18s)", g_connected_ssid);
    } else {
        snprintf(hdr, sizeof(hdr), "App 2: SD + Bridge Mode");
    }
    GUI_DisString_EN(95, 5, hdr, &Font12, WHITE, g_wifi_connected ? GREEN : BLUE);

    HttpRequest request(URL_REQUEST);

    printf("APP2_BOOT,sd_mounted=%d,wifi_up=%d,ssid=%s,vtor=0x%08X,host=%s,demo=%d\n",
           sd_card->isMounted() ? 1 : 0,
           g_wifi_connected ? 1 : 0,
           g_connected_ssid[0] ? g_connected_ssid : "none",
           (unsigned)scb_hw->vtor,
           HOST,
           continue_e2e_demo ? 1 : 0);

    while (getchar_timeout_us(0) != PICO_ERROR_TIMEOUT) {}
    s_serial_len = 0;

    multicore_launch_core1(core1_entry);

    if (continue_e2e_demo) {
        sleep_ms(800); // Give host USB serial 0.8 s to open /dev/pico if attached
        run_visual_demo_ocr_and_logout(sd_card, &request);
    }

    while (true) {
        poll_serial_nonblocking(sd_card, &request);

        uint32_t g = 0;
        if (!multicore_fifo_pop_timeout_us(1000, &g)) {
            continue;
        }

        if (g == CORE1_EXIT_FLAG) {
            mutex_enter_blocking(&mutex);
            perform_logout_to_app1(sd_card, true);
            mutex_exit(&mutex);
            break;
        }

        if (g != OCR_MULTICORE_RUN_INFERENCE_FLAG) {
            continue;
        }

        mutex_enter_blocking(&mutex);
        inference.state = PROCESSING;

        TP_ShowOcrProgress("2/4 Buffering 10,800B -> microSD", 22, 0, 0, true);
        if (write_data_to_sd_card(*sd_card, inference.data) != 0) {
            TP_ShowOcrProgress("SD card write failed!", -1, 0, 0, false);
            inference.state = DEFAULT;
            mutex_exit(&mutex);
            continue;
        }
        TP_ShowOcrProgress("2/4 microSD buffered (10,800B OK)", 26, 0, 0, false);
        sleep_ms(140);

        if (!g_wifi_connected && !connect_wifi_with_fallback(sd_card)) {
            char bridged[64] = "";
            if (try_usb_bridge_chunked_ocr(*sd_card, g_active_chunk_size, bridged, sizeof(bridged))) {
                set_lcd_prediction_text(bridged);
            } else {
                set_lcd_prediction_text("Wi-Fi offline (SD saved)");
            }
            inference.state = DEFAULT;
            mutex_exit(&mutex);
            continue;
        }

        if (read_data_from_sd_card_and_post_request(*sd_card, &request) != 0) {
            set_lcd_prediction_text("HTTP error (retry SEND)");
        }
        inference.state = DEFAULT;
        mutex_exit(&mutex);
    }

    return 0;
}
