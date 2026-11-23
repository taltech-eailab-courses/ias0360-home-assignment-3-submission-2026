#include <cstdio>

#include "digit_log.h"
#include "digit_model.h"
#include "LCD_Touch.h"
#include "pico/multicore.h"
#include "pico/stdlib.h"
#include "pico/util/queue.h"

namespace {

#ifndef H3_RUN_NAME
#define H3_RUN_NAME "RUN001"
#endif

enum class Operation { open, save, export_csv };
struct Job { Operation operation; h3::Attempt attempt; };
struct Reply { Operation operation; bool ok; unsigned saved; };

static_assert(BOX_W == 280 && BOX_H == 240, "The H2 preprocessing expects this drawing area");
h3::DigitLog logbook(H3_RUN_NAME);
queue_t jobs;
queue_t replies;
h3::Attempt pending;
unsigned saved = 0;
bool busy = false;
bool ready = false;
bool done = false;
bool got_model = false;
bool manual = false;

void storage_worker() {
    while (true) {
        Job job;
        queue_remove_blocking(&jobs, &job);
        bool ok = false;
        switch (job.operation) {
        case Operation::open: ok = logbook.open(); break;
        case Operation::save: ok = logbook.commit(job.attempt); break;
        case Operation::export_csv: ok = logbook.export_csv(); break;
        }
        const Reply reply{job.operation, ok, logbook.saved()};
        queue_add_blocking(&replies, &reply);
    }
}

void status(const char* text, COLOR color = BLACK) {
    GUI_DrawRectangle(0, 300, 479, 319, WHITE, DRAW_FULL, DOT_PIXEL_1X1);
    GUI_DisString_EN(4, 303, text, &Font12, WHITE, color);
}

void header() {
    GUI_DrawRectangle(0, 0, 479, 44, WHITE, DRAW_FULL, DOT_PIXEL_1X1);
    char line[80];
    if (saved < h3::kSamples) {
        std::snprintf(line, sizeof(line), "Draw digit: %u", h3::expected_digit(saved + 1));
    } else {
        std::snprintf(line, sizeof(line), "%s - 100/100", done ? "Done" : "Exporting CSV");
    }
    GUI_DisString_EN(4, 0, line, &Font24, WHITE, BLUE);
    std::snprintf(line, sizeof(line), "Saved: %u/%u  |  %s",
                  saved, h3::kSamples, done ? "Power off before removing the card" : "Auto-save: 2 s");
    GUI_DisString_EN(4, 28, line, &Font12, WHITE, BLACK);
}

void print_state() {
    std::printf("H3 %s run=%s saved=%u/%u sd_ready=%u model_ready=%u pending=%u done=%u ink=%u busy=%u stage=%s\n",
                ready ? "READY" : "WAIT", H3_RUN_NAME, saved, h3::kSamples,
                unsigned(ready), unsigned(got_model), pending.sample, unsigned(done), TP_InkPixels(),
                unsigned(busy), logbook.stage());
}

void submit(Operation operation, const char* label) {
    manual = false;
    busy = true;
    status(label);
    const Job job{operation, pending};
    queue_add_blocking(&jobs, &job);
}

void poll_storage() {
    Reply reply;
    if (!queue_try_remove(&replies, &reply)) return;
    busy = false;
    if (reply.operation == Operation::open) {
        ready = reply.ok;
        if (ready) {
            saved = reply.saved;
            TP_ClearCanvas();
            header();
            status("Draw a digit. Wait 2 s or tap SAVE.");
            if (saved == h3::kSamples) submit(Operation::export_csv, "Exporting the CSV ...");
        } else {
            status("SD error. Tap SAVE to retry the card check.", RED);
        }
    } else if (reply.operation == Operation::export_csv) {
        done = reply.ok;
        header();
        status(done ? "Power off. Copy " H3_RUN_NAME " from the card." : "SD error. Tap SAVE to retry the CSV export.",
               done ? BLUE : RED);
    } else if (!reply.ok) {
        status("SD error. Tap SAVE to retry this attempt.", RED);
    } else {
        char line[84];
        if (pending.predicted < 0) {
            std::snprintf(line, sizeof(line), "Attempt %u: inference error recorded.", pending.sample);
        } else {
            std::snprintf(line, sizeof(line), "Expected %u, read %d, %lu us. Draw the next digit.",
                          h3::expected_digit(pending.sample), pending.predicted,
                          static_cast<unsigned long>(pending.inference_us));
        }
        saved = reply.saved;
        pending = {};
        TP_ClearCanvas();
        header();
        status(line);
        if (saved == h3::kSamples) submit(Operation::export_csv, "Exporting the CSV ...");
    }
    print_state();
}

void diagnostic_predict() {
    uint8_t image[28 * 28];
    for (uint8_t& pixel : image) {
        const int value = getchar_timeout_us(1000000);
        if (value < 0) { std::puts("H3 DIAGNOSTIC timeout"); return; }
        pixel = uint8_t(value);
    }
    const auto result = h3::predict_grayscale(image);
    std::printf("H3 DIAGNOSTIC digit=%d inference_us=%lu\n",
                result.digit, static_cast<unsigned long>(result.inference_us));
}

}

