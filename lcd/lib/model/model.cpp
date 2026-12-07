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
    // Pointers reference static instances or flash FlatBuffer data; do not delete.
    interpreter = nullptr;
    model = nullptr;
    input = nullptr;
    error_reporter = nullptr;
}

int Model::setup()
{
    static tflite::MicroErrorReporter micro_error_reporter;
    error_reporter = &micro_error_reporter;

    model = tflite::GetModel(mnist_model_data);
    if (model->version() != TFLITE_SCHEMA_VERSION) {
        TF_LITE_REPORT_ERROR(error_reporter,
                             "Model provided is schema version %d not equal "
                             "to supported version %d.",
                             model->version(), TFLITE_SCHEMA_VERSION);
        return 0;
    }

    // Operations used by baseline_optimized_quantized INT8 MLP:
    // DEQUANTIZE, ELU, FULLY_CONNECTED, PACK, QUANTIZE, RESHAPE, SHAPE, SOFTMAX, STRIDED_SLICE
    static tflite::MicroMutableOpResolver<10> micro_op_resolver;
    micro_op_resolver.AddFullyConnected();
    micro_op_resolver.AddReshape();
    micro_op_resolver.AddSoftmax();
    micro_op_resolver.AddElu();
    micro_op_resolver.AddDequantize();
    micro_op_resolver.AddQuantize();
    micro_op_resolver.AddShape();
    micro_op_resolver.AddPack();
    micro_op_resolver.AddStridedSlice();

    static uint8_t tensor_arena[arena_size];
    static tflite::MicroInterpreter static_interpreter(
        model, micro_op_resolver, tensor_arena, arena_size);
    interpreter = &static_interpreter;

    if (interpreter->AllocateTensors() != kTfLiteOk) {
        TF_LITE_REPORT_ERROR(error_reporter, "AllocateTensors() failed!");
        return 0;
    }

    input = interpreter->input(0);
    if (input == nullptr) {
        TF_LITE_REPORT_ERROR(error_reporter, "Null input tensor!");
        return 0;
    }

    if (input->type == kTfLiteInt8) {
        input_scale_ = input->params.scale;
        input_zero_point_ = input->params.zero_point;
        printf("TFLite Model setup OK (INT8): input bytes=%zu, scale=%f, zero_point=%d, arena_used=%zu\n",
               input->bytes, input_scale_, input_zero_point_, interpreter->arena_used_bytes());
    } else {
        input_scale_ = 1.0f;
        input_zero_point_ = 0;
        printf("TFLite Model setup OK (type=%d): input bytes=%zu, arena_used=%zu\n",
               input->type, input->bytes, interpreter->arena_used_bytes());
    }

    return 1;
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
    return static_cast<int>(input->bytes);
}

bool Model::set_input_image(const uint8_t* pixels)
{
    if (input == nullptr || pixels == nullptr) {
        return false;
    }

    if (input->type == kTfLiteInt8) {
        for (int i = 0; i < kNumInputs; i++) {
            float normalized = static_cast<float>(pixels[i]) / 255.0f;
            int32_t quantized = static_cast<int32_t>(std::round(normalized / input_scale_)) + input_zero_point_;
            if (quantized < -128) quantized = -128;
            if (quantized > 127) quantized = 127;
            input->data.int8[i] = static_cast<int8_t>(quantized);
        }
    } else if (input->type == kTfLiteFloat32) {
        for (int i = 0; i < kNumInputs; i++) {
            input->data.f[i] = static_cast<float>(pixels[i]) / 255.0f;
        }
    } else {
        for (int i = 0; i < kNumInputs; i++) {
            input->data.uint8[i] = pixels[i];
        }
    }
    return true;
}

int Model::predict(float* confidence_out)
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

    int best_digit = 0;
    float best_confidence = 0.0f;

    if (output->type == kTfLiteInt8) {
        int8_t max_score = output->data.int8[0];
        for (int i = 1; i < kCategoryCount; i++) {
            if (output->data.int8[i] > max_score) {
                max_score = output->data.int8[i];
                best_digit = i;
            }
        }
        best_confidence = (static_cast<int>(max_score) - output->params.zero_point) * output->params.scale;
    } else if (output->type == kTfLiteFloat32) {
        float max_score = output->data.f[0];
        for (int i = 1; i < kCategoryCount; i++) {
            if (output->data.f[i] > max_score) {
                max_score = output->data.f[i];
                best_digit = i;
            }
        }
        best_confidence = max_score;
    } else {
        uint8_t max_score = output->data.uint8[0];
        for (int i = 1; i < kCategoryCount; i++) {
            if (output->data.uint8[i] > max_score) {
                max_score = output->data.uint8[i];
                best_digit = i;
            }
        }
        best_confidence = (static_cast<int>(max_score) - output->params.zero_point) * output->params.scale;
    }

    if (best_confidence < 0.0f) best_confidence = 0.0f;
    if (best_confidence > 1.0f) best_confidence = 1.0f;
    if (confidence_out) {
        *confidence_out = best_confidence;
    }

    return best_digit;
}
