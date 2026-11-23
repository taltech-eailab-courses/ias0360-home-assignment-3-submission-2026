#include "model.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "tensorflow/lite/micro/tflite_bridge/micro_error_reporter.h"
#include "tensorflow/lite/micro/micro_interpreter.h"
#include "tensorflow/lite/micro/micro_mutable_op_resolver.h"
#include "tensorflow/lite/schema/schema_generated.h"

extern const unsigned char mnist_model_data[];

namespace {
    constexpr int kImageSize = 28;
    constexpr int kCategoryCount = 10;
    constexpr int kTensorArenaSize = 60 * 1024;
}

bool DigitModel::setup() {
    static tflite::MicroErrorReporter error_reporter;
    error_reporter_ = &error_reporter;

    model_ = tflite::GetModel(mnist_model_data);
    if (model_->version() != TFLITE_SCHEMA_VERSION) {
        TF_LITE_REPORT_ERROR(error_reporter_,
            "Model schema version %d differs from supported version %d.",
            model_->version(), TFLITE_SCHEMA_VERSION);
        return false;
    }

    static tflite::MicroMutableOpResolver<5> resolver;
    resolver.AddConv2D();
    resolver.AddMaxPool2D();
    resolver.AddReshape();
    resolver.AddFullyConnected();
    resolver.AddSoftmax();

    static uint8_t tensor_arena[kTensorArenaSize];
    static tflite::MicroInterpreter interpreter(
        model_, resolver, tensor_arena, kTensorArenaSize);
    interpreter_ = &interpreter;

    if (interpreter_->AllocateTensors() != kTfLiteOk) {
        TF_LITE_REPORT_ERROR(error_reporter_, "AllocateTensors() failed.");
        return false;
    }

    input_ = interpreter_->input(0);
    input_scale_ = input_->params.scale;
    input_zero_point_ = input_->params.zero_point;
    return true;
}

bool DigitModel::set_input_image(const uint8_t pixels[28][28]) {
    if (input_ == nullptr) {
        return false;
    }

    for (int y = 0; y < kImageSize; ++y) {
        for (int x = 0; x < kImageSize; ++x) {
            const int index = y * kImageSize + x;
            const float normalized = pixels[y][x] / 255.0f;
            int quantized = static_cast<int>(std::round(normalized / input_scale_))
                + input_zero_point_;
            quantized = std::max(-128, std::min(127, quantized));
            input_->data.int8[index] = static_cast<int8_t>(quantized);
        }
    }
    return true;
}

int DigitModel::predict() {
    if (interpreter_ == nullptr) {
        return -1;
    }

    if (interpreter_->Invoke() != kTfLiteOk) {
        TF_LITE_REPORT_ERROR(error_reporter_, "Invoke() failed.");
        return -1;
    }

    TfLiteTensor* output = interpreter_->output(0);
    int predicted = -1;
    int8_t highest = -128;

    for (int i = 0; i < kCategoryCount; ++i) {
        if (output->data.int8[i] > highest) {
            highest = output->data.int8[i];
            predicted = i;
        }
    }
    return predicted;
}

bool DigitModel::get_output_scores(float scores[10]) {
    if (interpreter_ == nullptr) {
        return false;
    }

    TfLiteTensor* output = interpreter_->output(0);
    for (int i = 0; i < kCategoryCount; ++i) {
        scores[i] = (static_cast<int>(output->data.int8[i])
            - output->params.zero_point) * output->params.scale;
    }
    return true;
}
