"""Treina e quantiza (INT8) modelos TinyML para inferência embarcada na ESP32-S3.

Uso típico:
    python ai/train_tinyml_esp32.py --dataset-dir /caminho/para/dataset_250 --export-firmware

Gera os modelos `.tflite` INT8 e os respectivos headers C (`tinyml_model_v2.h` e
`tinyml_model_v1.h`) prontos para compilação em `firmware/rover_esp32/`.
"""

from __future__ import annotations

import argparse
import csv
import json
from pathlib import Path

import numpy as np
from PIL import Image
from sklearn.metrics import (
    accuracy_score,
    balanced_accuracy_score,
    confusion_matrix,
    f1_score,
    roc_auc_score,
)
import tensorflow as tf
from tensorflow import keras
from tensorflow.keras import layers

IMG_SIZE = 96
SEED = 42


def load_dataset(dataset_dir: Path):
    X_train, y_train, X_val, y_val = [], [], [], []
    with open(dataset_dir / "catalogo_250_frames.csv", newline="") as f:
        for row in csv.DictReader(f):
            split, classe = row["split"], row["classe"]
            if split not in ("train", "val") or classe not in ("sem_falha", "com_falha"):
                continue
            img_path = dataset_dir / "classificado" / classe / row["filename"]
            img = Image.open(img_path).convert("RGB").resize((IMG_SIZE, IMG_SIZE), Image.BILINEAR)
            arr = np.asarray(img, dtype=np.float32)
            label = 1 if classe == "com_falha" else 0
            if split == "train":
                X_train.append(arr)
                y_train.append(label)
            else:
                X_val.append(arr)
                y_val.append(label)
    return (
        np.array(X_train, dtype=np.float32),
        np.array(y_train, dtype=np.int32),
        np.array(X_val, dtype=np.float32),
        np.array(y_val, dtype=np.int32),
    )


def build_mobilenetv2():
    inputs = keras.Input(shape=(IMG_SIZE, IMG_SIZE, 3), name="input_rgb")
    x = layers.Rescaling(1.0 / 127.5, offset=-1.0)(inputs)
    base = keras.applications.MobileNetV2(
        input_shape=(IMG_SIZE, IMG_SIZE, 3), alpha=0.35, include_top=False, weights="imagenet"
    )
    base.trainable = False
    x = base(x, training=False)
    x = layers.GlobalAveragePooling2D()(x)
    x = layers.Dropout(0.3)(x)
    outputs = layers.Dense(1, activation="sigmoid", name="prob_falha")(x)
    return keras.Model(inputs, outputs, name="mobilenetv2_a035_96"), base


def build_mobilenetv1():
    inputs = keras.Input(shape=(IMG_SIZE, IMG_SIZE, 3), name="input_rgb")
    x = layers.Rescaling(1.0 / 127.5, offset=-1.0)(inputs)
    base = keras.applications.MobileNet(
        input_shape=(IMG_SIZE, IMG_SIZE, 3), alpha=0.25, include_top=False, weights="imagenet"
    )
    base.trainable = False
    x = base(x, training=False)
    x = layers.GlobalAveragePooling2D()(x)
    x = layers.Dropout(0.3)(x)
    outputs = layers.Dense(1, activation="sigmoid", name="prob_falha")(x)
    return keras.Model(inputs, outputs, name="mobilenetv1_a025_96"), base


def make_train_ds(X: np.ndarray, y: np.ndarray, batch_size: int = 16):
    aug = keras.Sequential(
        [
            layers.RandomFlip("horizontal_and_vertical"),
            layers.RandomRotation(0.08),
            layers.RandomZoom(0.1),
            layers.RandomContrast(0.2),
            layers.RandomBrightness(0.15),
        ]
    )
    ds = tf.data.Dataset.from_tensor_slices((X, y))
    ds = ds.shuffle(len(X), seed=SEED, reshuffle_each_iteration=True).batch(batch_size)
    return ds.map(lambda bx, by: (aug(bx, training=True), by), num_parallel_calls=tf.data.AUTOTUNE)


def convert_to_int8(model: keras.Model, X_rep: np.ndarray) -> bytes:
    def representative_dataset():
        for i in range(len(X_rep)):
            yield [X_rep[i : i + 1].astype(np.float32)]

    converter = tf.lite.TFLiteConverter.from_keras_model(model)
    converter.optimizations = [tf.lite.Optimize.DEFAULT]
    converter.representative_dataset = representative_dataset
    converter.target_spec.supported_ops = [tf.lite.OpsSet.TFLITE_BUILTINS_INT8]
    converter.inference_input_type = tf.int8
    converter.inference_output_type = tf.int8
    return converter.convert()


