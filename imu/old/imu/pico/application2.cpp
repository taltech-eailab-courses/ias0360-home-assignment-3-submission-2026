#include <stdio.h>
#include <stdint.h>
#include <string.h>

#include "pico/stdlib.h"
#include "pico/cyw43_arch.h"
#include "hardware/pio.h"
#include "hardware/gpio.h"

#include "icm20948.h"
#include "ws2812.pio.h"
#include "context.h"
#include "request.hpp"
#include "position_estimator.hpp"

#define HALT() while (1) { tight_loop_contents(); }

const uint WS2812_PIN = 4;
const uint32_t PREPARE_SECONDS = 2;      // time to get ready before each character
const uint32_t STATIONARY_US = 200000;   // hold still: stationary prefix used for gravity/bias removal
const uint32_t GESTURE_US = 3000000;     // writing window
const uint32_t OUTPUT_RATE_HZ = 100;     // trajectory points sent per second
const uint32_t LOGOUT_DELAY_MS = 10000;  // stand-in for the LCD logout button

#define MAX_CHARACTERS 3
#define MAX_RECORD_SAMPLES 4096          // 0.2 s + 3 s at up to ~1.3 kHz; larger values do not fit in RAM
#define MAX_TRAJECTORY_POINTS 400
#define REQUEST_BODY_SIZE 12288

// Static: the RP2040 stacks are only a few KB
static int16_t raw_samples[MAX_RECORD_SAMPLES][3];
static float positions[MAX_RECORD_SAMPLES][3];
static float trajectories[MAX_CHARACTERS][MAX_TRAJECTORY_POINTS][3];
static uint32_t trajectory_points[MAX_CHARACTERS];
static char request_body[REQUEST_BODY_SIZE];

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

// Polls the accelerometer back to back for up to duration_us and appends the samples to raw_samples
// (same loop as lab 3.2). Returns the elapsed time in microseconds.
static uint32_t record_samples(uint32_t duration_us, uint32_t& count)
{
    IMU_ST_SENSOR_DATA gyro, accel;
    const uint32_t start_us = time_us_32();
    while (count < MAX_RECORD_SAMPLES && time_us_32() - start_us < duration_us) {
        imuDataAccGyrGet(&gyro, &accel);
        raw_samples[count][0] = accel.s16X;
        raw_samples[count][1] = accel.s16Y;
        raw_samples[count][2] = accel.s16Z;
        count++;
    }
    return time_us_32() - start_us;
}

// Position estimation (metres, sensor frame), then downsampling to OUTPUT_RATE_HZ into trajectories[index]
static bool process_character(uint32_t index, uint32_t count, uint32_t prefix, float rate_hz)
{
    if (rate_hz <= 0.0f ||
        !estimate_trajectory(raw_samples, count, prefix, rate_hz, (float)AW_LPF_CUTOFF_HZ, positions)) {
        printf("[APP2] trajectory estimation failed (%lu samples, %lu stationary, %.0f Hz)\n",
               (unsigned long)count, (unsigned long)prefix, rate_hz);
        return false;
    }

    const uint32_t points = count - prefix;
    uint32_t stride = (uint32_t)(rate_hz / OUTPUT_RATE_HZ + 0.5f);
    if (stride < 1) stride = 1;

    float min_v[3] = {positions[0][0], positions[0][1], positions[0][2]};
    float max_v[3] = {min_v[0], min_v[1], min_v[2]};
    uint32_t kept = 0;
    for (uint32_t k = 0; k < points; k++) {
        for (int i = 0; i < 3; i++) {
            if (positions[k][i] < min_v[i]) min_v[i] = positions[k][i];
            if (positions[k][i] > max_v[i]) max_v[i] = positions[k][i];
        }
        if (k % stride != 0 && k != points - 1) continue;
        if (kept >= MAX_TRAJECTORY_POINTS) {
            printf("[APP2] WARNING: trajectory truncated at %lu points\n", (unsigned long)kept);
            break;
        }
        memcpy(trajectories[index][kept], positions[k], sizeof positions[k]);
        kept++;
    }
    trajectory_points[index] = kept;

    printf("[APP2] character %lu: %lu samples, %lu points kept (stride %lu), extent x=%.3f y=%.3f z=%.3f m\n",
           (unsigned long)(index + 1), (unsigned long)count, (unsigned long)kept, (unsigned long)stride,
           max_v[0] - min_v[0], max_v[1] - min_v[1], max_v[2] - min_v[2]);
    return true;
}

