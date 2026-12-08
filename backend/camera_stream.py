import threading
import time
import cv2
import numpy as np


class VideoStreamManager:
    def __init__(
        self,
        simulation_mode: bool = True,
        stream_url: str = "http://192.168.4.1:81/stream",
        reconnect_delay: float = 1.0,
        max_failures_before_reconnect: int = 5,
    ):
        self.simulation_mode = simulation_mode
        self.stream_url = stream_url
        self.reconnect_delay = reconnect_delay
        self.max_failures_before_reconnect = max_failures_before_reconnect
        self._latest_frame: np.ndarray | None = None
        self._lock = threading.Lock()
        self._running = False
        self._stop_event = threading.Event()
        self._thread: threading.Thread | None = None
        self._stream_connected = False
        self._fps = 0.0

    @property
    def is_running(self) -> bool:
        return self._running

    @property
    def is_connected(self) -> bool:
        return self._running and self._stream_connected

    @property
    def fps(self) -> float:
        return self._fps

    def start(self) -> None:
        """Inicia a thread em background para captura ou simulação contínua."""
        if self._running:
            return
        self._running = True
        self._stop_event.clear()
        self._thread = threading.Thread(target=self._update_loop, daemon=True)
        self._thread.start()

    def stop(self) -> None:
        self._running = False
        self._stream_connected = False
        self._fps = 0.0
        self._stop_event.set()
        if self._thread:
            self._thread.join(timeout=1.0)

    def _generate_simulated_frame(self, frame_count: int) -> np.ndarray:
        """
        Gera uma pista de asfalto sintética (QVGA 320x240) com um buraco simulado
        para validar o streaming e o detector de IA sem hardware conectado.
        """
        rng = np.random.default_rng(42)
        base = rng.integers(122, 138, size=(240, 320), dtype=np.uint8)
        img = cv2.cvtColor(base, cv2.COLOR_GRAY2BGR)

        # Faixas laterais da pista
        cv2.line(img, (24, 0), (24, 239), (180, 180, 170), 2)
        cv2.line(img, (296, 0), (296, 239), (180, 180, 170), 2)

        # Linha central tracejada em movimento
        offset = (frame_count * 4) % 40
        for y in range(-40 + offset, 240, 40):
            cv2.rectangle(img, (157, max(0, y)), (163, min(239, y + 20)), (195, 195, 165), -1)

        # Buraco simulado escuro e rugoso passando pela faixa de inspeção
        pothole_y = 60 + ((frame_count * 2) % 160)
        pothole_x = 160 + int(38 * np.sin(frame_count * 0.03))
        if 70 <= pothole_y <= 215:
            cv2.ellipse(img, (pothole_x, pothole_y), (34, 20), 8, 0, 360, (32, 30, 28), -1)
            cv2.ellipse(img, (pothole_x + 3, pothole_y + 2), (24, 13), 8, 0, 360, (18, 17, 16), -1)
            # Textura áspera interna (cascalho/borda quebrada)
            p_rng = np.random.default_rng(100 + (frame_count % 5))
            for _ in range(35):
                dx = int(p_rng.integers(-26, 27))
                dy = int(p_rng.integers(-14, 15))
                if (dx * dx) / (30 * 30) + (dy * dy) / (17 * 17) <= 1.0:
                    val = int(p_rng.integers(55, 115))
                    cv2.circle(img, (pothole_x + dx, pothole_y + dy), 1, (val, val, val), -1)

        cv2.putText(
            img,
            f"SIMULACAO | Frame: {frame_count}",
            (8, 22),
            cv2.FONT_HERSHEY_SIMPLEX,
            0.48,
            (245, 245, 245),
            1,
            cv2.LINE_AA,
        )

        return img

    def _open_capture(self) -> cv2.VideoCapture | None:
        """Abre o stream MJPEG da ESP32-S3 com buffer mínimo para reduzir latência."""
        cap = cv2.VideoCapture(self.stream_url)
        if not cap.isOpened():
            cap.release()
            return None
        cap.set(cv2.CAP_PROP_BUFFERSIZE, 1)
        return cap

    def _update_loop(self) -> None:
        """Loop executado em thread separada para manter apenas o frame mais recente."""
        frame_count = 0
        consecutive_failures = 0
        cap: cv2.VideoCapture | None = None
        last_ts = time.monotonic()

        try:
            while self._running:
                if self.simulation_mode:
                    frame = self._generate_simulated_frame(frame_count)
                    frame_count += 1
                    now = time.monotonic()
                    dt = now - last_ts
                    if dt > 0:
                        self._fps = 0.85 * self._fps + 0.15 * (1.0 / dt)
                    last_ts = now
                    with self._lock:
                        self._latest_frame = frame.copy()
                    self._stream_connected = True
                    self._stop_event.wait(timeout=1 / 30)  # Simula ~30 FPS
                    continue

                if cap is None or not cap.isOpened():
                    if cap is not None:
                        cap.release()
                    cap = self._open_capture()
                    if cap is None:
                        self._stream_connected = False
                        self._fps = 0.0
                        self._stop_event.wait(timeout=self.reconnect_delay)
                        continue
                    consecutive_failures = 0

                ret, frame = cap.read()
                if not ret or frame is None:
                    consecutive_failures += 1
                    if consecutive_failures >= self.max_failures_before_reconnect:
                        cap.release()
                        cap = None
                        consecutive_failures = 0
                        self._stream_connected = False
                        self._fps = 0.0
                        self._stop_event.wait(timeout=self.reconnect_delay)
                    else:
                        self._stop_event.wait(timeout=0.05)
                    continue

                consecutive_failures = 0
                self._stream_connected = True
                now = time.monotonic()
                dt = now - last_ts
                if dt > 0:
                    self._fps = 0.8 * self._fps + 0.2 * (1.0 / dt)
                last_ts = now
                with self._lock:
                    self._latest_frame = frame.copy()
        finally:
            if cap is not None:
                cap.release()

    def get_latest_frame(self) -> np.ndarray | None:
        """Retorna uma cópia do último frame bruto capturado."""
        with self._lock:
            if self._latest_frame is None:
                return None
            return self._latest_frame.copy()

    def get_jpeg_bytes(self) -> bytes | None:
        """Retorna o último frame codificado em JPEG para transmissão MJPEG."""
        frame = self.get_latest_frame()
        if frame is None:
            return None

        success, buffer = cv2.imencode(".jpg", frame)

        if success is True:
            return buffer.tobytes()
        return None
