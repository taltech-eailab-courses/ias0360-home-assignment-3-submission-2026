#pragma once
#include <cstdint>

// Matches H2/ml/prepare_data.py. Input values are 1 for ink and 0 for background.
// Output is a 28 × 28 image with light ink on a dark background, normalized to its peak.
bool preprocess_digit(const uint8_t* ink, float* output);
