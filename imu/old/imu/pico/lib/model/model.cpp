#include <new>

#include "tensorflow/lite/micro/tflite_bridge/micro_error_reporter.h"
#include "tensorflow/lite/schema/schema_generated.h"
#include "tensorflow/lite/micro/micro_mutable_op_resolver.h"
#include "tensorflow/lite/micro/micro_interpreter.h"

#include "model.h"
#include "model_settings.h"
#include "gesture_model_data.h"

namespace {

tflite::MicroMutableOpResolver<10> micro_op_resolver;
alignas(16) uint8_t tensor_arena[TENSOR_ARENA_SIZE];
alignas(tflite::MicroInterpreter) uint8_t interpreter_storage[sizeof(tflite::MicroInterpreter)];
bool resolver_initialized = false;
bool interpreter_initialized = false;

}


Model::Model() :
    model(nullptr),
    interpreter(nullptr),
    input(nullptr),
    error_reporter(nullptr)
{
}

Model::~Model()
{
  reset();
}

int Model::setup() 
{
  return setup(gesture_model_data);
}

int Model::setup(const uint8_t* model_data)
{
  reset();
  if (model_data == nullptr) {
    return 0;
  }

  static tflite::MicroErrorReporter micro_error_reporter;
  error_reporter = &micro_error_reporter;

  model = tflite::GetModel(model_data);
  if (model->version() != TFLITE_SCHEMA_VERSION) {
    TF_LITE_REPORT_ERROR(error_reporter,
                         "Model provided is schema version %d not equal "
                         "to supported version %d.",
                         model->version(), TFLITE_SCHEMA_VERSION);
    return 0;
  }

  if (!resolver_initialized) {
    if (micro_op_resolver.AddConv2D() != kTfLiteOk
        || micro_op_resolver.AddDepthwiseConv2D() != kTfLiteOk
        || micro_op_resolver.AddMaxPool2D() != kTfLiteOk
        || micro_op_resolver.AddReshape() != kTfLiteOk
        || micro_op_resolver.AddFullyConnected() != kTfLiteOk
        || micro_op_resolver.AddSoftmax() != kTfLiteOk
        || micro_op_resolver.AddQuantize() != kTfLiteOk
        || micro_op_resolver.AddDequantize() != kTfLiteOk
        || micro_op_resolver.AddStridedSlice() != kTfLiteOk
        || micro_op_resolver.AddUnidirectionalSequenceLSTM() != kTfLiteOk) {
      TF_LITE_REPORT_ERROR(error_reporter, "Failed to register model operators.");
      return 0;
    }
    resolver_initialized = true;
  }

  // Build an interpreter to run the model with.
  // NOLINTNEXTLINE(runtime-global-variables)
  interpreter = new (interpreter_storage) tflite::MicroInterpreter(
      model, micro_op_resolver, tensor_arena, TENSOR_ARENA_SIZE);
  interpreter_initialized = true;

  if (interpreter->AllocateTensors() != kTfLiteOk) {
    TF_LITE_REPORT_ERROR(error_reporter, "AllocateTensors() failed.");
    return 0;
  }

  // Get information about the memory area to use for the model's input.
  input = interpreter->input(0);
  if (input == nullptr || input->type != kTfLiteUInt8
      || input->bytes != GESTURE_DATA_MAX_LEN * GESTURE_DATA_IMU_AXIS) {
    TF_LITE_REPORT_ERROR(error_reporter, "Unexpected gesture model input tensor.");
    return 0;
  }

  const TfLiteTensor* output = interpreter->output(0);
  if (output == nullptr || output->type != kTfLiteUInt8
      || output->dims->data[output->dims->size - 1] != CLASS_COUNT) {
    TF_LITE_REPORT_ERROR(error_reporter, "Unexpected gesture model output tensor.");
    return 0;
  }

  return 1;
}

void Model::reset()
{
  if (interpreter_initialized && interpreter != nullptr) {
    interpreter->~MicroInterpreter();
    interpreter_initialized = false;
  }
  model = nullptr;
  input = nullptr;
  interpreter = nullptr;
  error_reporter = nullptr;
}

uint8_t* Model::input_data() {
  if (input == nullptr) {
    return nullptr;
  }
  return input->data.uint8;
}

int Model::byte_size() {
  if (input == nullptr) {
    return 0;
  }
  return input->bytes;
}

const TfLiteTensor* Model::output_tensor() {
  if (interpreter == nullptr) {
    return nullptr;
  }
  return interpreter->output(0);
}

int Model::predict()
{
  if (interpreter == nullptr || interpreter->Invoke() != kTfLiteOk) {
    TF_LITE_REPORT_ERROR(error_reporter, "Invoke() failed.");
    return -1;
  }

  TfLiteTensor* output = interpreter->output(0);
  if (output == nullptr || output->type != kTfLiteUInt8) {
    return -1;
  }

  int result = 0;
  for (int i = 1; i < CLASS_COUNT; ++i) {
    if (output->data.uint8[i] > output->data.uint8[result]) {
      result = i;
    }
  }
  return result;
}