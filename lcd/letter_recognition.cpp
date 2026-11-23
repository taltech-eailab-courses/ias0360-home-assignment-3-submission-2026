#include <cstdio>

#include "board_ui.h"
#include "context.h"
#include "ff.h"
#include "hw_config.h"
#include "pico/multicore.h"
#include "pico/stdio_usb.h"
#include "pico/util/queue.h"
#include "sd_card.h"

namespace {

using namespace h3ui;

constexpr Rect notebook{14, 88, 452, 154};
constexpr Rect menu_button{350, 9, 116, 30};
constexpr Rect logout_button{336, 42, 130, 30};
constexpr Rect clear_button{14, 273, 116, 34};
constexpr Rect save_button{346, 273, 120, 34};
uint8_t masks[notebook.w * notebook.h];
Canvas canvas(notebook, masks);

enum class SaveResult { saved, card_error, write_error, full };
struct Reply { SaveResult result; unsigned number; };
queue_t requests;
queue_t replies;

// Only Core 1 accesses FatFs. Core 0 keeps the canvas unchanged while saving.
Reply save_note() {
    static FATFS fs;
    static unsigned next = 1;
    if (!sd_init_driver()) return {SaveResult::card_error, 0};
    auto* card = sd_get_by_num(0);
    if (!card) return {SaveResult::card_error, 0};
    const auto* drive = sd_get_drive_prefix(card);
    if (!drive || f_mount(&fs, drive, 1) != FR_OK) return {SaveResult::card_error, 0};

    char folder[20];
    std::snprintf(folder, sizeof(folder), "%s/H3NOTES", drive);
    const auto made = f_mkdir(folder);
    FILINFO info;
    if (made != FR_OK &&
        (made != FR_EXIST || f_stat(folder, &info) != FR_OK || !(info.fattrib & AM_DIR))) {
        return {SaveResult::write_error, 0};
    }

    char final_path[40];
    for (; next <= 9999; ++next) {
        std::snprintf(final_path, sizeof(final_path), "%s/N%04u.PGM", folder, next);
        const auto found = f_stat(final_path, &info);
        if (found == FR_NO_FILE) break;
        if (found != FR_OK) return {SaveResult::write_error, 0};
    }
    if (next > 9999) return {SaveResult::full, 0};

    char temporary[40];
    std::snprintf(temporary, sizeof(temporary), "%s/NOTE.TMP", folder);
    FIL file;
    if (f_open(&file, temporary, FA_WRITE | FA_CREATE_ALWAYS) != FR_OK) {
        return {SaveResult::write_error, 0};
    }

    const auto write = [&file](const void* buffer, UINT size) {
        UINT written;
        return f_write(&file, buffer, size, &written) == FR_OK && written == size;
    };
    char header[31];
    const auto length = std::snprintf(header, sizeof(header), "P5\n%d %d\n255\n", notebook.w, notebook.h);
    bool ok = write(header, length);
    uint8_t row[notebook.w];
    for (int y = 0; ok && y < notebook.h; ++y) {
        for (int x = 0; x < notebook.w; ++x) row[x] = masks[y * notebook.w + x] ? 0 : 255;
        ok = write(row, sizeof(row));
    }
    if (ok) ok = f_sync(&file) == FR_OK;
    if (f_close(&file) != FR_OK) ok = false;
    if (!ok) return {SaveResult::write_error, 0};
    if (f_rename(temporary, final_path) != FR_OK &&
        (f_stat(final_path, &info) != FR_OK || (info.fattrib & AM_DIR) ||
         info.fsize != unsigned(length + sizeof(masks)))) {
        return {SaveResult::write_error, 0};
    }
    return {SaveResult::saved, next++};
}

void storage_worker() {
    while (true) {
        bool requested;
        queue_remove_blocking(&requests, &requested);
        const auto reply = save_note();
        queue_add_blocking(&replies, &reply);
    }
}

void toolbar(bool menu_is_open) {
    header("Notebook", "Draw and save to microSD.");
    button(menu_button, "MENU", teal, paper, Font12);
    if (menu_is_open) button(logout_button, "LOGOUT", warning, paper, Font12);
}

}

int main() {
    System_Init();
    sleep_ms(250);
    LCD_Init(SCAN_DIR_DFT, 1000);
    Touch touch;
    touch.init();
    queue_init(&requests, sizeof(bool), 1);
    queue_init(&replies, sizeof(Reply), 1);
    multicore_launch_core1(storage_worker);

    LCD_Clear(background);
    toolbar(false);
    canvas.clear();
    button(clear_button, "CLEAR", pale, navy);
    button(save_button, "SAVE", teal, paper);
    message("Write or draw in the box.");

    enum { idle, ignored, draw, clear, save, menu, logout };
    int selected = ignored;
    Point last;
    bool menu_is_open = false;
    bool busy = false;
    unsigned last_saved = 0;
    while (true) {
        if (getchar_timeout_us(0) == '?') {
            std::printf("H3 UI APP2 note_ink=%u saving=%u saved=%u app1_valid=%u\n",
                        canvas.ink(), unsigned(busy), last_saved, unsigned(image_available(MNIST_APP_OFFSET)));
        }
        Reply reply;
        if (queue_try_remove(&replies, &reply)) {
            busy = false;
            switch (reply.result) {
            case SaveResult::saved: {
                last_saved = reply.number;
                char text[42];
                std::snprintf(text, sizeof(text), "Saved: H3NOTES/N%04u.PGM", reply.number);
                message(text, teal);
                break;
            }
            case SaveResult::card_error:
                message("Insert a microSD card, then tap SAVE again.", warning);
                break;
            case SaveResult::write_error:
                message("SD write failed. Tap SAVE to retry.", warning);
                break;
            case SaveResult::full:
                message("The H3NOTES folder is full.", warning);
                break;
            }
        }

        const auto sample = touch.sample();
        if (busy) {
            selected = ignored;
        } else if (!sample.down) {
            if (selected == draw) canvas.pen_up();
            if (selected == menu && menu_button.contains(last)) {
                menu_is_open = !menu_is_open;
                toolbar(menu_is_open);
            }
            if (selected == clear && clear_button.contains(last)) {
                canvas.clear();
                message("Write or draw in the box.");
            }
            if (selected == save && save_button.contains(last)) {
                if (canvas.ink() == 0) {
                    message("Draw something before saving.", warning);
                } else {
                    const bool requested = true;
                    busy = true;
                    message("Saving to microSD ...");
                    queue_add_blocking(&requests, &requested);
                }
            }
            if (selected == logout && logout_button.contains(last)) {
                if (image_available(MNIST_APP_OFFSET)) {
                    multicore_reset_core1();
                    stdio_usb_deinit();
                    jump_to_image(MNIST_APP_OFFSET);
                }
                message("Login firmware missing from flash.", warning);
            }
            selected = idle;
        } else if (sample.valid) {
            last = sample.point;
            if (selected == idle) {
                selected = ignored;
                if (menu_button.contains(last)) selected = menu;
                else if (menu_is_open && logout_button.contains(last)) selected = logout;
                else if (clear_button.contains(last)) selected = clear;
                else if (save_button.contains(last)) selected = save;
                else if (notebook.contains(last)) selected = draw;
            }
            if (selected == draw) canvas.paint(last);
        }
        sleep_ms(3);
    }
}
