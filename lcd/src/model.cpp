#include "model.h"

#include <cmath>
#include <cstdio>

#include "mnist_model_data.h"
#include "model_settings.h"

Model::Model()
    : model(nullptr),
      input(nullptr),
      interpreter(nullptr),
      error_reporter(nullptr) {}

Model::~Model() {}

int Model::setup() {
  static tflite::MicroErrorReporter micro_error_reporter;
  error_reporter = &micro_error_reporter;

  model = tflite::GetModel(mnist_model_data);
  if (model->version() != TFLITE_SCHEMA_VERSION) {
    TF_LITE_REPORT_ERROR(error_reporter,
                         "Model schema version %d does not match supported %d.",
                         model->version(), TFLITE_SCHEMA_VERSION);
    return 0;
  }

  // 6 operators used by HW2 exp10_pruned_int8.tflite (1-channel Conv2d lowers to DepthwiseConv2D)
  static tflite::MicroMutableOpResolver<6> micro_op_resolver;
  micro_op_resolver.AddReshape();
  micro_op_resolver.AddDepthwiseConv2D();
  micro_op_resolver.AddMaxPool2D();
  micro_op_resolver.AddConv2D();
  micro_op_resolver.AddTranspose();
  micro_op_resolver.AddFullyConnected();

  alignas(16) static uint8_t tensor_arena[arena_size];
  static tflite::MicroInterpreter static_interpreter(
      model, micro_op_resolver, tensor_arena, arena_size);
  interpreter = &static_interpreter;

  if (interpreter->AllocateTensors() != kTfLiteOk) {
    TF_LITE_REPORT_ERROR(error_reporter, "AllocateTensors() failed.");
    return 0;
  }

  input = interpreter->input(0);
  if (input == nullptr || input->bytes < kMaxImageSize) {
    TF_LITE_REPORT_ERROR(error_reporter, "Unexpected input tensor size.");
    return 0;
  }

  input_scale_ = input->params.scale;
  input_zero_point_ = input->params.zero_point;

  return 1;
}

bool Model::set_input_image(const uint8_t* pixels) {
  if (input == nullptr || pixels == nullptr) {
    return false;
  }

  uint8_t max_val = 0;
  for (int i = 0; i < kMaxImageSize; ++i) {
    if (pixels[i] > max_val) {
      max_val = pixels[i];
    }
  }

  // Peak-normalize to [0, 1] so thin stylus strokes match HW2/MNIST scale
  const float inv_denom =
      (max_val > 0) ? (1.0f / static_cast<float>(max_val)) : 0.0f;

  for (int i = 0; i < kMaxImageSize; ++i) {
    const float normalized = static_cast<float>(pixels[i]) * inv_denom;
    int32_t quantized =
        static_cast<int32_t>(std::lroundf(normalized / input_scale_)) +
        input_zero_point_;
    if (quantized < -128) quantized = -128;
    if (quantized > 127) quantized = 127;
    input->data.int8[i] = static_cast<int8_t>(quantized);
  }

  return true;
}

bool Model::get_output_scores(float* out_scores, int count) {
  if (interpreter == nullptr || out_scores == nullptr) {
    return false;
  }

  TfLiteTensor* output = interpreter->output(0);
  const float scale = output->params.scale;
  const int zero_point = output->params.zero_point;

  for (int i = 0; i < count; ++i) {
    out_scores[i] =
        (static_cast<int>(output->data.int8[i]) - zero_point) * scale;
  }
  return true;
}

size_t Model::arena_used_bytes() const {
  if (interpreter == nullptr) {
    return 0;
  }
  return interpreter->arena_used_bytes();
}

int Model::predict() {
  if (interpreter == nullptr) {
    return -1;
  }

  if (interpreter->Invoke() != kTfLiteOk) {
    TF_LITE_REPORT_ERROR(error_reporter, "Invoke() failed.");
    return -1;
  }

  TfLiteTensor* output = interpreter->output(0);
  int best_idx = 0;
  int8_t best_val = output->data.int8[0];

  for (int i = 1; i < kCategoryCount; ++i) {
    if (output->data.int8[i] > best_val) {
      best_val = output->data.int8[i];
      best_idx = i;
    }
  }

  return best_idx;
}
