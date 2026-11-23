#include "digit_log.h"

#include <cstdio>
#include <cstring>

#include "hw_config.h"
#include "sd_card.h"

namespace h3 {
namespace {

constexpr char kHeader[] = "attempt,expected_digit,predicted_digit,correct,inference_us,inference_error\n";
constexpr unsigned kPathSize = 64;
constexpr unsigned kRowSize = 48;

bool write_bytes(FIL& file, const char* bytes, unsigned size) {
    UINT written = 0;
    return f_write(&file, bytes, size, &written) == FR_OK && written == size;
}

bool finish(FIL& file, bool ok) {
    if (ok) ok = f_sync(&file) == FR_OK;
    return f_close(&file) == FR_OK && ok;
}

bool write_file(const char* path, const char* bytes, unsigned size) {
    FIL file;
    if (f_open(&file, path, FA_WRITE | FA_CREATE_ALWAYS) != FR_OK) return false;
    return finish(file, write_bytes(file, bytes, size));
}

bool ensure_directory(const char* path) {
    const FRESULT result = f_mkdir(path);
    if (result == FR_OK) return true;
    if (result != FR_EXIST) return false;
    FILINFO info;
    return f_stat(path, &info) == FR_OK && (info.fattrib & AM_DIR);
}

unsigned format_row(char* row, unsigned capacity, const Attempt& attempt) {
    const unsigned expected = expected_digit(attempt.sample);
    const bool failed = attempt.predicted < 0;
    return std::snprintf(row, capacity, "%u,%u,%d,%u,%lu,%u\n", attempt.sample, expected,
                         attempt.predicted, unsigned(attempt.predicted == int(expected)),
                         static_cast<unsigned long>(attempt.inference_us), unsigned(failed));
}

bool valid_row(const char* row, unsigned size, unsigned sample) {
    unsigned number, label, correct, error;
    unsigned long duration;
    int predicted;
    if (std::sscanf(row, "%u,%u,%d,%u,%lu,%u", &number, &label, &predicted, &correct,
                    &duration, &error) != 6 ||
        number != sample || predicted < -1 || predicted > 9 || duration > UINT32_MAX) return false;
    char canonical[kRowSize];
    return format_row(canonical, sizeof(canonical), {sample, predicted, uint32_t(duration)}) == size &&
           std::memcmp(canonical, row, size) == 0;
}

}

void DigitLog::path(char* dest, unsigned capacity, const char* file) const {
    std::snprintf(dest, capacity, "%s/H3DIGITS/%s/%s", drive_, run_, file);
}

void DigitLog::sample_path(char* dest, unsigned capacity, unsigned sample) const {
    char name[12];
    std::snprintf(name, sizeof(name), "%03u.CSV", sample);
    path(dest, capacity, name);
}

bool DigitLog::read_row(unsigned sample, char* row, unsigned capacity, unsigned& size) {
    char filename[kPathSize];
    sample_path(filename, sizeof(filename), sample);
    FIL file;
    if (f_open(&file, filename, FA_READ) != FR_OK) return false;
    UINT bytes = 0;
    const bool ok = f_read(&file, row, capacity - 1, &bytes) == FR_OK && bytes == f_size(&file);
    const auto close_status = f_close(&file);
    row[bytes] = '\0';
    size = bytes;
    return ok && close_status == FR_OK && valid_row(row, size, sample);
}

bool DigitLog::open() {
    stage_ = "driver";
    if (!sd_init_driver()) {
        std::puts("SD driver init failed");
        return false;
    }
    auto* card = sd_get_by_num(0);
    if (!card) return false;
    drive_ = sd_get_drive_prefix(card);
    if (!drive_) return false;
    stage_ = "mount";
    const auto mount = f_mount(&filesystem_, drive_, 1);
    if (mount != FR_OK) {
        std::printf("SD mount failed: %d\n", int(mount));
        return false;
    }

    stage_ = "mkdir-root";
    char folder[kPathSize];
    std::snprintf(folder, sizeof(folder), "%s/H3DIGITS", drive_);
    if (!ensure_directory(folder)) return false;
    stage_ = "mkdir-run";
    std::snprintf(folder, sizeof(folder), "%s/H3DIGITS/%s", drive_, run_);
    if (!ensure_directory(folder)) return false;
    stage_ = "probe-write";
    char probe[kPathSize];
    path(probe, sizeof(probe), "PROBE.TMP");
    if (!write_file(probe, "H3\n", 3)) return false;
    stage_ = "probe-remove";
    if (f_unlink(probe) != FR_OK) return false;

    stage_ = "restore";
    saved_ = 0;
    for (unsigned sample = 1; sample <= kSamples; ++sample) {
        char filename[kPathSize];
        sample_path(filename, sizeof(filename), sample);
        FILINFO info;
        const auto result = f_stat(filename, &info);
        if (result == FR_NO_FILE) continue;
        char row[kRowSize];
        unsigned size = 0;
        if (result != FR_OK || sample != saved_ + 1 ||
            !read_row(sample, row, sizeof(row), size)) {
            std::printf("Invalid or out-of-order SD record: %s\n", filename);
            return false;
        }
        ++saved_;
    }
    stage_ = "ready";
    return true;
}

bool DigitLog::commit(const Attempt& attempt) {
    stage_ = "save";
    if (attempt.sample != saved_ + 1 || attempt.sample > kSamples ||
        attempt.predicted < -1 || attempt.predicted > 9) return false;
    char filename[kPathSize], temporary[kPathSize], row[kRowSize];
    sample_path(filename, sizeof(filename), attempt.sample);
    path(temporary, sizeof(temporary), "ROW.TMP");
    const unsigned size = format_row(row, sizeof(row), attempt);
    FILINFO info;
    const auto exists = f_stat(filename, &info);
    if (exists == FR_OK) {
        // An earlier attempt may have renamed the file before returning an I/O error.
        char current[kRowSize];
        unsigned current_size = 0;
        if (!read_row(attempt.sample, current, sizeof(current), current_size) ||
            current_size != size || std::memcmp(row, current, size) != 0) return false;
    } else if (exists != FR_NO_FILE || !write_file(temporary, row, size) ||
               f_rename(temporary, filename) != FR_OK) {
        return false;
    }
    ++saved_;
    stage_ = "ready";
    return true;
}

bool DigitLog::export_csv() {
    stage_ = "export";
    if (saved_ != kSamples) return false;
    char filename[kPathSize], temporary[kPathSize];
    path(filename, sizeof(filename), "results.csv");
    path(temporary, sizeof(temporary), "RESULTS.TMP");
    FIL file;
    if (f_open(&file, temporary, FA_WRITE | FA_CREATE_ALWAYS) != FR_OK) return false;
    bool ok = write_bytes(file, kHeader, sizeof(kHeader) - 1);
    for (unsigned sample = 1; ok && sample <= kSamples; ++sample) {
        char row[kRowSize];
        unsigned size = 0;
        ok = read_row(sample, row, sizeof(row), size) && write_bytes(file, row, size);
    }
    if (!finish(file, ok)) return false;
    const auto removed = f_unlink(filename);
    return (removed == FR_OK || removed == FR_NO_FILE) && f_rename(temporary, filename) == FR_OK;
}

}
