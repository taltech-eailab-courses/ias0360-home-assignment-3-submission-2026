#pragma once

#include <atomic>
#include <cstdint>

#include "ff.h"

namespace h3 {

constexpr unsigned kSamples = 100;
constexpr unsigned kMinimumInk = 20;
constexpr uint64_t kAutosaveUs = 2000000;
constexpr unsigned expected_digit(unsigned sample) { return (sample - 1) % 10; }

constexpr bool should_submit(unsigned ink, bool touching, bool manual,
                             uint64_t last_activity, uint64_t now) {
    return ink >= kMinimumInk && !touching &&
           (manual || now - last_activity >= kAutosaveUs);
}

struct Attempt {
    unsigned sample = 0;
    int predicted = -1;
    uint32_t inference_us = 0;
};

class DigitLog {
public:
    explicit DigitLog(const char* run) : run_(run) {}

    bool open();
    const char* stage() const { return stage_.load(); }
    unsigned saved() const { return saved_; }
    bool commit(const Attempt& attempt);
    bool export_csv();

private:
    bool read_row(unsigned sample, char* row, unsigned capacity, unsigned& size);
    void path(char* dest, unsigned capacity, const char* file) const;
    void sample_path(char* dest, unsigned capacity, unsigned sample) const;

    std::atomic<const char*> stage_{"idle"};
    FATFS filesystem_{};
    const char* run_;
    const char* drive_ = nullptr;
    unsigned saved_ = 0;
};

}
