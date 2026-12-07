#ifndef TFLITE_INFERENCE_TEST_MODEL_SETTINGS_H_
#define TFLITE_INFERENCE_TEST_MODEL_SETTINGS_H_

constexpr int kNumCols = 28;
constexpr int kNumRows = 28;
constexpr int kNumChannels = 1;

constexpr int kMaxImageSize = kNumCols * kNumRows * kNumChannels;

constexpr int kCategoryCount = 10;
constexpr int image_col_size = 28;
constexpr int image_row_size = 28;
constexpr int kNumInputs = image_col_size * image_row_size;

constexpr int arena_size = 32 * 1024; // 32 KB tensor arena for baseline_optimized_quantized

#endif  // TFLITE_INFERENCE_TEST_MODEL_SETTINGS_H_
