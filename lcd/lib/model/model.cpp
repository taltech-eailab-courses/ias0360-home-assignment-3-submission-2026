#include <cstdio>
#include "model.h"
#include "model_settings.h"
#include "mnist_model_data.h"

Model::Model() = default;
Model::~Model() = default;

int Model::setup() {
    model = tflite::GetModel(mnist_model_data);
    if (model->version() != TFLITE_SCHEMA_VERSION) return 0;

    static tflite::MicroMutableOpResolver<6> resolver;
    if (resolver.AddConv2D() != kTfLiteOk ||
        resolver.AddMaxPool2D() != kTfLiteOk ||
        resolver.AddReshape() != kTfLiteOk ||
        resolver.AddFullyConnected() != kTfLiteOk ||
        resolver.AddSoftmax() != kTfLiteOk ||
        resolver.AddQuantize() != kTfLiteOk) return 0;

    alignas(16) static uint8_t tensor_arena[arena_size];
    static tflite::MicroInterpreter runtime(model, resolver, tensor_arena, arena_size);
    interpreter = &runtime;
    if (runtime.AllocateTensors() != kTfLiteOk) return 0;
    input = runtime.input(0);
    if (!input || input->type != kTfLiteUInt8 || input->bytes != 784) return 0;
    printf("Tensor arena used: %u of %u bytes\n",
           unsigned(runtime.arena_used_bytes()), unsigned(arena_size));
    return 1;
}

uint8_t* Model::input_data() { return input ? input->data.uint8 : nullptr; }
int Model::byte_size() { return input ? input->bytes : 0; }

int Model::predict() {
    if (!interpreter || interpreter->Invoke() != kTfLiteOk) return -1;
    auto* output = interpreter->output(0);
    if (!output || output->type != kTfLiteUInt8 || output->bytes != 10) return -1;
    int best = 0;
    for (int i = 1; i < 10; ++i)
        if (output->data.uint8[i] > output->data.uint8[best]) best = i;
    return best;
}
