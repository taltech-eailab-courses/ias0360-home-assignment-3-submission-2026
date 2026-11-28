#include <algorithm>
#include <cmath>
#include <cstdio>

#include "tensorflow/lite/micro/tflite_bridge/micro_error_reporter.h"
#include "tensorflow/lite/schema/schema_generated.h"
#include "tensorflow/lite/micro/micro_mutable_op_resolver.h"
#include "tensorflow/lite/micro/micro_interpreter.h"

#include "model.h"
#include "model_settings.h"
#include "mnist_model_data.h"

Model::Model() :
    model(nullptr),
    input(nullptr),
    interpreter(nullptr),
    error_reporter(nullptr)
{
}

Model::~Model()
{
    // Pointers refer to static objects allocated in setup(); nothing to heap-free.
}

int Model::setup()
{
    static tflite::MicroErrorReporter micro_error_reporter;
    error_reporter = &micro_error_reporter;

    model = tflite::GetModel(mnist_model_data);
    if (model->version() != TFLITE_SCHEMA_VERSION) {
        TF_LITE_REPORT_ERROR(error_reporter,
                             "Model schema version %d != supported %d.",
                             model->version(), TFLITE_SCHEMA_VERSION);
        return 0;
    }

    // Operations required by HA2 MobileNetV2-Micro (int8 PTQ, per-tensor Dense quantization)
    static tflite::MicroMutableOpResolver<7> micro_op_resolver;
    static bool resolver_initialized = false;
    if (!resolver_initialized) {
        micro_op_resolver.AddAdd();
        micro_op_resolver.AddConv2D();
        micro_op_resolver.AddDepthwiseConv2D();
        micro_op_resolver.AddMaxPool2D();
        micro_op_resolver.AddReshape();
        micro_op_resolver.AddFullyConnected();
        micro_op_resolver.AddSoftmax();
        resolver_initialized = true;
    }

    alignas(16) static uint8_t tensor_arena[arena_size];
    static tflite::MicroInterpreter static_interpreter(
        model, micro_op_resolver, tensor_arena, arena_size);
    interpreter = &static_interpreter;

    if (interpreter->AllocateTensors() != kTfLiteOk) {
        TF_LITE_REPORT_ERROR(error_reporter, "AllocateTensors() failed");
        return 0;
    }

    input = interpreter->input(0);
    if (input == nullptr) {
        return 0;
    }

    input_scale_ = input->params.scale;
    input_zero_point_ = input->params.zero_point;
    return 1;
}

bool Model::set_input_image(const uint8_t* pixels)
{
    if (input == nullptr || pixels == nullptr) {
        return false;
    }
    if (input->type == kTfLiteInt8) {
        for (int i = 0; i < kMaxImageSize; i++) {
            float normalized = pixels[i] / 255.0f;
            int quantized = static_cast<int>(std::lround(normalized / input_scale_)) + input_zero_point_;
            input->data.int8[i] = static_cast<int8_t>(std::clamp(quantized, -128, 127));
        }
    } else {
        for (int i = 0; i < kMaxImageSize; i++) {
            input->data.uint8[i] = pixels[i];
        }
    }
    return true;
}

bool Model::get_output_scores(float* out_scores, int count)
{
    if (interpreter == nullptr || out_scores == nullptr) {
        return false;
    }
    TfLiteTensor* output = interpreter->output(0);
    if (output == nullptr) {
        return false;
    }
    float scale = output->params.scale;
    int zero_point = output->params.zero_point;
    int n = std::min(count, kCategoryCount);
    for (int i = 0; i < n; i++) {
        if (output->type == kTfLiteInt8) {
            out_scores[i] = (static_cast<int>(output->data.int8[i]) - zero_point) * scale;
        } else {
            out_scores[i] = (static_cast<int>(output->data.uint8[i]) - zero_point) * scale;
        }
    }
    return true;
}

uint8_t* Model::input_data()
{
    if (input == nullptr) {
        return nullptr;
    }
    return input->data.uint8;
}

int Model::byte_size()
{
    if (input == nullptr) {
        return 0;
    }
    return input->bytes;
}

int Model::predict()
{
    if (interpreter == nullptr) {
        return -1;
    }
    if (interpreter->Invoke() != kTfLiteOk) {
        TF_LITE_REPORT_ERROR(error_reporter, "Invoke() failed");
        return -1;
    }

    TfLiteTensor* output = interpreter->output(0);
    if (output == nullptr) {
        return -1;
    }

    int result = 0;
    if (output->type == kTfLiteInt8) {
        for (int i = 1; i < kCategoryCount; i++) {
            if (output->data.int8[i] > output->data.int8[result]) {
                result = i;
            }
        }
    } else {
        for (int i = 1; i < kCategoryCount; i++) {
            if (output->data.uint8[i] > output->data.uint8[result]) {
                result = i;
            }
        }
    }
    return result;
}
