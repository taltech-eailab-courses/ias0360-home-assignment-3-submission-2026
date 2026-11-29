#include "tensorflow/lite/micro/tflite_bridge/micro_error_reporter.h"
#include "tensorflow/lite/schema/schema_generated.h"
#include "tensorflow/lite/micro/micro_mutable_op_resolver.h"
#include "tensorflow/lite/micro/micro_interpreter.h"

#include "model.h"
#include "model_settings.h"
#include "gesture_model_data.h"



Model::Model() :
    model(nullptr),
    interpreter(nullptr),
    input(nullptr),
    error_reporter(nullptr)
{
}

Model::~Model()
{
    if (interpreter != NULL) {
        delete interpreter;
        interpreter = NULL;
    }
    if (model != NULL) {
        delete model;
        model = NULL;
    }
    if (input != NULL) {
        delete input;
        input = NULL;
    }
    if (error_reporter != NULL) {
        delete error_reporter;
        error_reporter = NULL;
    }
}

int Model::setup() 
{
  static tflite::MicroErrorReporter micro_error_reporter;
  error_reporter = &micro_error_reporter;

  model = tflite::GetModel(gesture_model_data);
  if (model->version() != TFLITE_SCHEMA_VERSION) {
    TF_LITE_REPORT_ERROR(error_reporter,
                         "Model provided is schema version %d not equal "
                         "to supported version %d.",
                         model->version(), TFLITE_SCHEMA_VERSION);
    return 0;
  }

  // Ops used by the SqueezeNet-style model from HA2
  static tflite::MicroMutableOpResolver<6> micro_op_resolver;
  micro_op_resolver.AddQuantize();
  micro_op_resolver.AddConv2D();
  micro_op_resolver.AddMaxPool2D();
  micro_op_resolver.AddConcatenation();
  micro_op_resolver.AddMean();
  micro_op_resolver.AddSoftmax();
  
  static uint8_t tensor_arena[arena_size];
  // Build an interpreter to run the model with.
  // NOLINTNEXTLINE(runtime-global-variables)
  static tflite::MicroInterpreter static_interpreter(
      model, micro_op_resolver, tensor_arena, arena_size);
  interpreter = &static_interpreter;

  if (interpreter->AllocateTensors() != kTfLiteOk) {
    TF_LITE_REPORT_ERROR(error_reporter, "AllocateTensors() failed");
    return 0;
  }

  // Get information about the memory area to use for the model's input.
  input = interpreter->input(0);

  return 1;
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
  printf("Invocation started\n");
  if (interpreter->Invoke() != kTfLiteOk) {
    TF_LITE_REPORT_ERROR(error_reporter, "Invoke failed");
    return -1;
  }

  printf("Invocation finished\n");

  TfLiteTensor* output = interpreter->output(0);

  int result = 0;
  for (int i = 1; i < CLASS_COUNT; i++) {
    if (output->data.uint8[i] > output->data.uint8[result]) {
      result = i;
    }
  }
  return result;
}