// Records one character: 2 s to get ready, 0.2 s hold still, 3 s writing
static bool capture_character(uint32_t index)
{
    printf("[APP2] character %lu/%d\n", (unsigned long)(index + 1), MAX_CHARACTERS);
    for (uint32_t sec = PREPARE_SECONDS; sec > 0; sec--) {
        printf("[APP2] get ready, %lu\n", (unsigned long)sec);
        show_color_rgb(0, 0, 255);
        sleep_ms(1000);
    }

    uint32_t count = 0;
    show_color_rgb(0, 255, 0);
    printf("[APP2] hold still (%lu ms)\n", (unsigned long)(STATIONARY_US / 1000));
    record_samples(STATIONARY_US, count);
    const uint32_t prefix = count;

    printf("[APP2] write the character now (%lu ms)\n", (unsigned long)(GESTURE_US / 1000));
    const uint32_t gesture_us = record_samples(GESTURE_US, count);
    if (count >= MAX_RECORD_SAMPLES) {
        printf("[APP2] WARNING: sample buffer full, recording cut short\n");
    }
    const float rate_hz = gesture_us ? (float)(count - prefix) * 1e6f / (float)gesture_us : 0.0f;
    printf("[APP2] recorded %lu samples (%lu stationary) at %.0f Hz\n",
           (unsigned long)count, (unsigned long)prefix, rate_hz);

    show_color_rgb(255, 255, 0);
    printf("[APP2] estimating trajectory (LPF cutoff %d Hz)\n", (int)AW_LPF_CUTOFF_HZ);
    return process_character(index, count, prefix, rate_hz);
}

// Builds {"request_id", "packet_index", "total_packets", "x": "x0,y0,z0,x1,..."} for one character
static bool build_request_body(const char* request_id, uint32_t packet, uint32_t total)
{
    int n = snprintf(request_body, sizeof request_body,
                     "{\"request_id\": \"%s\", \"packet_index\": %lu, \"total_packets\": %lu, \"x\": \"",
                     request_id, (unsigned long)packet, (unsigned long)total);
    size_t off = (size_t)n;
    for (uint32_t k = 0; k < trajectory_points[packet]; k++) {
        const float* p = trajectories[packet][k];
        int w = snprintf(request_body + off, sizeof request_body - off, "%s%.4f,%.4f,%.4f",
                         k ? "," : "", p[0], p[1], p[2]);
        if (w < 0 || off + (size_t)w + 3 > sizeof request_body) return false;
        off += (size_t)w;
    }
    snprintf(request_body + off, sizeof request_body - off, "\"}");
    return true;
}

// Sends one character per packet, in order, to the server. Returns false if a packet was not accepted.
static bool upload_word(HttpRequest& http, const char* request_id)
{
    for (uint32_t packet = 0; packet < MAX_CHARACTERS; packet++) {
        if (!build_request_body(request_id, packet, MAX_CHARACTERS)) {
            printf("[APP2] packet %lu does not fit the request buffer (%lu points)\n",
                   (unsigned long)(packet + 1), (unsigned long)trajectory_points[packet]);
            return false;
        }
        printf("[APP2] packet %lu/%d: %lu points, %lu bytes\n", (unsigned long)(packet + 1), MAX_CHARACTERS,
               (unsigned long)trajectory_points[packet], (unsigned long)strlen(request_body));

        bool ok = false;
        for (int attempt = 1; attempt <= 2 && !ok; attempt++) {
            http.set_body_raw(request_body, strlen(request_body));
            HttpResult res = http.post_ex();
            ok = res.reason == HttpResult::kOk && res.http_status >= 200 && res.http_status < 300;
            printf("[APP2] packet %lu attempt %d: reason=%d HTTP %d lwip_err=%d\n",
                   (unsigned long)(packet + 1), attempt, (int)res.reason, res.http_status, res.lwip_err);
            if (res.body && res.body_len) {
                printf("[APP2] server reply: %.*s\n", (int)res.body_len, res.body);
            }
            if (ok) break;
            if (res.http_status >= 400 && res.http_status < 500) break;  // retrying a rejected packet cannot help
            sleep_ms(300);
        }
        if (!ok) return false;
        sleep_ms(300);
    }
    return true;
}

