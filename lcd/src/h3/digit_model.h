#pragma once

#include <cstdint>

namespace h3 {

struct Prediction {
    int digit;
    uint32_t inference_us;
};

bool setup_model();
unsigned arena_used_bytes();
bool prepare_canvas(const uint8_t* ink);
Prediction predict();
Prediction predict_grayscale(const uint8_t* pixels);

}
