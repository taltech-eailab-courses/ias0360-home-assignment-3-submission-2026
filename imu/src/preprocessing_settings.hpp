#ifndef PREPROCESSING_SETTINGS_HPP
#define PREPROCESSING_SETTINGS_HPP
#include <cstdint>
constexpr int kNumAxes = 3;
constexpr int kInputWindowLength = 6000;
constexpr int kTargetLength = 128;
constexpr int kPaddingModeWindow = 100;
constexpr float kCountsPerG = 16384.0f;
constexpr float kAxisMean[kNumAxes] = {-0.000691058347f, -0.06616414338f, 1.002552152f};
constexpr float kAxisStd[kNumAxes] = {0.1571959406f, 0.1810230911f, 0.2399607897f};
constexpr float kInputScale = 0.04521007091f;
constexpr int32_t kInputZeroPoint = 129;
#endif
