"""Evaluate the deployed TFLite INT8 model on the MNIST test split."""
import argparse
import hashlib
import re
from pathlib import Path
import numpy as np


def load_model(path):
    if path.suffix.lower() != '.cpp':
        return path.read_bytes()
    source = re.sub(r'//[^\n]*|/\*.*?\*/', '', path.read_text(), flags=re.S)
    match = re.search(r'mnist_model_data\s*\[\s*\]\s*=\s*\{(.*?)\}', source, re.S)
    if not match:
        raise ValueError('mnist_model_data array not found')
    data = bytes(int(x, 16) for x in re.findall(r'0x[0-9a-fA-F]{2}\b', match.group(1)))
    length = re.search(r'mnist_model_data_len\s*=\s*(\d+)', source)
    if length and len(data) != int(length.group(1)):
        raise ValueError('C array length does not match declared model length')
    return data


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--model', type=Path, default=Path('mnist_int8.tflite'))
    parser.add_argument('--dataset', type=Path, default=Path('mnist_cache.npz'))
    args = parser.parse_args()
    try:
        from ai_edge_litert.interpreter import Interpreter
    except ImportError:
        try:
            from tflite_runtime.interpreter import Interpreter
        except ImportError:
            import tensorflow as tf
            Interpreter = tf.lite.Interpreter
    model = load_model(args.model)
    if model[4:8] != b'TFL3':
        raise ValueError('Not a valid TFLite file')
    with np.load(args.dataset, allow_pickle=False) as dataset:
        x_test = dataset['x_test']
        y_test = dataset['y_test'].reshape(-1)
    if x_test.shape != (10000, 28, 28) or x_test.dtype != np.uint8 or y_test.shape != (10000,):
        raise ValueError('Expected the original uint8 MNIST test split (10000 x 28 x 28)')
    interpreter = Interpreter(model_content=model, num_threads=1)
    interpreter.allocate_tensors()
    inp = interpreter.get_input_details()[0]
    out = interpreter.get_output_details()[0]
    if tuple(inp['shape']) != (1, 28, 28, 1) or tuple(out['shape']) != (1, 10):
        raise ValueError('Unexpected model input/output shape')
    if inp['dtype'] != np.int8 or out['dtype'] != np.int8:
        raise ValueError('Expected INT8 input and output')
    scale, zero_point = inp['quantization']
    if scale <= 0 or out['quantization'][0] <= 0:
        raise ValueError('Invalid quantization parameters')
    # Match the normalized [0,1] inputs used during training and Pico deployment.
    normalized = x_test.astype(np.float32) / 255.0
    quantized = np.clip(np.rint(normalized / scale + zero_point), -128, 127).astype(np.int8)
    predictions = np.empty(len(y_test), dtype=np.int64)
    print(f'Model size: {len(model)} bytes')
    print(f'Model SHA-256: {hashlib.sha256(model).hexdigest()}')
    print(f'Input: {inp["dtype"]}, scale={scale}, zero_point={zero_point}')
    for i, image in enumerate(quantized):
        interpreter.set_tensor(inp['index'], image.reshape(1, 28, 28, 1))
        interpreter.invoke()
        # Per-tensor positive output scale preserves argmax.
        predictions[i] = np.argmax(interpreter.get_tensor(out['index'])[0])
        if (i + 1) % 1000 == 0:
            print(f'Evaluated {i + 1}/{len(y_test)}')
    correct = int(np.sum(predictions == y_test))
    print(f'Correct: {correct}/{len(y_test)}')
    print(f'INT8 MNIST accuracy: {100 * correct / len(y_test):.2f}%')
    print('Digit | Correct / Total | Accuracy')
    matrix = np.zeros((10, 10), dtype=int)
    np.add.at(matrix, (y_test.astype(int), predictions), 1)
    for digit in range(10):
        count = matrix[digit].sum()
        print(f'{digit}: {matrix[digit, digit]}/{count} ({100 * matrix[digit, digit] / count:.2f}%)')
    np.savetxt('mnist_int8_confusion_matrix.csv', matrix, fmt='%d', delimiter=',')
    np.savetxt('mnist_int8_predictions.csv', np.column_stack((y_test, predictions)), fmt='%d', delimiter=',', header='expected,predicted', comments='')
    print('CSV results saved.')


if __name__ == '__main__':
    main()
