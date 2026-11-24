from pathlib import Path
import os
import time
import subprocess
import numpy as np
import tensorflow as tf
import tf_keras
import tensorflow_model_optimization as tfmot
import argparse

MODEL_DIR = Path(__file__).resolve().parent
ASSETS_DIR = MODEL_DIR / "assets"

tf.random.set_seed(10)
np.random.seed(10)

# Hides TensorFlow INFO messages
os.environ.setdefault("TF_CPP_MIN_LOG_LEVEL", "1")




def load_mnist(binary: bool = True) -> tuple[np.ndarray, np.ndarray, np.ndarray, np.ndarray]:
    """
        Load MNIST and prepare tensors for Conv2D.
    """
    (x_train, y_train), (x_test, y_test) = tf.keras.datasets.mnist.load_data()

    x_train = (x_train / 255.0).astype("float32")
    x_test = (x_test / 255.0).astype("float32")

    if binary:
        x_train = (x_train >= 0.4).astype("float32")
        x_test = (x_test >= 0.4).astype("float32")

    x_train = x_train[..., np.newaxis]
    x_test = x_test[..., np.newaxis]

    return x_train, y_train, x_test, y_test

def load_my_digits() -> tuple[np.ndarray, np.ndarray]:
    """
        Load the custom digits dataset.
    """
    images = []
    labels = []

    for label in range(10):
        img_path = Path("my_digits") / f"digit_{label}.txt"

        image_rows = []
        with img_path.open("r") as file:
            for line in file:
                row = []
                for character in line.strip():
                    row.append(float(character))
                image_rows.append(row)

        image = np.array(image_rows, dtype=np.float32)
        images.append(image)
        labels.append(label)

    x = np.array(images, dtype=np.float32)[..., np.newaxis]
    y = np.array(labels, dtype=np.int64)

    return x, y



def build_cnn(num_filters1: int = 8, num_filters2: int = 16, dense_units: int = 32, activation: str = "relu", dropout: float = 0.0) -> tf_keras.Model:
    """
        Build the compact CNN used as the assignment baseline.
    """
    layers = [

        # INPUT LAYER
        tf_keras.layers.InputLayer(input_shape=(28, 28, 1)),
        # 28*28*1

        # FIRST LAYER
        tf_keras.layers.Conv2D(num_filters1, (3, 3), activation=activation),
        # 26*26*8
        tf_keras.layers.MaxPooling2D((2, 2)),
        # 13*13*8

        # SECOND LAYER
        tf_keras.layers.Conv2D(num_filters2, (3, 3), activation=activation),
        # 11*11*16
        tf_keras.layers.MaxPooling2D((2, 2)),
        # 5*5*16
        tf_keras.layers.Flatten(),
        # 400
        
        # THIRD LAYER
        tf_keras.layers.Dense(dense_units, activation=activation),
        # 32
    ]
    if dropout > 0:
        layers.append(tf_keras.layers.Dropout(dropout))
    # OUTPUT LAYER
    layers.append(tf_keras.layers.Dense(10, activation="softmax"))
    return tf_keras.models.Sequential(layers, name="cnn")



def train_model(x_train, y_train, x_test, y_test) -> None:

    
    model = build_cnn()

    print("\n--------------")
    print("MODEL SUMMARY:")
    print("--------------")
    model.summary()


    optimizer=tf_keras.optimizers.Adam(learning_rate=0.001)
    model.compile(
        optimizer=optimizer,
        loss="sparse_categorical_crossentropy",
        metrics=["accuracy"],
    )

    print("\n---------------")
    print("MODEL TRAINING:")
    print("---------------")
    history = model.fit(
        x_train,
        y_train,
        epochs=5,
        batch_size=64,
        validation_data=(x_test, y_test),
        verbose=2,
    )

    model.save(ASSETS_DIR / "mnist_cnn.h5")
    print("Saved outputs model parameters")

def evaluate_model(model, x_test, y_test) -> None:

    print("\n-----------------")
    print("MODEL EVALUATION:")
    print("-----------------")
    
    test_loss, test_accuracy = model.evaluate(x_test, y_test, verbose=0)
    print(f"Test loss: {test_loss:.4f}")
    print(f"Test accuracy: {test_accuracy:.4f}")


    start = time.perf_counter()
    predictions = model.predict(x_test, verbose=0)
    elapsed = time.perf_counter() - start
    average_time_ms = elapsed / len(y_test) * 1000

    # print(f"Predictions: {predictions}")    
    print(f"Average prediction time: {average_time_ms:.2f} ms")

def convert_int8_tflite(model, x_train):
    def representative_dataset():
        for i in range(200):
            yield [x_train[i:i + 1]]

    converter = tf.lite.TFLiteConverter.from_keras_model(model)
    converter.optimizations = [
        tf.lite.Optimize.DEFAULT,
        tf.lite.Optimize.EXPERIMENTAL_SPARSITY,
    ]
    converter.representative_dataset = representative_dataset
    converter.target_spec.supported_ops = [tf.lite.OpsSet.TFLITE_BUILTINS_INT8]
    converter.inference_input_type = tf.int8
    converter.inference_output_type = tf.int8
    return converter.convert()


def convert_float_tflite(model):
    converter = tf.lite.TFLiteConverter.from_keras_model(model)
    converter.optimizations = [tf.lite.Optimize.EXPERIMENTAL_SPARSITY]
    return converter.convert()


