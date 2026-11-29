#ifndef PREPROCESSING_SETTINGS_HPP
#define PREPROCESSING_SETTINGS_HPP

#include <cstdint>

// All sample buffers are (ax, ay, az) interleaved per time step, i.e.
// sample t, axis a is at index t * kNumAxes + a. This matches the TFLite
// model's input tensor layout (1, 128, 3, 1).
constexpr int kNumAxes = 3;

// 2 s at 2 kHz. Shorter recordings are padded, longer ones cut.
constexpr int kInputWindowLength = 4000;

// Number of samples per axis fed to the model (downsampled window).
constexpr int kTargetLength = 128;

// Padding value per axis: mode of the last kPaddingModeWindow samples.
constexpr int kPaddingModeWindow = 100;

// Raw sensor counts -> g (+-2 g range).
constexpr float kCountsPerG = 16384.0f;

// Eval board axes -> training data axes ('y', '-x', 'z'):
// model axis i = kAxisSign[i] * recorded axis kAxisSource[i].
constexpr int kAxisSource[kNumAxes] = {1, 0, 2};
constexpr int32_t kAxisSign[kNumAxes] = {1, -1, 1};

// Per-axis normalization (g - mean) / std from the HA2 training set.
constexpr float kAxisMean[kNumAxes] = {-0.0817139f, -0.00862661097f, 0.973067224f};
constexpr float kAxisStd[kNumAxes] = {0.242934525f, 0.261388332f, 0.409520507f};

// Input quantization of gesture_model_data (SqueezeNet-style model).
constexpr float kInputScale = 0.051269326359033585f;
constexpr int32_t kInputZeroPoint = 154;

#endif // PREPROCESSING_SETTINGS_HPP
