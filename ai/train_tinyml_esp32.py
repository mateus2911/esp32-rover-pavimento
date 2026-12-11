"""Treina e quantiza (INT8) modelos TinyML para inferência embarcada na ESP32-S3.

Suporta nativamente:
- Pasta `split/` ou `split.zip` (`train/`, `val/`, `test/` com subpastas `falha`/`normal` e `split.csv`)
- Pasta/zip legado `dataset_classificado_yolo_250` (`catalogo_250_frames.csv`)

Uso típico:
    python ai/train_tinyml_esp32.py --dataset-dir /caminho/para/split.zip --export-firmware
    python ai/train_tinyml_esp32.py --dataset-dir /caminho/para/split --use-all-as-train
"""

from __future__ import annotations

import argparse
import csv
import json
import tempfile
import zipfile
from pathlib import Path

import numpy as np
from PIL import Image, ImageOps
from sklearn.metrics import (
    accuracy_score,
    balanced_accuracy_score,
    confusion_matrix,
    f1_score,
    precision_score,
    recall_score,
    roc_auc_score,
)
import tensorflow as tf
from tensorflow import keras
from tensorflow.keras import layers

IMG_SIZE = 96
SEED = 42
IMG_EXTS = {".jpg", ".jpeg", ".png", ".bmp", ".webp"}
POS_ALIASES = {"falha", "com_falha", "com_buraco", "buraco", "defeito", "1"}
NEG_ALIASES = {"normal", "sem_falha", "sem_buraco", "limpo", "integro", "0"}


def _load_img(path: Path, align_raw_320x240: bool = True) -> np.ndarray:
    with Image.open(path) as im:
        im = ImageOps.exif_transpose(im).convert("RGB")
        # Fotos coletadas pelo web_ui.h antigo (240x320) foram rotacionadas 90° CW;
        # rotaciona +90° CCW para alinhar ao sensor OV7670 bruto (320x240).
        if align_raw_320x240 and im.height > im.width:
            im = im.rotate(90, expand=True)
        im = im.resize((IMG_SIZE, IMG_SIZE), Image.BILINEAR)
        return np.asarray(im, dtype=np.float32)


def _extract_if_zip(path: Path, tmp_root: Path) -> Path:
    if path.is_file() and zipfile.is_zipfile(path):
        out = tmp_root / path.stem
        out.mkdir(parents=True, exist_ok=True)
        with zipfile.ZipFile(path, "r") as zf:
            zf.extractall(out)
        return out
    return path


def load_dataset(
    dataset_path: Path,
    exclude_low_conf: bool = False,
    use_all_as_train: bool = False,
    align_raw_320x240: bool = True,
):
    with tempfile.TemporaryDirectory() as tmp:
        root = _extract_if_zip(dataset_path, Path(tmp))

        # 1. Detecta formato catalogo_*.csv (dataset 250)
        catalogs = sorted(root.rglob("catalogo*.csv"))
        if catalogs:
            csv_path = catalogs[0]
            base = csv_path.parent
            X_tr, y_tr, X_va, y_va = [], [], [], []
            with open(csv_path, newline="", encoding="utf-8") as f:
                for row in csv.DictReader(f):
                    sp, cls = row["split"], row["classe"]
                    if sp not in ("train", "val") or cls not in ("sem_falha", "com_falha"):
                        continue
                    arr = _load_img(base / "classificado" / cls / row["filename"], align_raw_320x240)
                    lbl = 1 if cls == "com_falha" else 0
                    if sp == "train" or use_all_as_train:
                        X_tr.append(arr); y_tr.append(lbl)
                    else:
                        X_va.append(arr); y_va.append(lbl)
            return (
                np.array(X_tr, dtype=np.float32), np.array(y_tr, dtype=np.int32),
                np.array(X_va, dtype=np.float32), np.array(y_va, dtype=np.int32),
                None, None,
            )

        # 2. Detecta formato pasta split/ (train/, val/, test/ com falha/ e normal/)
        conf_map: dict[str, str] = {}
        split_csvs = sorted(root.rglob("split.csv"))
        if split_csvs:
            with open(split_csvs[0], newline="", encoding="utf-8") as f:
                for row in csv.DictReader(f):
                    conf_map[row.get("name", "")] = row.get("confidence", "").strip().lower()

        splits_data: dict[str, tuple[list[np.ndarray], list[int]]] = {
            "train": ([], []),
            "val": ([], []),
            "test": ([], []),
        }
        for p in sorted(root.rglob("*")):
            if not p.is_file() or p.suffix.lower() not in IMG_EXTS:
                continue
            parts = [pt.lower() for pt in p.relative_to(root).parts[:-1]]
            if any(pt in {"excluded", "descartar", "discard", "revisar"} for pt in parts):
                continue
            label = None
            for pt in reversed(parts):
                if pt in POS_ALIASES:
                    label = 1; break
                if pt in NEG_ALIASES:
                    label = 0; break
            if label is None:
                continue

            sp = "train"
            if any(pt in {"val", "valid", "validation"} for pt in parts):
                sp = "val"
            elif any(pt in {"test", "teste"} for pt in parts):
                sp = "test"

            if exclude_low_conf and sp == "train" and conf_map.get(p.name) == "baixa":
                continue

            arr = _load_img(p, align_raw_320x240)
            if use_all_as_train and sp in ("val", "test"):
                splits_data["train"][0].append(arr)
                splits_data["train"][1].append(label)
            else:
                splits_data[sp][0].append(arr)
                splits_data[sp][1].append(label)

        X_tr = np.array(splits_data["train"][0], dtype=np.float32)
        y_tr = np.array(splits_data["train"][1], dtype=np.int32)
        X_va = np.array(splits_data["val"][0], dtype=np.float32) if splits_data["val"][0] else None
        y_va = np.array(splits_data["val"][1], dtype=np.int32) if splits_data["val"][1] else None
        X_te = np.array(splits_data["test"][0], dtype=np.float32) if splits_data["test"][0] else None
        y_te = np.array(splits_data["test"][1], dtype=np.int32) if splits_data["test"][1] else None
        return X_tr, y_tr, X_va, y_va, X_te, y_te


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
            layers.RandomContrast(0.25),
            layers.RandomBrightness(0.20),
        ]
    )
    ds = tf.data.Dataset.from_tensor_slices((X, y))
    ds = ds.shuffle(len(X), seed=SEED, reshuffle_each_iteration=True).batch(batch_size)
    return ds.map(lambda bx, by: (aug(bx, training=True), by), num_parallel_calls=tf.data.AUTOTUNE)