int main() {
    System_Init();
    sleep_ms(500);
    LCD_Init(SCAN_DIR_DFT, 1000);
    TP_Init(SCAN_DIR_DFT, nullptr, nullptr);
    TP_GetAdFac();
    TP_Dialog();
    TP_ConsumeClearRequest();
    header();
    got_model = h3::setup_model();
    if (got_model) {
        std::printf("H3 MODEL head_8_16_8 bytes=10608 arena_used=%u\n", h3::arena_used_bytes());
        queue_init(&jobs, sizeof(Job), 1);
        queue_init(&replies, sizeof(Reply), 1);
        multicore_launch_core1(storage_worker);
        submit(Operation::open, "Checking SD ...");
    } else {
        status("Model initialization failed.", RED);
        print_state();
    }

    while (true) {
        const int command = getchar_timeout_us(0);
        if (command == '?') print_state();
        if (command == 'I' && got_model) diagnostic_predict();
        if (got_model) poll_storage();
        if (!got_model || done) { sleep_ms(5); continue; }
        if (busy) {
            static const char* last_stage = nullptr;
            const char* now = logbook.stage();
            if (now != last_stage) {
                char line[56];
                std::snprintf(line, sizeof(line), "%s (%s)", ready ? "Writing to SD" : "Checking SD", now);
                status(line);
                last_stage = now;
            }
            sleep_ms(5);
            continue;
        }

        TP_DrawBoard();
        if (TP_ConsumeClearRequest()) {
            manual = false;
            if (pending.sample == 0 && ready && saved < h3::kSamples) {
                status("Box cleared. Draw the same digit again.");
            }
        }
        if (TP_ConsumeSaveRequest()) manual = true;
        if (TP_IsTouchDown()) continue;

        if (manual && !ready) {
            submit(Operation::open, "Checking SD ...");
        } else if (manual && pending.sample != 0) {
            submit(Operation::save, "Saving to SD ...");
        } else if (manual && saved == h3::kSamples) {
            submit(Operation::export_csv, "Exporting the CSV ...");
        } else if (ready && pending.sample == 0 && saved < h3::kSamples) {
            const bool requested = h3::should_submit(TP_InkPixels(), false, manual,
                                                     TP_LastInputUs(), time_us_64());
            if (manual && !requested) status("Draw a complete digit before saving.", RED);
            manual = false;
            if (requested) {
                if (h3::prepare_canvas(TP_SavedData())) {
                    const auto result = h3::predict();
                    pending = {saved + 1, result.digit, result.inference_us};
                    submit(Operation::save, "Saving to SD ...");
                } else {
                    TP_ClearCanvas();
                    status("No digit detected. Draw it again.", RED);
                }
            }
        }
        sleep_ms(3);
    }
}
