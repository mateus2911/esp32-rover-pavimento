import threading
import time
import urllib.request
from typing import Any
import cv2
import numpy as np


class HttpMjpegCapture:
    """
    Leitor HTTP MJPEG direto com timeout curto de socket.
    Evita os travamentos de 30s do demuxer FFmpeg do OpenCV em streams chunked
    da ESP32-S3 e extrai cada frame JPEG pelos marcadores SOI (FFD8) / EOI (FFD9).
    """

    _MAX_BUFFER_BYTES = 512 * 1024

    def __init__(self, url: str, timeout: float = 3.0):
        self.url = url
        self.timeout = timeout
        self._resp: Any = None
        self._buf = bytearray()
        self._opened = False
        self._open()

    def _open(self) -> None:
        try:
            req = urllib.request.Request(
                self.url,
                headers={"User-Agent": "RoverPavimentoBackend/1.0", "Connection": "keep-alive"},
            )
            self._resp = urllib.request.urlopen(req, timeout=self.timeout)
            self._opened = True
        except Exception:
            self._resp = None
            self._opened = False

    def isOpened(self) -> bool:
        return self._opened and self._resp is not None

    def set(self, prop: int, value: float) -> bool:
        return True

    def read(self) -> tuple[bool, np.ndarray | None]:
        if not self.isOpened():
            return False, None

        deadline = time.monotonic() + self.timeout
        try:
            while time.monotonic() < deadline:
                soi = self._buf.find(b"\xff\xd8")
                if soi != -1:
                    if soi > 0:
                        del self._buf[:soi]
                    eoi = self._buf.find(b"\xff\xd9", 2)
                    if eoi != -1:
                        jpg_bytes = bytes(self._buf[: eoi + 2])
                        del self._buf[: eoi + 2]
                        arr = np.frombuffer(jpg_bytes, dtype=np.uint8)
                        frame = cv2.imdecode(arr, cv2.IMREAD_COLOR)
                        if frame is not None:
                            return True, frame
                        continue

                chunk = self._resp.read(4096)
                if not chunk:
                    self.release()
                    return False, None
                self._buf.extend(chunk)
                if len(self._buf) > self._MAX_BUFFER_BYTES:
                    # Descarta lixo acumulado se não houver JPEG válido
                    self._buf.clear()
        except Exception:
            self.release()
            return False, None

        return False, None

    def release(self) -> None:
        self._opened = False
        if self._resp is not None:
            try:
                self._resp.close()
            except Exception:
                pass
            self._resp = None
        self._buf.clear()


class VideoStreamManager:
    def __init__(
        self,
        simulation_mode: bool = True,
        stream_url: str = "http://192.168.4.1:81/stream",
        reconnect_delay: float = 1.0,
        max_failures_before_reconnect: int = 3,
        read_timeout: float = 3.0,
        use_http_mjpeg: bool = True,
        rotation: int = 0,
    ):
        self.simulation_mode = simulation_mode
        self.stream_url = stream_url
        self.reconnect_delay = reconnect_delay
        self.max_failures_before_reconnect = max_failures_before_reconnect
        self.read_timeout = read_timeout
        self.use_http_mjpeg = use_http_mjpeg
        self.rotation = rotation % 360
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

    def _open_capture(self) -> Any | None:
        """Abre o stream MJPEG da ESP32-S3 (HTTP direto com timeout curto ou fallback OpenCV)."""
        if self.use_http_mjpeg and self.stream_url.lower().startswith(("http://", "https://")):
            cap = HttpMjpegCapture(self.stream_url, timeout=self.read_timeout)
            if not cap.isOpened():
                cap.release()
                return None
            return cap

        cap = cv2.VideoCapture(self.stream_url)
        if not cap.isOpened():
            cap.release()
            return None
        cap.set(cv2.CAP_PROP_BUFFERSIZE, 1)
        return cap

    def _apply_rotation(self, frame: np.ndarray) -> np.ndarray:
        if self.rotation == 90:
            return cv2.rotate(frame, cv2.ROTATE_90_CLOCKWISE)
        if self.rotation == 180:
            return cv2.rotate(frame, cv2.ROTATE_180)
        if self.rotation == 270:
            return cv2.rotate(frame, cv2.ROTATE_90_COUNTERCLOCKWISE)
        return frame

    def _clear_latest_frame(self) -> None:
        with self._lock:
            self._latest_frame = None

    def _update_loop(self) -> None:
        """Loop executado em thread separada para manter apenas o frame mais recente."""
        frame_count = 0
        consecutive_failures = 0
        cap: Any | None = None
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
                        self._clear_latest_frame()
                        self._stop_event.wait(timeout=self.reconnect_delay)
                        continue
                    consecutive_failures = 0

                ret, frame = cap.read()
                if not ret or frame is None:
                    consecutive_failures += 1
                    if consecutive_failures >= self.max_failures_before_reconnect or not cap.isOpened():
                        cap.release()
                        cap = None
                        consecutive_failures = 0
                        self._stream_connected = False
                        self._fps = 0.0
                        self._clear_latest_frame()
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
                rotated = self._apply_rotation(frame)
                with self._lock:
                    self._latest_frame = rotated.copy()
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