def evaluate_int8(tflite_bytes: bytes, X_val: np.ndarray, y_val: np.ndarray) -> dict:
    interpreter = tf.lite.Interpreter(model_content=tflite_bytes)
    interpreter.allocate_tensors()
    inp = interpreter.get_input_details()[0]
    out = interpreter.get_output_details()[0]
    in_s, in_zp = inp["quantization"]
    out_s, out_zp = out["quantization"]

    probs = []
    for i in range(len(X_val)):
        xq = np.round(X_val[i : i + 1] / in_s + in_zp).clip(-128, 127).astype(np.int8)
        interpreter.set_tensor(inp["index"], xq)
        interpreter.invoke()
        yq = interpreter.get_tensor(out["index"])[0][0]
        probs.append((float(yq) - out_zp) * out_s)
    probs = np.array(probs, dtype=np.float32)
    preds = (probs >= 0.5).astype(np.int32)
    tn, fp, fn, tp = confusion_matrix(y_val, preds, labels=[0, 1]).ravel()
    return {
        "accuracy": float(accuracy_score(y_val, preds)),
        "balanced_accuracy": float(balanced_accuracy_score(y_val, preds)),
        "f1": float(f1_score(y_val, preds, zero_division=0)),
        "roc_auc": float(roc_auc_score(y_val, probs)),
        "confusion_matrix": {"tn": int(tn), "fp": int(fp), "fn": int(fn), "tp": int(tp)},
    }


def write_c_header(tflite_bytes: bytes, header_path: Path, comment: str):
    lines = [
        "#pragma once",
        "#include <stdint.h>",
        "",
        f"// {comment}",
        f"// Size: {len(tflite_bytes)} bytes ({len(tflite_bytes) / 1024:.1f} KB)",
        "alignas(16) static const unsigned char g_pavement_model_data[] = {",
    ]
    for i in range(0, len(tflite_bytes), 24):
        lines.append("  " + ",".join(f"0x{b:02x}" for b in tflite_bytes[i : i + 24]) + ",")
    lines.append("};")
    lines.append(f"static const unsigned int g_pavement_model_data_len = {len(tflite_bytes)};")
    header_path.write_text("\n".join(lines) + "\n")


def train_and_export(model_key: str, X_train, y_train, X_val, y_val, out_dir: Path, fw_dir: Path | None):
    np.random.seed(SEED)
    tf.random.set_seed(SEED)
    model, base = build_mobilenetv2() if model_key == "v2" else build_mobilenetv1()

    n_tot, n_neg, n_pos = len(y_train), int((y_train == 0).sum()), int((y_train == 1).sum())
    class_weight = {0: n_tot / (2.0 * n_neg), 1: n_tot / (2.0 * n_pos)}
    train_ds = make_train_ds(X_train, y_train)
    val_ds = tf.data.Dataset.from_tensor_slices((X_val, y_val)).batch(32)

    model.compile(optimizer=keras.optimizers.Adam(1e-3), loss="binary_crossentropy", metrics=["accuracy"])
    model.fit(
        train_ds,
        validation_data=val_ds,
        epochs=35,
        class_weight=class_weight,
        callbacks=[keras.callbacks.EarlyStopping("val_loss", patience=8, restore_best_weights=True)],
        verbose=0,
    )

    base.trainable = True
    freeze_until = int(len(base.layers) * (0.65 if model_key == "v2" else 0.60))
    for idx, layer in enumerate(base.layers):
        if idx < freeze_until or isinstance(layer, layers.BatchNormalization):
            layer.trainable = False

    model.compile(optimizer=keras.optimizers.Adam(1e-4), loss="binary_crossentropy", metrics=["accuracy"])
    model.fit(
        train_ds,
        validation_data=val_ds,
        epochs=25,
        class_weight=class_weight,
        callbacks=[keras.callbacks.EarlyStopping("val_loss", patience=8, restore_best_weights=True)],
        verbose=0,
    )

    tflite_bytes = convert_to_int8(model, X_train)
    metrics = evaluate_int8(tflite_bytes, X_val, y_val)

    out_dir.mkdir(parents=True, exist_ok=True)
    tflite_path = out_dir / f"pavement_tinyml_{model_key}_int8.tflite"
    tflite_path.write_bytes(tflite_bytes)

    label = "MobileNetV2 alpha=0.35 INT8" if model_key == "v2" else "MobileNetV1 alpha=0.25 INT8"
    comment = (
        f"{label} (96x96 RGB) | Val Acc: {metrics['accuracy']*100:.2f}%, "
        f"F1: {metrics['f1']*100:.2f}%, AUC: {metrics['roc_auc']:.3f}"
    )
    if fw_dir is not None:
        write_c_header(tflite_bytes, fw_dir / f"tinyml_model_{model_key}.h", comment)

    print(f"[{model_key}] {comment} | {len(tflite_bytes)/1024:.1f} KB")
    return metrics


def main():
    parser = argparse.ArgumentParser(description="Treina e quantiza modelos TinyML INT8 para ESP32-S3.")
    parser.add_argument("--dataset-dir", type=Path, required=True, help="Pasta extraída do dataset_classificado_yolo_250.zip")
    parser.add_argument("--out-dir", type=Path, default=Path("ai/models/tinyml"))
    parser.add_argument("--export-firmware", action="store_true", help="Atualiza tinyml_model_v1/v2.h em firmware/rover_esp32/")
    args = parser.parse_args()

    X_train, y_train, X_val, y_val = load_dataset(args.dataset_dir)
    fw_dir = Path("firmware/rover_esp32") if args.export_firmware else None

    summary = {
        "v2": train_and_export("v2", X_train, y_train, X_val, y_val, args.out_dir, fw_dir),
        "v1": train_and_export("v1", X_train, y_train, X_val, y_val, args.out_dir, fw_dir),
    }
    (args.out_dir / "tinyml_metrics.json").write_text(json.dumps(summary, indent=2))


if __name__ == "__main__":
    main()
