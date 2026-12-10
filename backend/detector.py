from __future__ import annotations

import ast
import threading
import time
from dataclasses import dataclass
from pathlib import Path
from typing import Any, Literal

import cv2
import numpy as np

try:
    import onnxruntime as ort
except ImportError:  # pragma: no cover
    ort = None  # type: ignore[assignment]

DetectorMode = Literal["auto", "onnx", "opencv", "off"]


@dataclass(frozen=True)
class Detection:
    label: str
    confidence: float
    bbox: tuple[int, int, int, int]  # (x1, y1, x2, y2)

    def to_dict(self) -> dict[str, Any]:
        return {
            "label": self.label,
            "confidence": round(float(self.confidence), 3),
            "bbox": list(self.bbox),
        }


@dataclass(frozen=True)
class DetectionResult:
    detections: list[Detection]
    inference_ms: float
    backend: str  # "onnx" | "opencv" | "off"


class PotholeDetector:
    """
    Detector de buracos no pavimento com suporte híbrido:
      - ONNX Runtime (YOLOv8 / YOLO11 exportado em .onnx) quando o modelo está disponível.
      - OpenCV (segmentação adaptativa de depressões escuras + textura + morfologia) como
        fallback imediato em tempo real quando ainda não há arquivo .onnx treinado.
    """

    def __init__(
        self,
        model_path: Path | str | None = None,
        mode: DetectorMode = "auto",
        confidence_threshold: float = 0.45,
        iou_threshold: float = 0.45,
        class_names: list[str] | None = None,
    ):
        self._lock = threading.Lock()
        self.model_path = Path(model_path) if model_path is not None else None
        self._mode: DetectorMode = mode
        self._confidence_threshold = float(max(0.05, min(0.99, confidence_threshold)))
        self._iou_threshold = float(max(0.05, min(0.95, iou_threshold)))
        self._class_names: list[str] = list(class_names) if class_names else ["buraco", "rachadura"]

        self._session: Any = None
        self._input_name: str | None = None
        self._input_size: tuple[int, int] = (320, 320)  # (width, height)
        self._model_error: str | None = None

        self._load_onnx_if_available()

    @property
    def mode(self) -> DetectorMode:
        with self._lock:
            return self._mode

    @property
    def confidence_threshold(self) -> float:
        with self._lock:
            return self._confidence_threshold

    @property
    def model_loaded(self) -> bool:
        with self._lock:
            return self._session is not None

    @property
    def model_error(self) -> str | None:
        with self._lock:
            return self._model_error

    @property
    def active_backend(self) -> str:
        with self._lock:
            if self._mode == "off":
                return "off"
            if self._mode == "onnx":
                return "onnx" if self._session is not None else "off"
            if self._mode == "opencv":
                return "opencv"
            # mode == "auto"
            return "onnx" if self._session is not None else "opencv"

    @property
    def class_names(self) -> list[str]:
        with self._lock:
            return list(self._class_names)

    def reload_model(self) -> bool:
        """Recarrega o arquivo .onnx do disco (útil após substituir o modelo treinado)."""
        with self._lock:
            self._load_onnx_if_available()
            return self._session is not None

    def set_config(
        self,
        mode: DetectorMode | None = None,
        confidence_threshold: float | None = None,
    ) -> None:
        with self._lock:
            if mode is not None:
                if mode not in ("auto", "onnx", "opencv", "off"):
                    raise ValueError(f"Modo de detector inválido: {mode}")
                self._mode = mode
            if confidence_threshold is not None:
                self._confidence_threshold = float(max(0.05, min(0.99, confidence_threshold)))

    def _load_onnx_if_available(self) -> None:
        if self.model_path is None or not self.model_path.is_file():
            self._session = None
            self._model_error = "Arquivo .onnx não encontrado (usando fallback OpenCV)."
            return

        if ort is None:
            self._session = None
            self._model_error = "onnxruntime não instalado."
            return

        try:
            session = ort.InferenceSession(
                str(self.model_path),
                providers=["CPUExecutionProvider"],
            )
            inp = session.get_inputs()[0]
            shape = inp.shape
            # Esperado: [batch, 3, H, W]
            h = shape[2] if len(shape) >= 4 and isinstance(shape[2], int) and shape[2] > 0 else 320
            w = shape[3] if len(shape) >= 4 and isinstance(shape[3], int) and shape[3] > 0 else 320

            # Tenta ler nomes de classes dos metadados do Ultralytics ONNX (se houver)
            meta = session.get_modelmeta().custom_metadata_map or {}
            if "names" in meta:
                try:
                    parsed = ast.literal_eval(meta["names"])
                    if isinstance(parsed, dict) and parsed:
                        self._class_names = [str(parsed[k]) for k in sorted(parsed.keys())]
                    elif isinstance(parsed, list) and parsed:
                        self._class_names = [str(v) for v in parsed]
                except Exception:
                    pass

            self._session = session
            self._input_name = inp.name
            self._input_size = (w, h)
            self._model_error = None
        except Exception as exc:
            self._session = None
            self._model_error = f"Falha ao carregar ONNX: {exc}"

    def detect(self, frame: np.ndarray) -> DetectionResult:
        if frame is None or frame.size == 0:
            return DetectionResult(detections=[], inference_ms=0.0, backend="off")

        with self._lock:
            mode = self._mode
            conf_thr = self._confidence_threshold
            iou_thr = self._iou_threshold
            session = self._session
            input_name = self._input_name
            input_size = self._input_size
            class_names = list(self._class_names)

        if mode == "off":
            return DetectionResult(detections=[], inference_ms=0.0, backend="off")

        t0 = time.perf_counter()

        if (mode == "onnx" or mode == "auto") and session is not None and input_name is not None:
            detections = self._detect_onnx(
                frame,
                session=session,
                input_name=input_name,
                input_size=input_size,
                conf_threshold=conf_thr,
                iou_threshold=iou_thr,
                class_names=class_names,
            )
            elapsed_ms = (time.perf_counter() - t0) * 1000.0
            return DetectionResult(detections=detections, inference_ms=elapsed_ms, backend="onnx")

        if mode == "onnx" and session is None:
            return DetectionResult(detections=[], inference_ms=0.0, backend="off")

        detections = self._detect_opencv(frame, conf_threshold=conf_thr)
        elapsed_ms = (time.perf_counter() - t0) * 1000.0
        return DetectionResult(detections=detections, inference_ms=elapsed_ms, backend="opencv")

    @staticmethod
    def _letterbox(
        image: np.ndarray,
        target_size: tuple[int, int],
    ) -> tuple[np.ndarray, float, tuple[float, float]]:
        """Redimensiona preservando proporção com padding cinza (padrão YOLO)."""
        h, w = image.shape[:2]
        tw, th = target_size
        scale = min(tw / w, th / h)
        new_w = max(1, int(round(w * scale)))
        new_h = max(1, int(round(h * scale)))

        resized = cv2.resize(image, (new_w, new_h), interpolation=cv2.INTER_LINEAR)
        pad_x = (tw - new_w) / 2.0
        pad_y = (th - new_h) / 2.0

        left = int(round(pad_x - 0.1))
        right = int(round(pad_x + 0.1))
        top = int(round(pad_y - 0.1))
        bottom = int(round(pad_y + 0.1))

        padded = cv2.copyMakeBorder(
            resized,
            top,
            bottom,
            left,
            right,
            cv2.BORDER_CONSTANT,
            value=(114, 114, 114),
        )
        return padded, scale, (pad_x, pad_y)

    @classmethod
    def postprocess_yolo_output(
        cls,
        raw_output: np.ndarray,
        orig_shape: tuple[int, int],
        scale: float,
        pad: tuple[float, float],
        conf_threshold: float,
        iou_threshold: float,
        class_names: list[str],
    ) -> list[Detection]:
        """Decodifica saídas YOLOv8/YOLO11 ONNX nos formatos (1, 4+C, N), (1, N, 4+C) ou (1, N, 6)."""
        arr = np.asarray(raw_output, dtype=np.float32)
        if arr.ndim == 3:
            arr = arr[0]
        if arr.ndim != 2 or arr.size == 0:
            return []

        orig_h, orig_w = orig_shape
        pad_x, pad_y = pad

        # Formato end-to-end com NMS embutido: (N, 6) = [x1, y1, x2, y2, score, class_id]
        if arr.shape[1] == 6 and arr.shape[0] <= 300 and arr.shape[0] != (4 + len(class_names)):
            positive = arr[arr[:, 4] >= conf_threshold]
            is_end2end = (
                len(positive) > 0
                and np.all(positive[:, 2] > positive[:, 0])
                and np.all(positive[:, 3] > positive[:, 1])
                and np.allclose(positive[:, 5], np.round(positive[:, 5]))
            )
            if is_end2end:
                detections: list[Detection] = []
                for row in positive:
                    score = float(row[4])
                    x1 = int(np.clip((row[0] - pad_x) / scale, 0, orig_w - 1))
                    y1 = int(np.clip((row[1] - pad_y) / scale, 0, orig_h - 1))
                    x2 = int(np.clip((row[2] - pad_x) / scale, 0, orig_w - 1))
                    y2 = int(np.clip((row[3] - pad_y) / scale, 0, orig_h - 1))
                    if x2 <= x1 or y2 <= y1:
                        continue
                    cls_id = int(round(float(row[5])))
                    label = class_names[cls_id] if 0 <= cls_id < len(class_names) else f"classe_{cls_id}"
                    detections.append(Detection(label=label, confidence=score, bbox=(x1, y1, x2, y2)))
                return detections

        # YOLOv8/YOLO11 padrão: (4+C, N) -> transpõe para (N, 4+C)
        expected_channels = 4 + len(class_names)
        if arr.shape[0] == expected_channels and arr.shape[1] != expected_channels:
            arr = arr.T
        elif arr.shape[0] < arr.shape[1]:
            arr = arr.T

        if arr.shape[1] < 5:
            return []

        boxes_xywh = arr[:, :4]
        class_scores = arr[:, 4:]
        class_ids = np.argmax(class_scores, axis=1)
        confidences = class_scores[np.arange(len(arr)), class_ids]

        mask = confidences >= conf_threshold
        if not np.any(mask):
            return []

        boxes_xywh = boxes_xywh[mask]
        class_ids = class_ids[mask]
        confidences = confidences[mask]

        # Converte [cx, cy, w, h] no espaço letterbox para [x1, y1, w, h] na imagem original
        cx = (boxes_xywh[:, 0] - pad_x) / scale
        cy = (boxes_xywh[:, 1] - pad_y) / scale
        bw = boxes_xywh[:, 2] / scale
        bh = boxes_xywh[:, 3] / scale

        x1 = np.clip(cx - bw / 2.0, 0, orig_w - 1)
        y1 = np.clip(cy - bh / 2.0, 0, orig_h - 1)
        x2 = np.clip(cx + bw / 2.0, 0, orig_w - 1)
        y2 = np.clip(cy + bh / 2.0, 0, orig_h - 1)

        nms_boxes = np.stack([x1, y1, np.maximum(1.0, x2 - x1), np.maximum(1.0, y2 - y1)], axis=1)
        indices = cv2.dnn.NMSBoxes(
            bboxes=nms_boxes.tolist(),
            scores=confidences.tolist(),
            score_threshold=conf_threshold,
            nms_threshold=iou_threshold,
        )

        if len(indices) == 0:
            return []

        detections = []
        for idx in np.asarray(indices).reshape(-1):
            bx1, by1, bx2, by2 = int(x1[idx]), int(y1[idx]), int(x2[idx]), int(y2[idx])
            if bx2 <= bx1 or by2 <= by1:
                continue
            cls_id = int(class_ids[idx])
            label = class_names[cls_id] if 0 <= cls_id < len(class_names) else f"classe_{cls_id}"
            detections.append(
                Detection(
                    label=label,
                    confidence=float(confidences[idx]),
                    bbox=(bx1, by1, bx2, by2),
                )
            )
        detections.sort(key=lambda d: d.confidence, reverse=True)
        return detections

    def _detect_onnx(
        self,
        frame: np.ndarray,
        session: Any,
        input_name: str,
        input_size: tuple[int, int],
        conf_threshold: float,
        iou_threshold: float,
        class_names: list[str],
    ) -> list[Detection]:
        padded, scale, pad = self._letterbox(frame, input_size)
        rgb = cv2.cvtColor(padded, cv2.COLOR_BGR2RGB)
        blob = np.transpose(rgb.astype(np.float32) / 255.0, (2, 0, 1))[None, ...]
        outputs = session.run(None, {input_name: blob})
        return self.postprocess_yolo_output(
            outputs[0],
            orig_shape=frame.shape[:2],
            scale=scale,
            pad=pad,
            conf_threshold=conf_threshold,
            iou_threshold=iou_threshold,
            class_names=class_names,
        )

    @staticmethod
    def _detect_opencv(frame: np.ndarray, conf_threshold: float) -> list[Detection]:
        """
        Detector clássico de buracos inspirado em Koch & Brilakis (2011):
        1. Normaliza iluminação local subtraindo o fundo suavizado (robusto a luz irregular).
        2. Segmenta regiões localmente mais escuras (depressões no pavimento).
        3. Valida textura interna (gradiente/bordas mais ásperas do que o asfalto liso) e
           critérios geométricos (área, compacidade e proporção).
        """
        h, w = frame.shape[:2]
        if h < 40 or w < 40:
            return []

        # ROI: ignora faixa superior (15%) para reduzir ruído de horizonte/teto
        roi_y0 = int(h * 0.15)
        roi = frame[roi_y0:, :]
        roi_h, roi_w = roi.shape[:2]
        roi_area = float(roi_h * roi_w)

        gray = cv2.cvtColor(roi, cv2.COLOR_BGR2GRAY)
        blurred = cv2.GaussianBlur(gray, (5, 5), 0)

        # Fundo local de iluminação via blur largo (kernel ímpar proporcional à largura)
        ksize = max(31, (roi_w // 4) | 1)
        local_bg = cv2.GaussianBlur(blurred, (ksize, ksize), 0)

        # Diferença positiva onde o pixel é significativamente mais escuro que o entorno
        darkness = cv2.subtract(local_bg, blurred)
        mean_dark = float(np.mean(darkness))
        std_dark = float(np.std(darkness))
        dyn_thr = max(18.0, mean_dark + 1.5 * std_dark)

        _, mask = cv2.threshold(darkness, dyn_thr, 255, cv2.THRESH_BINARY)

        # Operações morfológicas para consolidar a cavidade e eliminar ruído pontual
        kernel = cv2.getStructuringElement(cv2.MORPH_ELLIPSE, (5, 5))
        mask = cv2.morphologyEx(mask, cv2.MORPH_CLOSE, kernel, iterations=2)
        mask = cv2.morphologyEx(mask, cv2.MORPH_OPEN, kernel, iterations=1)

        # Mapa de textura (magnitude de gradiente Sobel)
        gx = cv2.Sobel(gray, cv2.CV_32F, 1, 0, ksize=3)
        gy = cv2.Sobel(gray, cv2.CV_32F, 0, 1, ksize=3)
        grad_mag = cv2.magnitude(gx, gy)
        bg_grad_mean = float(np.mean(grad_mag)) + 1e-3

        contours, _ = cv2.findContours(mask, cv2.RETR_EXTERNAL, cv2.CHAIN_APPROX_SIMPLE)
        detections: list[Detection] = []

        min_area = roi_area * 0.012
        max_area = roi_area * 0.45

        for cnt in contours:
            area = float(cv2.contourArea(cnt))
            if area < min_area or area > max_area:
                continue

            x, y, bw, bh = cv2.boundingRect(cnt)
            aspect = bw / max(1.0, float(bh))
            if aspect < 0.35 or aspect > 4.5:
                continue

            extent = area / max(1.0, float(bw * bh))
            if extent < 0.30:
                continue

            # Avalia profundidade de contraste e rugosidade interna da região candidata
            cnt_mask = np.zeros((bh, bw), dtype=np.uint8)
            shifted = cnt - np.array([[x, y]])
            cv2.drawContours(cnt_mask, [shifted], -1, 255, thickness=-1)

            region_dark = darkness[y : y + bh, x : x + bw]
            region_grad = grad_mag[y : y + bh, x : x + bw]

            mean_contrast = float(cv2.mean(region_dark, mask=cnt_mask)[0])
            mean_texture = float(cv2.mean(region_grad, mask=cnt_mask)[0])
            texture_ratio = mean_texture / bg_grad_mean

            # Combina contraste escuro, textura/borda e preenchimento geométrico em confiança [0..1]
            contrast_score = min(1.0, max(0.0, (mean_contrast - 14.0) / 48.0))
            texture_score = min(1.0, max(0.0, (texture_ratio - 0.55) / 1.45))
            shape_score = min(1.0, max(0.0, (extent - 0.30) / 0.50))

            confidence = 0.55 * contrast_score + 0.30 * texture_score + 0.15 * shape_score
            if confidence < conf_threshold:
                continue

            detections.append(
                Detection(
                    label="buraco",
                    confidence=float(confidence),
                    bbox=(x, y + roi_y0, x + bw, y + bh + roi_y0),
                )
            )

        detections.sort(key=lambda d: d.confidence, reverse=True)
        return detections[:5]


def annotate_frame(
    frame: np.ndarray,
    result: DetectionResult,
    sonar_cm: float | None = None,
    obstacle: bool = False,
    fps: float | None = None,
) -> np.ndarray:
    """Desenha caixas delimitadoras e barra de telemetria sobre uma cópia do frame."""
    annotated = frame.copy()
    h, w = annotated.shape[:2]

    for det in result.detections:
        x1, y1, x2, y2 = det.bbox
        color = (0, 69, 255) if det.label == "buraco" else (0, 200, 255)
        cv2.rectangle(annotated, (x1, y1), (x2, y2), color, 2)

        text = f"{det.label} {det.confidence * 100:.0f}%"
        (tw, th), baseline = cv2.getTextSize(text, cv2.FONT_HERSHEY_SIMPLEX, 0.48, 1)
        label_y = max(th + 6, y1)
        cv2.rectangle(
            annotated,
            (x1, label_y - th - 6),
            (min(w - 1, x1 + tw + 8), label_y + baseline - 2),
            color,
            -1,
        )
        cv2.putText(
            annotated,
            text,
            (x1 + 4, label_y - 4),
            cv2.FONT_HERSHEY_SIMPLEX,
            0.48,
            (255, 255, 255),
            1,
            cv2.LINE_AA,
        )

    # Faixa discreta de HUD no rodapé da imagem
    hud_parts = [f"IA:{result.backend.upper()}"]
    if result.backend != "off":
        hud_parts.append(f"{result.inference_ms:.1f}ms")
        hud_parts.append(f"Det:{len(result.detections)}")
    if fps is not None and fps > 0:
        hud_parts.append(f"{fps:.1f}FPS")
    if sonar_cm is not None and sonar_cm > 0:
        hud_parts.append(f"Sonar:{sonar_cm:.0f}cm")

    hud_text = " | ".join(hud_parts)
    bar_h = 20
    overlay = annotated.copy()
    cv2.rectangle(overlay, (0, h - bar_h), (w, h), (15, 18, 22), -1)
    cv2.addWeighted(overlay, 0.72, annotated, 0.28, 0, annotated)

    hud_color = (80, 120, 255) if obstacle else (225, 232, 240)
    cv2.putText(
        annotated,
        hud_text,
        (6, h - 6),
        cv2.FONT_HERSHEY_SIMPLEX,
        0.40,
        hud_color,
        1,
        cv2.LINE_AA,
    )

    return annotated
