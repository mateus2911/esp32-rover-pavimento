import asyncio
from collections import deque
from contextlib import asynccontextmanager
from datetime import datetime
from pathlib import Path
import time
from typing import Any, Literal
import cv2
from fastapi import FastAPI, HTTPException, Request, WebSocket, WebSocketDisconnect
from fastapi.responses import StreamingResponse
from fastapi.staticfiles import StaticFiles
from pydantic import BaseModel, Field

from backend.camera_stream import VideoStreamManager
from backend.config import PROJECT_ROOT, settings
from backend.detector import DetectionResult, PotholeDetector, annotate_frame
from backend.rover_bridge import RoverBridge

FRONTEND_DIR = settings.frontend_dir
CAPTURE_DIR = settings.resolved_capture_dir

stream_manager = VideoStreamManager(
    simulation_mode=settings.mock_mode,
    stream_url=settings.esp32_stream_url,
    rotation=settings.camera_rotation,
)
rover_bridge = RoverBridge(
    simulation_mode=settings.mock_mode,
    esp32_ws_url=settings.esp32_ws_url,
)
detector = PotholeDetector(
    model_path=settings.resolved_model_path,
    mode=settings.detector_mode,
    confidence_threshold=settings.confidence_threshold,
    iou_threshold=settings.iou_threshold,
    class_names=settings.parsed_class_names,
)

# Estado recente da detecção de falhas (compartilhado entre /video_feed e /api/detections)
_latest_result = DetectionResult(detections=[], inference_ms=0.0, backend=detector.active_backend)
_detection_history: deque[dict[str, Any]] = deque(maxlen=50)
_last_history_record_ts: float = 0.0
_total_detection_events: int = 0
_HISTORY_DEBOUNCE_SEC = 1.5


class DetectorConfigUpdate(BaseModel):
    mode: Literal["auto", "onnx", "opencv", "off"] | None = None
    confidence_threshold: float | None = Field(default=None, ge=0.05, le=0.99)


class ObstacleStopUpdate(BaseModel):
    enabled: bool


def _count_captured_images(capture_dir: Path) -> int:
    if not capture_dir.exists():
        return 0
    return sum(
        1 for p in capture_dir.iterdir()
        if p.is_file() and p.suffix.lower() in {".jpg", ".jpeg", ".png"}
    )


def _record_detection_result(result: DetectionResult) -> None:
    global _latest_result, _last_history_record_ts, _total_detection_events
    _latest_result = result

    if not result.detections:
        return

    now = time.monotonic()
    if (now - _last_history_record_ts) < _HISTORY_DEBOUNCE_SEC:
        return

    _last_history_record_ts = now
    top = result.detections[0]
    _total_detection_events += 1
    _detection_history.appendleft(
        {
            "id": _total_detection_events,
            "timestamp": datetime.now().strftime("%H:%M:%S"),
            "label": top.label,
            "confidence": round(float(top.confidence), 3),
            "count": len(result.detections),
            "backend": result.backend,
            "bbox": list(top.bbox),
        }
    )


def _process_frame_for_stream() -> tuple[bytes | None, DetectionResult | None]:
    """Lê o frame bruto mais recente, executa a IA (se ativa) e retorna JPEG."""
    frame = stream_manager.get_latest_frame()
    if frame is None:
        return None, None

    result = detector.detect(frame)
    _record_detection_result(result)

    if result.backend == "off":
        output_frame = frame
    else:
        telemetry = rover_bridge.telemetry
        output_frame = annotate_frame(
            frame,
            result,
            sonar_cm=telemetry.get("distance_cm"),
            obstacle=bool(telemetry.get("obstacle")),
            fps=stream_manager.fps,
        )

    success, buffer = cv2.imencode(".jpg", output_frame)
    if not success:
        return None, result
    return buffer.tobytes(), result


@asynccontextmanager
async def lifespan(app: FastAPI):
    CAPTURE_DIR.mkdir(parents=True, exist_ok=True)
    stream_manager.start()
    try:
        yield
    finally:
        await rover_bridge.close()
        stream_manager.stop()


app = FastAPI(title="Rover Inspeção de Pavimento", lifespan=lifespan)


async def mjpeg_generator(request: Request):
    """Gerador assíncrono que executa detecção, anota o frame e empacota MJPEG."""
    try:
        while stream_manager.is_running:
            if await request.is_disconnected():
                break

            jpeg_bytes, result = await asyncio.to_thread(_process_frame_for_stream)
            if result is not None:
                await rover_bridge.send_pothole_alert(len(result.detections))

            if jpeg_bytes is not None:
                yield (
                    b"--frame\r\n"
                    b"Content-Type: image/jpeg\r\n"
                    + f"Content-Length: {len(jpeg_bytes)}\r\n\r\n".encode("ascii")
                    + jpeg_bytes
                    + b"\r\n"
                )

            await asyncio.sleep(0.03)
    except asyncio.CancelledError:
        return


@app.get("/video_feed")
async def video_feed(request: Request):
    return StreamingResponse(
        mjpeg_generator(request),
        media_type="multipart/x-mixed-replace; boundary=frame",
    )


@app.get("/api/status")
async def get_status():
    return {
        "mock_mode": settings.mock_mode,
        "stream_url": settings.esp32_stream_url,
        "ws_url": settings.esp32_ws_url,
        "stream_running": stream_manager.is_running,
        "stream_connected": stream_manager.is_connected,
        "esp32_ws_connected": rover_bridge.is_connected,
        "total_captures": _count_captured_images(CAPTURE_DIR),
        "fps": round(stream_manager.fps, 1),
        "detector_mode": detector.mode,
        "detector_active": detector.active_backend,
        "model_loaded": detector.model_loaded,
        "model_error": detector.model_error,
        "class_names": detector.class_names,
        "confidence_threshold": detector.confidence_threshold,
        "inference_ms": round(_latest_result.inference_ms, 2),
        "current_detections_count": len(_latest_result.detections),
        "telemetry": rover_bridge.telemetry,
    }


