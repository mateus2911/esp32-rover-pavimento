"""
Script auxiliar para treinar YOLOv8n/YOLO11n em um dataset rotulado no formato YOLO
e exportar o peso final em ONNX para ai/models/pavement_yolov8n.onnx.

Uso (local com GPU ou Google Colab):
    pip install ultralytics onnx onnxslim
    python ai/train_yolo.py --data caminho/para/data.yaml --epochs 80 --imgsz 320
"""

from __future__ import annotations

import argparse
import shutil
from pathlib import Path


def main() -> None:
    parser = argparse.ArgumentParser(description="Treina e exporta detector YOLO para ONNX.")
    parser.add_argument("--data", required=True, help="Caminho para o arquivo data.yaml do dataset.")
    parser.add_argument("--base-model", default="yolov8n.pt", help="Peso base (yolov8n.pt ou yolo11n.pt).")
    parser.add_argument("--epochs", type=int, default=80, help="Número de épocas de treino.")
    parser.add_argument("--imgsz", type=int, default=320, help="Resolução de entrada (padrão: 320).")
    parser.add_argument("--batch", type=int, default=16, help="Tamanho do batch.")
    parser.add_argument(
        "--output",
        default="ai/models/pavement_yolov8n.onnx",
        help="Destino final do arquivo .onnx exportado.",
    )
    args = parser.parse_args()

    from ultralytics import YOLO  # type: ignore[import-not-found]

    model = YOLO(args.base_model)
    results = model.train(
        data=args.data,
        epochs=args.epochs,
        imgsz=args.imgsz,
        batch=args.batch,
        project="ai/runs",
        name="pavement_detector",
        exist_ok=True,
    )

    best_pt = Path(results.save_dir) / "weights" / "best.pt"
    best_model = YOLO(str(best_pt))
    exported_path = Path(
        best_model.export(format="onnx", imgsz=args.imgsz, simplify=True, opset=12)
    )

    output_path = Path(args.output)
    output_path.parent.mkdir(parents=True, exist_ok=True)
    shutil.copy2(exported_path, output_path)
    print(f"[OK] Modelo ONNX copiado para: {output_path.resolve()}")


if __name__ == "__main__":
    main()
