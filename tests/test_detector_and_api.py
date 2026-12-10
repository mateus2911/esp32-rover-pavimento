import time
import cv2
import numpy as np
from fastapi.testclient import TestClient

from backend import main
from backend.camera_stream import VideoStreamManager
from backend.detector import PotholeDetector, annotate_frame
from backend.rover_bridge import RoverBridge


def test_opencv_detector_finds_simulated_pothole_and_ignores_clean_road():
    detector = PotholeDetector(model_path=None, mode="opencv", confidence_threshold=0.35)
    assert detector.active_backend == "opencv"

    # Frame simulado com buraco visível (frame 30 posiciona o buraco no centro da ROI)
    sim = VideoStreamManager(simulation_mode=True)
    pothole_frame = sim._generate_simulated_frame(30)
    res_pothole = detector.detect(pothole_frame)
    assert res_pothole.backend == "opencv"
    assert len(res_pothole.detections) >= 1
    assert res_pothole.detections[0].label == "buraco"
    assert res_pothole.detections[0].confidence >= 0.35

    # Estrada limpa uniforme não deve disparar falsos positivos
    clean_road = np.full((240, 320, 3), 130, dtype=np.uint8)
    res_clean = detector.detect(clean_road)
    assert res_clean.detections == []


def test_detector_off_mode_and_annotate_does_not_mutate_raw():
    detector = PotholeDetector(model_path=None, mode="off")
    assert detector.active_backend == "off"

    frame = np.full((240, 320, 3), 120, dtype=np.uint8)
    raw_copy = frame.copy()
    res = detector.detect(frame)
    assert res.backend == "off"
    assert res.detections == []

    annotated = annotate_frame(frame, res, sonar_cm=42.5, obstacle=False, fps=20.0)
    assert annotated.shape == frame.shape
    assert np.array_equal(frame, raw_copy)


def test_yolo_onnx_postprocess_decodes_and_applies_nms():
    # Simula saída YOLOv8/YOLO11 (1, 4+2, 3): 2 caixas sobrepostas de 'buraco' e 1 abaixo do limiar
    raw = np.zeros((1, 6, 3), dtype=np.float32)
    # Candidato 0: buraco em (160, 120), w=80, h=50, conf=0.88
    raw[0, :, 0] = [160.0, 160.0, 80.0, 50.0, 0.88, 0.05]
    # Candidato 1: caixa quase idêntica (deve ser suprimida pelo NMS), conf=0.72
    raw[0, :, 1] = [162.0, 161.0, 78.0, 48.0, 0.72, 0.04]
    # Candidato 2: confiança baixa (deve ser descartada)
    raw[0, :, 2] = [50.0, 50.0, 30.0, 30.0, 0.12, 0.10]

    dets = PotholeDetector.postprocess_yolo_output(
        raw_output=raw,
        orig_shape=(240, 320),
        scale=1.0,
        pad=(0.0, 40.0),
        conf_threshold=0.45,
        iou_threshold=0.45,
        class_names=["buraco", "rachadura"],
    )
    assert len(dets) == 1
    assert dets[0].label == "buraco"
    assert abs(dets[0].confidence - 0.88) < 1e-3
    assert dets[0].bbox == (120, 95, 200, 145)


def test_rover_bridge_parses_esp32s3_telemetry():
    bridge = RoverBridge(simulation_mode=True)
    bridge.handle_incoming_message(
        '{"type":"telemetry","distance_cm":18.4,"obstacle":true,"obstacle_stop":false,'
        '"obstacle_stop_enabled":true,"camera_ok":true,"psram":true}'
    )
    tel = bridge.telemetry
    assert tel["distance_cm"] == 18.4
    assert tel["obstacle"] is True
    assert tel["obstacle_stop"] is False
    assert tel["camera_ok"] is True
    assert tel["psram"] is True


def test_detector_and_sonar_api_endpoints():
    with TestClient(main.app) as client:
        # Atualiza configuração do detector
        cfg_resp = client.post(
            "/api/detector/config",
            json={"mode": "opencv", "confidence_threshold": 0.40},
        )
        assert cfg_resp.status_code == 200
        cfg_data = cfg_resp.json()
        assert cfg_data["detector_mode"] == "opencv"
        assert cfg_data["detector_active"] == "opencv"
        assert cfg_data["confidence_threshold"] == 0.40

        # Aguarda um frame e força um passo do pipeline anotado
        deadline = time.time() + 2.0
        while main.stream_manager.get_latest_frame() is None and time.time() < deadline:
            time.sleep(0.05)

        jpeg, res = main._process_frame_for_stream()
        assert jpeg is not None
        assert res is not None

        det_resp = client.get("/api/detections")
        assert det_resp.status_code == 200
        det_payload = det_resp.json()
        assert det_payload["detector_active"] == "opencv"
        assert isinstance(det_payload["current"], list)
        assert isinstance(det_payload["history"], list)

        # Limpa histórico
        del_resp = client.delete("/api/detections/history")
        assert del_resp.status_code == 200
        assert client.get("/api/detections").json()["total_events"] == 0

        # Toggle freio sonar
        sonar_resp = client.post("/api/sonar/obstacle_stop", json={"enabled": False})
        assert sonar_resp.status_code == 200
        assert sonar_resp.json()["enabled"] is False
        assert client.get("/api/status").json()["telemetry"]["obstacle_stop_enabled"] is False

        # Restaura padrões
        client.post("/api/detector/config", json={"mode": "auto", "confidence_threshold": 0.40})
        client.post("/api/sonar/obstacle_stop", json={"enabled": True})


def test_detector_reload_and_detect_image_endpoints():
    with TestClient(main.app) as client:
        # Recarrega modelo em disco sem erro (funciona com ou sem .onnx presente)
        reload_resp = client.post("/api/detector/reload")
        assert reload_resp.status_code == 200
        reload_data = reload_resp.json()
        assert reload_data["status"] in ("ok", "fallback")
        assert isinstance(reload_data["class_names"], list)

        # Força modo opencv para teste determinístico em frame simulado com buraco
        client.post("/api/detector/config", json={"mode": "opencv", "confidence_threshold": 0.35})
        sim = VideoStreamManager(simulation_mode=True)
        frame = sim._generate_simulated_frame(30)
        ok, buf = cv2.imencode(".jpg", frame)
        assert ok

        # Modo JSON
        json_resp = client.post(
            "/api/detect/image",
            content=buf.tobytes(),
            headers={"Content-Type": "image/jpeg"},
        )
        assert json_resp.status_code == 200
        payload = json_resp.json()
        assert payload["backend"] == "opencv"
        assert payload["count"] >= 1
        assert payload["detections"][0]["label"] == "buraco"

        # Modo imagem anotada (?annotate=true)
        img_resp = client.post(
            "/api/detect/image?annotate=true",
            content=buf.tobytes(),
            headers={"Content-Type": "image/jpeg"},
        )
        assert img_resp.status_code == 200
        assert img_resp.headers["content-type"].startswith("image/jpeg")
        decoded = cv2.imdecode(np.frombuffer(img_resp.content, dtype=np.uint8), cv2.IMREAD_COLOR)
        assert decoded is not None and decoded.shape == frame.shape

        # Corpo vazio retorna 400
        bad_resp = client.post("/api/detect/image", content=b"")
        assert bad_resp.status_code == 400

        # Restaura padrão
        client.post("/api/detector/config", json={"mode": "auto", "confidence_threshold": 0.40})

