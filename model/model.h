#ifndef DIGIT_RECOGNITION_MODEL_H_
#define DIGIT_RECOGNITION_MODEL_H_

#include <cstdint>

namespace tflite {
class ErrorReporter;
class Model;
class MicroInterpreter;
}
struct TfLiteTensor;

class DigitModel {
public:
    bool setup();
    bool set_input_image(const uint8_t pixels[28][28]);
    bool get_output_scores(float scores[10]);
    int predict();

private:
    tflite::ErrorReporter* error_reporter_ = nullptr;
    const tflite::Model* model_ = nullptr;
    TfLiteTensor* input_ = nullptr;
    tflite::MicroInterpreter* interpreter_ = nullptr;
    float input_scale_ = 1.0f;
    int input_zero_point_ = 0;
};

#endif
