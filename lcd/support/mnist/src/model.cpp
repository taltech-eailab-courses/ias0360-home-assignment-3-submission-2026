#include <algorithm>
#include <cmath>

#include "tensorflow/lite/micro/tflite_bridge/micro_error_reporter.h"
#include "tensorflow/lite/schema/schema_generated.h"
#include "tensorflow/lite/micro/micro_mutable_op_resolver.h"
#include "tensorflow/lite/micro/micro_interpreter.h"

#include "model.h"
#include "model_settings.h"
// TODO 4: Import your model data header (see models/mnist_model_data.cpp --
// its declarations live in mnist_model_data.h).
#include "mnist_model_data.h"


Model::Model() :
    model(nullptr),
    interpreter(nullptr),
    input(nullptr),
    error_reporter(nullptr)
{
}

Model::~Model()
{
    // `interpreter`, `model`, and `input` all point at static storage set up
    // in setup() (see the `static` locals in setup()) -- they are not heap
    // allocated here, so there is nothing for this destructor to free.
}

int Model::setup()
{
  static tflite::MicroErrorReporter micro_error_reporter;
  error_reporter = &micro_error_reporter;

  // TODO 5: Load your model -- pass the array from mnist_model_data.cpp.
  model = tflite::GetModel(mnist_model_data);
  if (model->version() != TFLITE_SCHEMA_VERSION) {
    TF_LITE_REPORT_ERROR(error_reporter,
                         "Model provided is schema version %d not equal "
                         "to supported version %d.",
                         model->version(), TFLITE_SCHEMA_VERSION);
    return 0;
  }

  // TODO 6: Change the op resolver size (the number in <...>) to match the
  // number of distinct ops you register below in TODO 7.
  static tflite::MicroMutableOpResolver<5> micro_op_resolver;

  // TODO 7: Register each op with the resolver
  micro_op_resolver.AddConv2D();
  micro_op_resolver.AddMaxPool2D();
  micro_op_resolver.AddReshape();
  micro_op_resolver.AddFullyConnected();
  micro_op_resolver.AddSoftmax();


  static uint8_t tensor_arena[arena_size];
  // Build an interpreter to run the model with.
  // NOLINTNEXTLINE(runtime-global-variables)
  static tflite::MicroInterpreter static_interpreter(
      model, micro_op_resolver, tensor_arena, arena_size);
  interpreter = &static_interpreter;

  // TODO 8: Allocate tensors (interpreter->AllocateTensors()), check the
  // returned TfLiteStatus, and report+return 0 on failure like the check
  // above does for the schema version.
  TfLiteStatus allocate_status = interpreter->AllocateTensors();
  if (allocate_status != kTfLiteOk) {
    TF_LITE_REPORT_ERROR(error_reporter, "AllocateTensors() failed");
    return 0;
  }


  // Get information about the memory area to use for the model's input.
  input = interpreter->input(0);

  // Cache the input tensor's quantization parameters (baked into the
  // .tflite file by the converter) so set_input_image() below doesn't need
  // them hard-coded.
  input_scale_ = input->params.scale;
  input_zero_point_ = input->params.zero_point;

  return 1;
}

bool Model::set_input_image(const uint8_t* pixels) {
  if (input == nullptr) {
    return false;
  }

  // TODO 11: Normalize [0, 1], quantize to int8, clamp to [-128, 127], and store
  for (int i = 0; i < kMaxImageSize; i++) {
    float normalized = static_cast<float>(pixels[i]) / 255.0f;
    int32_t quantized = static_cast<int32_t>(std::round(normalized / input_scale_)) + input_zero_point_;
    quantized = std::max<int32_t>(-128, std::min<int32_t>(127, quantized));
    input->data.int8[i] = static_cast<int8_t>(quantized);
  }

  return true;
}

bool Model::get_output_scores(float* out_scores, int count) {
  if (interpreter == nullptr) {
    return false;
  }
  TfLiteTensor* output = interpreter->output(0);
  float scale = output->params.scale;
  int zero_point = output->params.zero_point;

  for (int i = 0; i < count; i++) {
    // Dequantize: real_value = (quantized - zero_point) * scale
    out_scores[i] = (static_cast<int>(output->data.int8[i]) - zero_point) * scale;
  }
  return true;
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

int Model::predict()
{
  // TODO 9: Run interpreter->Invoke(). If it doesn't return kTfLiteOk,
  // report an error and return -1.
  if (interpreter->Invoke() != kTfLiteOk) {
    TF_LITE_REPORT_ERROR(error_reporter, "Invoke failed.");
    return -1;
  }

  TfLiteTensor* output = interpreter->output(0);

  int result = 0;
  // TODO 10: Return the index of the output neuron with the highest score.
  int8_t max_score = output->data.int8[0];
  for (int i = 1; i < kCategoryCount; i++) {
    if (output->data.int8[i] > max_score) {
      max_score = output->data.int8[i];
      result = i;
    }
  }

  return result;
}