#ifndef TFLITE_INFERENCE_TEST_MODEL_SETTINGS_H_
#define TFLITE_INFERENCE_TEST_MODEL_SETTINGS_H_

constexpr int kNumCols = 28;
constexpr int kNumRows = 28;
constexpr int kNumChannels = 1;
constexpr int kMaxImageSize = kNumCols * kNumRows * kNumChannels;
constexpr int kCategoryCount = 10;
constexpr int image_col_size = kNumCols;
constexpr int image_row_size = kNumRows;
constexpr int arena_size = 64 * 1024;
#endif  // TFLITE_INFERENCE_TEST_MODEL_SETTINGS_H_
