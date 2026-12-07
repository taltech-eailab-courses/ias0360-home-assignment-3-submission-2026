#ifndef MODEL_SETTINGS_H
#define MODEL_SETTINGS_H

// These settings should match your trained model from HA2
// Generated from submission/ha2/imu/training.py CLASS_NAMES

#define CLASS_COUNT 6  // Number of gesture classes from HA2 training

#define CLASS_LABELS {"negative", "ring", "slope", "wing", "ramp", "triangle"}  // From HA2 model

// Model input dimensions
#define GESTURE_DATA_MAX_LEN 128     // Number of time steps in model input
#define GESTURE_DATA_IMU_AXIS 3      // X, Y, Z axes

// Raw data collection
#define MAX_GESTURE_RAW_DATA_LEN 6000  // Raw window length used in HA2 training (kInputWindowLength)

// IMU sampling rate (Hz)
#define IMU_SAMPLE_RATE 100

// Tensor arena size - adjust based on your model
// Use arena_size_test.cpp to determine the minimum required size
#define TENSOR_ARENA_SIZE (60 * 1024)  // 60 KB - modify as needed

#endif // MODEL_SETTINGS_H