def convert_to_int8(model: keras.Model, X_rep: np.ndarray) -> bytes:
    def representative_dataset():
        idx = np.linspace(0, len(X_rep) - 1, min(len(X_rep), 300), dtype=int)
        for i in idx:
            yield [X_rep[i : i + 1].astype(np.float32)]

    converter = tf.lite.TFLiteConverter.from_keras_model(model)
    converter.optimizations = [tf.lite.Optimize.DEFAULT]
    converter.representative_dataset = representative_dataset
    converter.target_spec.supported_ops = [tf.lite.OpsSet.TFLITE_BUILTINS_INT8]
    converter.inference_input_type = tf.int8
    converter.inference_output_type = tf.int8
    return converter.convert()


def evaluate_int8(tflite_bytes: bytes, X_eval: np.ndarray, y_eval: np.ndarray, thr: float = 0.25) -> dict:
    interpreter = tf.lite.Interpreter(model_content=tflite_bytes)
    interpreter.allocate_tensors()
    inp = interpreter.get_input_details()[0]
    out = interpreter.get_output_details()[0]
    in_s, in_zp = inp["quantization"]
    out_s, out_zp = out["quantization"]

    probs = []
    for i in range(len(X_eval)):
        xq = np.round(X_eval[i : i + 1] / in_s + in_zp).clip(-128, 127).astype(np.int8)
        interpreter.set_tensor(inp["index"], xq)
        interpreter.invoke()
        yq = interpreter.get_tensor(out["index"])[0][0]
        probs.append((float(yq) - out_zp) * out_s)
    probs_arr = np.array(probs, dtype=np.float32)
    preds = (probs_arr >= thr).astype(np.int32)
    tn, fp, fn, tp = confusion_matrix(y_eval, preds, labels=[0, 1]).ravel()
    return {
        "n": int(len(y_eval)),
        "threshold": thr,
        "accuracy": float(accuracy_score(y_eval, preds)),
        "balanced_accuracy": float(balanced_accuracy_score(y_eval, preds)),
        "precision": float(precision_score(y_eval, preds, zero_division=0)),
        "recall": float(recall_score(y_eval, preds, zero_division=0)),
        "f1": float(f1_score(y_eval, preds, zero_division=0)),
        "roc_auc": float(roc_auc_score(y_eval, probs_arr)),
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


def train_and_export(
    model_key: str,
    X_train,
    y_train,
    X_val,
    y_val,
    X_test,
    y_test,
    out_dir: Path,
    fw_dir: Path | None,
    thr: float = 0.25,
):
    np.random.seed(SEED)
    tf.random.set_seed(SEED)
    tf.keras.backend.clear_session()
    model, base = build_mobilenetv2() if model_key == "v2" else build_mobilenetv1()

    n_tot, n_neg, n_pos = len(y_train), int((y_train == 0).sum()), int((y_train == 1).sum())
    class_weight = {0: n_tot / (2.0 * n_neg), 1: n_tot / (2.0 * n_pos)}
    train_ds = make_train_ds(X_train, y_train)
    val_ds = tf.data.Dataset.from_tensor_slices((X_val, y_val)).batch(32) if X_val is not None else None

    monitor = "val_loss" if val_ds is not None else "loss"
    model.compile(optimizer=keras.optimizers.Adam(1e-3), loss="binary_crossentropy", metrics=["accuracy"])
    model.fit(
        train_ds,
        validation_data=val_ds,
        epochs=35,
        class_weight=class_weight,
        callbacks=[keras.callbacks.EarlyStopping(monitor, patience=8, restore_best_weights=True)],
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
        callbacks=[
            keras.callbacks.EarlyStopping(monitor, patience=8, restore_best_weights=True),
            keras.callbacks.ReduceLROnPlateau(monitor, factor=0.5, patience=4, min_lr=1e-6),
        ],
        verbose=0,
    )

    tflite_bytes = convert_to_int8(model, X_train)
    metrics = {}
    if X_val is not None and y_val is not None:
        metrics["val"] = evaluate_int8(tflite_bytes, X_val, y_val, thr=thr)
    if X_test is not None and y_test is not None:
        metrics["test"] = evaluate_int8(tflite_bytes, X_test, y_test, thr=thr)

    out_dir.mkdir(parents=True, exist_ok=True)
    tflite_path = out_dir / f"pavement_tinyml_{model_key}_int8.tflite"
    tflite_path.write_bytes(tflite_bytes)

    label = "MobileNetV2 alpha=0.35 INT8" if model_key == "v2" else "MobileNetV1 alpha=0.25 INT8"
    ref_m = metrics.get("test") or metrics.get("val")
    comment = (
        f"{label} (96x96 RGB raw 320x240) | "
        f"Acc: {ref_m['accuracy']*100:.2f}%, F1: {ref_m['f1']*100:.2f}%, AUC: {ref_m['roc_auc']:.3f}"
        if ref_m
        else f"{label} (96x96 RGB raw 320x240, full-train={len(X_train)})"
    )
    if fw_dir is not None:
        write_c_header(tflite_bytes, fw_dir / f"tinyml_model_{model_key}.h", comment)

    print(f"[{model_key}] {comment} | {len(tflite_bytes)/1024:.1f} KB")
    return metrics


def main():
    parser = argparse.ArgumentParser(description="Treina e quantiza modelos TinyML INT8 para ESP32-S3.")
    parser.add_argument("--dataset-dir", type=Path, required=True, help="Pasta ou .zip (split/ ou dataset_250)")
    parser.add_argument("--out-dir", type=Path, default=Path("ai/models/tinyml"))
    parser.add_argument("--export-firmware", action="store_true", help="Atualiza tinyml_model_v1/v2.h em firmware/rover_esp32/")
    parser.add_argument("--exclude-low-conf", action="store_true", help="Ignora amostras com confidence=baixa no split.csv")
    parser.add_argument("--use-all-as-train", action="store_true", help="Usa train+val+test inteiros como treino")
    parser.add_argument("--threshold", type=float, default=0.25, help="Limiar de avaliação INT8")
    args = parser.parse_args()

    X_tr, y_tr, X_va, y_va, X_te, y_te = load_dataset(
        args.dataset_dir,
        exclude_low_conf=args.exclude_low_conf,
        use_all_as_train=args.use_all_as_train,
    )
    print(
        f"Dataset carregado: train={len(X_tr)} (falha={(y_tr==1).sum()}, normal={(y_tr==0).sum()}) | "
        f"val={len(X_va) if X_va is not None else 0} | test={len(X_te) if X_te is not None else 0}"
    )
    fw_dir = Path("firmware/rover_esp32") if args.export_firmware else None

    summary = {
        "v1": train_and_export("v1", X_tr, y_tr, X_va, y_va, X_te, y_te, args.out_dir, fw_dir, args.threshold),
        "v2": train_and_export("v2", X_tr, y_tr, X_va, y_va, X_te, y_te, args.out_dir, fw_dir, args.threshold),
    }
    (args.out_dir / "tinyml_metrics.json").write_text(json.dumps(summary, indent=2))


if __name__ == "__main__":
    main()
