#ifndef MODEL_H_
#define MODEL_H_

#include <cstdint>

#include "tensorflow/lite/micro/micro_interpreter.h"
#include "tensorflow/lite/micro/micro_mutable_op_resolver.h"
#include "tensorflow/lite/micro/tflite_bridge/micro_error_reporter.h"
#include "tensorflow/lite/schema/schema_generated.h"

class Model {
 public:
  Model();
  virtual ~Model();

  int setup();
  int predict();
  bool set_input_image(const uint8_t* pixels);
  bool get_output_scores(float* out_scores, int count);
  size_t arena_used_bytes() const;

  const tflite::Model* model = nullptr;
  TfLiteTensor* input = nullptr;
  tflite::MicroInterpreter* interpreter = nullptr;
  tflite::ErrorReporter* error_reporter = nullptr;

 private:
  float input_scale_ = 1.0f;
  int input_zero_point_ = 0;
};

#endif  // MODEL_H_
