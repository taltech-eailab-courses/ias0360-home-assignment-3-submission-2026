#ifndef TFLITE_INFERENCE_TEST_MODEL_SETTINGS_H_
#define TFLITE_INFERENCE_TEST_MODEL_SETTINGS_H_

constexpr int kNumCols = 28;
constexpr int kNumRows = 28;
constexpr int kNumChannels = 1;

constexpr int image_col_size = 28;
constexpr int image_row_size = 28;
constexpr int kMaxImageSize = image_row_size * image_col_size * kNumChannels;

constexpr int kCategoryCount = 10;

// MobileNetV2-Micro int8 uses 43,900 B (42.87 KB) of tensor arena; 44 KB provides aligned headroom.
constexpr int arena_size = 44 * 1024;

#endif  // TFLITE_INFERENCE_TEST_MODEL_SETTINGS_H_
