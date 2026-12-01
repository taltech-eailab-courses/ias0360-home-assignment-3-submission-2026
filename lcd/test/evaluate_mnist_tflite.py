#!/usr/bin/env python3
"""Evaluate the deployed int8 MNIST TFLite model on the MNIST test split."""

import argparse
from pathlib import Path

import numpy as np
import tensorflow as tf


DEFAULT_MODEL = (
    Path(__file__).resolve().parents[1]
    / "support"
    / "mnist"
    / "model.tflite"
)


def main() -> int:
    parser = argparse.ArgumentParser(
        description="Measure MNIST test accuracy for the deployed TFLite model."
    )
    parser.add_argument(
        "model",
        nargs="?",
        type=Path,
        default=DEFAULT_MODEL,
        help=f"TFLite model path (default: {DEFAULT_MODEL})",
    )
    args = parser.parse_args()

    if not args.model.is_file():
        parser.error(f"model file does not exist: {args.model}")

    (_, _), (images, labels) = tf.keras.datasets.mnist.load_data()
    images = images.astype(np.float32) / 255.0

    interpreter = tf.lite.Interpreter(model_path=str(args.model))
    interpreter.allocate_tensors()
    input_tensor = interpreter.get_input_details()[0]
    output_tensor = interpreter.get_output_details()[0]

    input_shape = tuple(int(dimension) for dimension in input_tensor["shape"])
    if input_shape != (1, 28, 28, 1):
        parser.error(f"expected model input shape (1, 28, 28, 1), got {input_shape}")

    input_dtype = input_tensor["dtype"]
    input_scale, input_zero_point = input_tensor["quantization"]
    if input_dtype in (np.int8, np.uint8):
        if input_scale <= 0:
            parser.error("quantized model input has an invalid scale")
        input_limits = np.iinfo(input_dtype)
    elif input_dtype == np.float32:
        input_limits = None
    else:
        parser.error(f"unsupported model input dtype: {input_dtype}")

    class_total = np.zeros(10, dtype=np.int64)
    class_correct = np.zeros(10, dtype=np.int64)
    correct = 0

    for image, label in zip(images, labels):
        model_input = image[None, :, :, None]
        if input_limits is not None:
            model_input = np.rint(
                model_input / input_scale + input_zero_point
            )
            model_input = np.clip(
                model_input, input_limits.min, input_limits.max
            ).astype(input_dtype)

        interpreter.set_tensor(input_tensor["index"], model_input)
        interpreter.invoke()
        prediction = int(
            np.argmax(interpreter.get_tensor(output_tensor["index"]))
        )
        actual = int(label)
        class_total[actual] += 1
        if prediction == actual:
            correct += 1
            class_correct[actual] += 1

    print(f"Model: {args.model}")
    print(f"Input: {input_shape}, {input_dtype.__name__}")
    if input_limits is not None:
        print(
            "Input quantization: "
            f"scale={input_scale:.10g}, zero_point={input_zero_point}"
        )
    print(f"MNIST test accuracy: {correct}/{len(labels)} ({100 * correct / len(labels):.2f}%)")
    print("\nPer-class accuracy:")
    print("Digit  Correct/Total  Accuracy")
    for digit in range(10):
        count = int(class_total[digit])
        class_hits = int(class_correct[digit])
        print(
            f"{digit:>5}  {class_hits:>3}/{count:<3}         "
            f"{100 * class_hits / count:>5.1f}%"
        )

    return 0


if __name__ == "__main__":
    raise SystemExit(main())