static bool connect_wifi()
{
    printf("[APP2] cyw43_arch_init\n");
    if (cyw43_arch_init()) {
        printf("[APP2] cyw43_arch_init failed\n");
        return false;
    }
    cyw43_arch_enable_sta_mode();

    printf("[APP2] connecting to Wi-Fi \"%s\"\n", AW_WIFI_SSID);
    while (cyw43_arch_wifi_connect_timeout_ms(AW_WIFI_SSID, AW_WIFI_PASSWORD, CYW43_AUTH_WPA2_AES_PSK, 30000) != 0) {
        printf("[APP2] Wi-Fi connect failed, retrying\n");
    }
    printf("[APP2] Wi-Fi connected\n");
    return true;
}

int main(void)
{
    // Runs before any USB code: a red LED here means application 2 is running
    init_pio_for_ws2812();
    show_color_rgb(255, 0, 0);

    stdio_init_all();

    // Give the host time to open the USB serial port so early logs are not lost
    for (int i = 0; i < 100 && !stdio_usb_connected(); i++) {
        sleep_ms(100);
    }
    sleep_ms(500);
    printf("[APP2] stdio initialised (usb connected: %d)\n", (int)stdio_usb_connected());
    printf("[APP2] main() running at %lu ms since boot\n", (unsigned long)to_ms_since_boot(get_absolute_time()));
    printf("=== Sub-application 2: Air-Writing ===\n");
    printf("Server: %s:%d%s\n", HOST, PORT, URL_REQUEST);
    printf("Wi-Fi SSID: %s\n", AW_WIFI_SSID);
    printf("Characters per word: %d\n\n", MAX_CHARACTERS);

    IMU_EN_SENSOR_TYPE enMotionSensorType;
    printf("[APP2] init IMU\n");
    imuInit(&enMotionSensorType);
    if (enMotionSensorType == IMU_EN_SENSOR_TYPE_NULL) {
        printf("[APP2] IMU not found\n");
        HALT();
    }
    printf("[APP2] IMU ready\n");

    show_color_rgb(255, 255, 0);
    if (!connect_wifi()) {
        HALT();
    }

    // Created after Wi-Fi is up: the constructor uses the cyw43 async context
    HttpRequest http(URL_REQUEST, HOST, PORT);
    http.set_timeouts(10000, 30000);
    printf("[APP2] HTTP client ready\n");

    for (uint32_t c = 0; c < MAX_CHARACTERS;) {
        if (capture_character(c)) {
            c++;
        } else {
            printf("[APP2] character %lu failed, write it again\n", (unsigned long)(c + 1));
        }
    }

    char request_id[32];
    snprintf(request_id, sizeof request_id, "ha3_%lu", (unsigned long)to_ms_since_boot(get_absolute_time()));
    printf("[APP2] %d characters recorded, request_id %s, sending to server\n", MAX_CHARACTERS, request_id);
    show_color_rgb(255, 255, 0);

    printf("[APP2] uploading %d packets to %s:%d\n", MAX_CHARACTERS, HOST, PORT);
    if (upload_word(http, request_id)) {
        printf("[APP2] all packets sent, the OCR result is in the last server reply above\n");
        show_color_rgb(0, 255, 255);  // cyan: upload accepted
    } else {
        printf("[APP2] upload failed, see the lines above\n");
        show_color_rgb(255, 0, 255);  // magenta: upload failed
    }

    printf("[APP2] logout in %lu s, switching to sub-application 1\n", (unsigned long)(LOGOUT_DELAY_MS / 1000));
    show_color_rgb(0, 0, 255);
    sleep_ms(LOGOUT_DELAY_MS);
    printf("[APP2] logout delay done\n");

    printf("[APP2] deinit Wi-Fi\n");
    cyw43_arch_deinit();
    printf("[APP2] Wi-Fi deinit done\n");
    show_color_rgb(255, 255, 255);  // white: about to jump back to APP1
    printf("[APP2] jumping to APP1 at offset 0x%08X\n", (unsigned)APP1_OFFSET);
    jump_to_image(APP1_OFFSET);
    return 0;
}
