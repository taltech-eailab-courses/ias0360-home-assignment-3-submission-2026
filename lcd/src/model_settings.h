#ifndef MODEL_SETTINGS_H_
#define MODEL_SETTINGS_H_

constexpr int image_row_size = 28;
constexpr int image_col_size = 28;
constexpr int kNumChannels = 1;
constexpr int kMaxImageSize = image_row_size * image_col_size * kNumChannels;
constexpr int kCategoryCount = 10;

// Tightened tensor arena size: measured ARENA_USED = 5,220 B on RP2040 (+2,972 B margin).
constexpr int arena_size = 8 * 1024;

#endif  // MODEL_SETTINGS_H_
