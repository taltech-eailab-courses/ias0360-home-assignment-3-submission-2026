#include <algorithm>
#include <cmath>
#include <cstdio>

#include "model.h"
#include "model_settings.h"
#include "mnist_model_data.h"

Model::Model() = default;
Model::~Model() = default;

int Model::setup() {
  static tflite::MicroErrorReporter reporter;
  error_reporter = &reporter;
  model = tflite::GetModel(mnist_model_data);
  if (model->version() != TFLITE_SCHEMA_VERSION) {
    TF_LITE_REPORT_ERROR(error_reporter, "Unsupported model schema");
    return 0;
  }

  // register the five distinct operations in the exported cnn
  static tflite::MicroMutableOpResolver<5> resolver;
  if (resolver.AddConv2D() != kTfLiteOk ||
      resolver.AddMaxPool2D() != kTfLiteOk ||
      resolver.AddReshape() != kTfLiteOk ||
      resolver.AddFullyConnected() != kTfLiteOk ||
      resolver.AddSoftmax() != kTfLiteOk) {
    TF_LITE_REPORT_ERROR(error_reporter, "Failed to register model operations");
    return 0;
  }

  // keep the arena aligned for tflite micro
  alignas(16) static uint8_t tensor_arena[arena_size];
  static tflite::MicroInterpreter runner(model, resolver, tensor_arena, arena_size);
  interpreter = &runner;
  if (interpreter->AllocateTensors() != kTfLiteOk) {
    TF_LITE_REPORT_ERROR(error_reporter, "AllocateTensors failed; check arena size");
    return 0;
  }
  input = interpreter->input(0);
  TfLiteTensor* output = interpreter->output(0);
  if (input->type != kTfLiteInt8 || output->type != kTfLiteInt8 ||
      input->bytes != kMaxImageSize || output->bytes != kCategoryCount ||
      input->params.scale <= 0 || output->params.scale <= 0) {
    TF_LITE_REPORT_ERROR(error_reporter, "Unexpected model tensor format");
    return 0;
  }
  input_scale_ = input->params.scale;
  input_zero_point_ = input->params.zero_point;
  return 1;
}

bool Model::set_input_image(const uint8_t* pixels) {
  if (input == nullptr || pixels == nullptr || input_scale_ <= 0) return false;
  // match training normalization before quantizing each pixel
  for (int i = 0; i < kMaxImageSize; ++i) {
    const float normalized = pixels[i] / 255.0f;
    int quantized = static_cast<int>(std::round(normalized / input_scale_)) + input_zero_point_;
    quantized = std::max(-128, std::min(127, quantized));
    input->data.int8[i] = static_cast<int8_t>(quantized);
  }
  return true;
}

bool Model::get_output_scores(float* out_scores, int count) {
  if (interpreter == nullptr || out_scores == nullptr || count < 1 || count > kCategoryCount)
    return false;
  TfLiteTensor* output = interpreter->output(0);
  // convert integer scores back to probability values
  for (int i = 0; i < count; ++i)
    out_scores[i] = (static_cast<int>(output->data.int8[i]) - output->params.zero_point)
                    * output->params.scale;
  return true;
}

uint8_t* Model::input_data() {
  return input == nullptr ? nullptr : input->data.uint8;
}

int Model::byte_size() {
  return input == nullptr ? 0 : input->bytes;
}

int Model::predict() {
  if (interpreter == nullptr || interpreter->Invoke() != kTfLiteOk) {
    TF_LITE_REPORT_ERROR(error_reporter, "Inference failed");
    return -1;
  }
  // integer argmax gives the same class as dequantized scores
  const int8_t* scores = interpreter->output(0)->data.int8;
  return static_cast<int>(std::max_element(scores, scores + kCategoryCount) - scores);
}
