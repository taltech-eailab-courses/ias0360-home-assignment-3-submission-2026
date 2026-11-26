#ifndef MNIST_PREPROCESSING_H
#define MNIST_PREPROCESSING_H

#include <cstddef>
#include <cstdint>

inline bool quantize_mnist_image(const uint8_t* pixels, size_t pixel_count,
                                 int8_t* output, size_t output_count,
                                 float scale, int32_t zero_point)
{
    if (pixels == nullptr || output == nullptr ||
        pixel_count != output_count || scale <= 0.0f) {
        return false;
    }

    for (size_t i = 0; i < pixel_count; ++i) {
        const float normalized = static_cast<float>(pixels[i]) / 255.0f;
        int quantized = static_cast<int>(normalized / scale + 0.5f) + zero_point;
        if (quantized < -128) quantized = -128;
        if (quantized > 127) quantized = 127;
        output[i] = static_cast<int8_t>(quantized);
    }
    return true;
}

#endif
