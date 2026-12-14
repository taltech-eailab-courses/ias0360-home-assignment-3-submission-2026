"""Export the Assignment 2 custom CNN as a quantized Pico model."""
import json
from pathlib import Path
import numpy as np
import tensorflow as tf
from tf_keras.models import load_model

root = Path(__file__).resolve().parent
source = root.parents[1] / "ias0360-home-assignment-2-submission-2026"
model = load_model(source / "results/study/more_epochs/model.h5", compile=False)
(train, _), (test, labels) = tf.keras.datasets.mnist.load_data()
converter = tf.lite.TFLiteConverter.from_keras_model(model)
converter.optimizations = [tf.lite.Optimize.DEFAULT]
converter.representative_dataset = lambda: (
    [train[i:i+1, ..., None].astype(np.float32) / 255] for i in range(512)
)
converter.target_spec.supported_ops = [tf.lite.OpsSet.TFLITE_BUILTINS_INT8]
converter.inference_input_type = tf.uint8
converter.inference_output_type = tf.uint8
blob = converter.convert()
interpreter = tf.lite.Interpreter(model_content=blob)
interpreter.allocate_tensors()
inp = interpreter.get_input_details()[0]
out = interpreter.get_output_details()[0]
scale, zero = inp["quantization"]
correct = 0
for image, label in zip(test, labels):
    sample = np.clip(np.rint(image.astype(np.float32) / (255 * scale)) + zero, 0, 255)
    interpreter.set_tensor(inp["index"], sample[None, ..., None].astype(np.uint8))
    interpreter.invoke()
    correct += int(interpreter.get_tensor(out["index"]).argmax() == label)
(root / "digit_int8.tflite").write_bytes(blob)
lines = [", ".join(f"0x{x:02x}" for x in blob[i:i+12]) for i in range(0, len(blob), 12)]
(root / "lib/model/mnist_model_data.cpp").write_text(
    '#include "mnist_model_data.h"\n\nalignas(16) const unsigned char mnist_model_data[] = {\n  '
    + ",\n  ".join(lines) + "\n};\nconst int mnist_model_data_len = sizeof(mnist_model_data);\n"
)
report = {
    "model_bytes": len(blob), "input_shape": inp["shape"].tolist(),
    "input_quantization": inp["quantization"], "output_shape": out["shape"].tolist(),
    "output_quantization": out["quantization"], "mnist_correct": correct,
    "mnist_attempts": len(labels),
    "operators": sorted({op["op_name"] for op in interpreter._get_ops_details()} - {"DELEGATE"}),
}
(root / "export_metrics.json").write_text(json.dumps(report, indent=2) + "\n")
print(report)
