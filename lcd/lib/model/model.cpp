#include "tensorflow/lite/micro/tflite_bridge/micro_error_reporter.h"
#include "tensorflow/lite/schema/schema_generated.h"
#include "tensorflow/lite/micro/micro_mutable_op_resolver.h"
#include "tensorflow/lite/micro/micro_interpreter.h"

#include "model.h"
#include "model_settings.h"
#include "mnist_model_data.h"


Model::Model() :
    model(nullptr),
    interpreter(nullptr),
    input(nullptr),
    error_reporter(nullptr)
{
}

Model::~Model() = default;

int Model::setup() 
{
  static tflite::MicroErrorReporter micro_error_reporter;
  error_reporter = &micro_error_reporter;

  model = tflite::GetModel(mnist_model_data);
  if (model == nullptr || model->version() != TFLITE_SCHEMA_VERSION) {
    if (model == nullptr) {
      TF_LITE_REPORT_ERROR(error_reporter, "Could not read the MNIST model.");
      return 0;
    }
    TF_LITE_REPORT_ERROR(error_reporter,
                         "Model provided is schema version %d not equal "
                         "to supported version %d.",
                         model->version(), TFLITE_SCHEMA_VERSION);
    return 0;
  }

  static tflite::MicroMutableOpResolver<5> micro_op_resolver;
  if (micro_op_resolver.AddConv2D() != kTfLiteOk ||
      micro_op_resolver.AddMaxPool2D() != kTfLiteOk ||
      micro_op_resolver.AddReshape() != kTfLiteOk ||
      micro_op_resolver.AddFullyConnected() != kTfLiteOk ||
      micro_op_resolver.AddSoftmax() != kTfLiteOk) {
    TF_LITE_REPORT_ERROR(error_reporter, "Failed to register model operations.");
    return 0;
  }

  alignas(16) static uint8_t tensor_arena[arena_size];
  static tflite::MicroInterpreter static_interpreter(
      model, micro_op_resolver, tensor_arena, arena_size);
  interpreter = &static_interpreter;

  if (interpreter->AllocateTensors() != kTfLiteOk) {
    TF_LITE_REPORT_ERROR(error_reporter, "Failed to allocate model tensors.");
    return 0;
  }

  input = interpreter->input(0);
  const TfLiteTensor* output = interpreter->output(0);
  if (input == nullptr || output == nullptr ||
      input->type != kTfLiteInt8 || input->bytes != kMaxImageSize ||
      output->type != kTfLiteInt8 || output->dims == nullptr ||
      output->dims->size < 1 ||
      output->dims->data[output->dims->size - 1] != kCategoryCount) {
    TF_LITE_REPORT_ERROR(error_reporter, "Unexpected MNIST model tensor shape or type.");
    return 0;
  }

  return 1;
}

int8_t* Model::input_data() {
  if (input == nullptr) {
    return nullptr;
  }
  return input->data.int8;
}

int Model::byte_size() {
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
    TF_LITE_REPORT_ERROR(error_reporter, "Model inference failed.");
    return -1;
  }

  TfLiteTensor* output = interpreter->output(0);
  if (output == nullptr || output->type != kTfLiteInt8 ||
      output->dims == nullptr || output->dims->size < 1 ||
      output->dims->data[output->dims->size - 1] != kCategoryCount) {
    TF_LITE_REPORT_ERROR(error_reporter, "Unexpected model output tensor.");
    return -1;
  }

  int best_index = 0;
  for (int i = 1; i < kCategoryCount; ++i) {
    if (output->data.int8[i] > output->data.int8[best_index]) {
      best_index = i;
    }
  }
  return best_index;
}