def evaluate_tflite(tflite_model: bytes, x_test, y_test, model_label: str) -> None:
    """Evaluate a float or quantized TFLite model."""
    interpreter = tf.lite.Interpreter(model_content=tflite_model)
    interpreter.allocate_tensors()

    input_details = interpreter.get_input_details()[0]
    output_details = interpreter.get_output_details()[0]
    input_dtype = input_details["dtype"]
    is_quantized_input = np.issubdtype(input_dtype, np.integer)
    if is_quantized_input:
        input_scale, input_zero_point = input_details["quantization"]

    correct = 0
    start = time.perf_counter()

    for image, label in zip(x_test, y_test):
        if is_quantized_input:
            quantized = np.round(image / input_scale + input_zero_point)
            limits = np.iinfo(input_dtype)
            input_tensor = np.clip(quantized, limits.min, limits.max).astype(input_dtype)
        else:
            input_tensor = np.asarray(image, dtype=input_dtype)

        interpreter.set_tensor(input_details["index"], input_tensor[np.newaxis, ...])
        interpreter.invoke()
        prediction = np.argmax(interpreter.get_tensor(output_details["index"])[0])
        correct += int(prediction == label)

    elapsed = time.perf_counter() - start
    accuracy = correct / len(y_test)
    latency_ms = elapsed * 1000 / len(y_test)

    print("\n-----------------")
    print(f"{model_label} accuracy: {accuracy:.4f}")
    print(f"{model_label} latency: {latency_ms:.3f} ms/image")
    print(f"{model_label} size: {len(tflite_model)/1024:.2f} KB")
    print("-----------------\n")


def prune_and_quantize_model(model, x_train, y_train, x_test, y_test) -> None:
    """Compare original float, pruned float, and pruned int8 TFLite models."""
    batch_size = 64
    prune_epochs = 15
    end_step = int(np.ceil(len(x_train) / batch_size)) * prune_epochs

    # Evalute the original float TFLite model
    baseline_float_tflite = convert_float_tflite(model)
    (ASSETS_DIR / "model_baseline_float.tflite").write_bytes(baseline_float_tflite)
    evaluate_tflite(baseline_float_tflite, x_test, y_test, "Original float TFLite")

    pruning_params = {
        "pruning_schedule": tfmot.sparsity.keras.PolynomialDecay(
            initial_sparsity=0.0,
            final_sparsity=0.7,
            begin_step=0,
            end_step=end_step,
        )
    }

    pruned_model = tfmot.sparsity.keras.prune_low_magnitude(model, **pruning_params)
    pruned_model.compile(
        optimizer=tf_keras.optimizers.Adam(learning_rate=0.001),
        loss="sparse_categorical_crossentropy",
        metrics=["accuracy"],
    )

    print("\n-----------------")
    print("MODEL PRUNING:")
    print("-----------------")
    pruned_model.fit(
        x_train,
        y_train,
        epochs=prune_epochs,
        batch_size=batch_size,
        validation_data=(x_test, y_test),
        callbacks=[tfmot.sparsity.keras.UpdatePruningStep()],
        verbose=2,
    )

    stripped_model = tfmot.sparsity.keras.strip_pruning(pruned_model)
    stripped_model.compile(
        optimizer=tf_keras.optimizers.Adam(learning_rate=0.001),
        loss="sparse_categorical_crossentropy",
        metrics=["accuracy"],
    )
    _, pruned_accuracy = stripped_model.evaluate(x_test, y_test, verbose=0)
    stripped_model.save(ASSETS_DIR / "mnist_cnn_pruned.h5")



    # Evalute the pruned float TFLite model
    pruned_float_tflite = convert_float_tflite(stripped_model)
    (ASSETS_DIR / "model_pruned_float.tflite").write_bytes(pruned_float_tflite)
    evaluate_tflite(pruned_float_tflite, x_test, y_test, "Pruned float TFLite")

    # Evaluate the quantized int8 TFLite model
    quantized_tflite_model = convert_int8_tflite(stripped_model, x_train)
    tflite_path = ASSETS_DIR / "model.tflite"
    tflite_path.write_bytes(quantized_tflite_model)
    evaluate_tflite(quantized_tflite_model, x_test, y_test, "Pruned int8 TFLite")

    result = subprocess.run(
        ["xxd", "-i", tflite_path.name],
        capture_output=True,
        text=True,
        check=True,
        cwd=ASSETS_DIR,
    )

    c_array = result.stdout
    c_array = c_array.replace("model_tflite", "mnist_model_data")
    c_array = c_array.replace(
        "unsigned char", "alignas(8) extern const unsigned char", 1
    )

    import re
    c_array = re.sub(
        r"unsigned int mnist_model_data_len\s*=",
        f"extern const int mnist_model_data_len =",
        c_array,
    )

    with (MODEL_DIR / "mnist_model_data.cpp").open("w", encoding="utf-8") as f:
        f.write(c_array)

    generated_length = len(quantized_tflite_model)
    print(f"Wrote mnist_model_data.cpp ({generated_length} bytes)")


def main(args) -> None:

    x_train, y_train, x_test, y_test = load_mnist()

    train_model(x_train, y_train, x_test, y_test)

    model = tf_keras.models.load_model(ASSETS_DIR / "mnist_cnn.h5")

    evaluate_model(model, x_test, y_test)

    prune_and_quantize_model(model, x_train, y_train, x_test, y_test)


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--model", choices=["cnn", "mobilenet", "squeezenet"], default="cnn", help="Choose the model to run.")
    args = parser.parse_args()
    main(args)