@app.get("/api/detections")
async def get_detections():
    return {
        "detector_mode": detector.mode,
        "detector_active": detector.active_backend,
        "model_loaded": detector.model_loaded,
        "class_names": detector.class_names,
        "confidence_threshold": detector.confidence_threshold,
        "inference_ms": round(_latest_result.inference_ms, 2),
        "current": [d.to_dict() for d in _latest_result.detections],
        "history": list(_detection_history),
        "total_events": _total_detection_events,
    }


@app.post("/api/detector/config")
async def update_detector_config(payload: DetectorConfigUpdate):
    detector.set_config(
        mode=payload.mode,
        confidence_threshold=payload.confidence_threshold,
    )
    return {
        "status": "ok",
        "detector_mode": detector.mode,
        "detector_active": detector.active_backend,
        "model_loaded": detector.model_loaded,
        "class_names": detector.class_names,
        "confidence_threshold": detector.confidence_threshold,
    }


@app.post("/api/detector/reload")
async def reload_detector_model():
    """Recarrega ai/models/pavement_yolov8n.onnx do disco sem reiniciar o servidor."""
    loaded = await asyncio.to_thread(detector.reload_model)
    return {
        "status": "ok" if loaded else "fallback",
        "detector_mode": detector.mode,
        "detector_active": detector.active_backend,
        "model_loaded": detector.model_loaded,
        "model_error": detector.model_error,
        "class_names": detector.class_names,
    }


@app.post("/api/detect/image")
async def detect_uploaded_image(request: Request, annotate: bool = False):
    """Testa o detector em uma imagem JPEG/PNG enviada no corpo da requisição (sem precisar da ESP32)."""
    raw_bytes = await request.body()
    if not raw_bytes:
        raise HTTPException(status_code=400, detail="Corpo da requisição vazio; envie os bytes da imagem.")

    import numpy as np
    from fastapi.responses import Response

    arr = np.frombuffer(raw_bytes, dtype=np.uint8)
    frame = cv2.imdecode(arr, cv2.IMREAD_COLOR)
    if frame is None:
        raise HTTPException(status_code=400, detail="Imagem inválida ou formato não suportado.")

    result = await asyncio.to_thread(detector.detect, frame)
    if annotate:
        annotated = annotate_frame(frame, result)
        ok, buf = cv2.imencode(".jpg", annotated)
        if not ok:
            raise HTTPException(status_code=500, detail="Falha ao codificar imagem anotada.")
        return Response(content=buf.tobytes(), media_type="image/jpeg")

    return {
        "backend": result.backend,
        "inference_ms": round(result.inference_ms, 2),
        "count": len(result.detections),
        "detections": [d.to_dict() for d in result.detections],
    }


@app.delete("/api/detections/history")
async def clear_detections_history():
    global _total_detection_events
    _detection_history.clear()
    _total_detection_events = 0
    return {"status": "ok"}


@app.post("/api/sonar/obstacle_stop")
async def set_sonar_obstacle_stop(payload: ObstacleStopUpdate):
    sent = await rover_bridge.set_obstacle_stop(payload.enabled)
    return {
        "status": "ok",
        "enabled": payload.enabled,
        "sent": sent,
    }


@app.get("/api/captures")
async def list_captures():
    return {
        "capture_dir": str(CAPTURE_DIR.relative_to(PROJECT_ROOT)) if CAPTURE_DIR.is_relative_to(PROJECT_ROOT) else str(CAPTURE_DIR),
        "total_captures": _count_captured_images(CAPTURE_DIR),
    }


@app.post("/api/capture")
async def capture_frame():
    # Salva sempre o frame BRUTO (sem bounding boxes) para manter o dataset limpo
    frame = stream_manager.get_latest_frame()
    if frame is None:
        raise HTTPException(status_code=503, detail="Nenhum frame disponível para captura.")

    CAPTURE_DIR.mkdir(parents=True, exist_ok=True)
    timestamp = datetime.now().strftime("%Y%m%d_%H%M%S_%f")
    filename = f"frame_{timestamp}.jpg"
    output_path = CAPTURE_DIR / filename

    success = await asyncio.to_thread(cv2.imwrite, str(output_path), frame)
    if not success:
        raise HTTPException(status_code=500, detail="Falha ao gravar imagem capturada em disco.")

    return {
        "status": "ok",
        "filename": filename,
        "path": str(output_path.relative_to(PROJECT_ROOT)) if output_path.is_relative_to(PROJECT_ROOT) else str(output_path),
        "total_captures": _count_captured_images(CAPTURE_DIR),
    }


@app.websocket("/ws/control")
async def websocket_control(websocket: WebSocket):
    await websocket.accept()
    try:
        while True:
            data = await websocket.receive_json()
            if not isinstance(data, dict):
                continue
            left = data.get("left", 0)
            right = data.get("right", 0)
            await rover_bridge.send_command(left, right)
    except WebSocketDisconnect:
        # Segurança: se o operador fechar a aba ou perder conexão com o servidor, pare os motores
        await rover_bridge.send_command(0, 0)


app.mount("/", StaticFiles(directory=str(FRONTEND_DIR), html=True), name="frontend")
