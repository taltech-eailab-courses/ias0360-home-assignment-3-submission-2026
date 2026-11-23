#include "digit_model.h"

#include <algorithm>
#include <cmath>

#include "dense_per_channel.h"
#include "model_data.h"
#include "preprocess.h"
#include "pico/time.h"
#include "tensorflow/lite/micro/micro_interpreter.h"
#include "tensorflow/lite/micro/micro_mutable_op_resolver.h"
#include "tensorflow/lite/schema/schema_generated.h"

namespace h3 {
namespace {

constexpr int kPixels = 28 * 28;
constexpr int kDigitClasses = 10;
static_assert(sizeof(kDigitModel) == 10608, "Expected the selected H2 model");
alignas(16) uint8_t arena[24 * 1024];
float image[kPixels];
tflite::MicroInterpreter* interpreter;
TfLiteTensor* input;
TfLiteTensor* output;

}

bool setup_model() {
    const auto* model = tflite::GetModel(kDigitModel);
    if (model->version() != TFLITE_SCHEMA_VERSION) return false;
    static tflite::MicroMutableOpResolver<8> ops;
    if (ops.AddConv2D() != kTfLiteOk || ops.AddMaxPool2D() != kTfLiteOk ||
        ops.AddShape() != kTfLiteOk || ops.AddStridedSlice() != kTfLiteOk ||
        ops.AddPack() != kTfLiteOk || ops.AddReshape() != kTfLiteOk ||
        ops.AddFullyConnected(RegisterDensePerChannel()) != kTfLiteOk ||
        ops.AddSoftmax() != kTfLiteOk) return false;
    static tflite::MicroInterpreter runtime(model, ops, arena, sizeof(arena));
    interpreter = &runtime;
    if (interpreter->AllocateTensors() != kTfLiteOk) return false;
    input = interpreter->input(0);
    output = interpreter->output(0);
    return input->type == kTfLiteInt8 && input->bytes == kPixels && input->params.scale > 0 &&
           output->type == kTfLiteInt8 && output->bytes == kDigitClasses;
}

unsigned arena_used_bytes() {
    return unsigned(interpreter->arena_used_bytes());
}

bool prepare_canvas(const uint8_t* ink) {
    return preprocess_digit(ink, image);
}

Prediction predict() {
    for (int i = 0; i < kPixels; ++i) {
        const int q = int(std::round(image[i] / input->params.scale)) + input->params.zero_point;
        input->data.int8[i] = int8_t(std::clamp(q, -128, 127));
    }
    const uint64_t start = time_us_64();
    const TfLiteStatus status = interpreter->Invoke();
    const uint32_t elapsed = uint32_t(time_us_64() - start);
    if (status != kTfLiteOk) return {-1, elapsed};
    const auto* scores = output->data.int8;
    return {int(std::max_element(scores, scores + kDigitClasses) - scores), elapsed};
}

Prediction predict_grayscale(const uint8_t* pixels) {
    for (int i = 0; i < kPixels; ++i) image[i] = float(pixels[i]) / 255;
    return predict();
}

}
