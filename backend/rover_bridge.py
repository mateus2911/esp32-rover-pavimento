import asyncio
import json
import time
from typing import Any
import websockets
from websockets.protocol import State


class RoverBridge:
    """Ponte bidirecional entre o FastAPI e o servidor WebSocket da ESP32-S3 (porta 82)."""

    def __init__(
        self,
        simulation_mode: bool = True,
        esp32_ws_url: str = "ws://192.168.4.1:82",
        connect_timeout: float = 2.0,
        reconnect_cooldown: float = 1.0,
    ):
        self.simulation_mode = simulation_mode
        self.esp32_ws_url = esp32_ws_url
        self.connect_timeout = connect_timeout
        self.reconnect_cooldown = reconnect_cooldown
        self._last_logged: tuple[int, int] | None = None
        self._ws: Any = None
        self._ws_lock: asyncio.Lock | None = None
        self._recv_task: asyncio.Task[Any] | None = None
        self._connection_error_logged = False
        self._last_failed_connect_ts: float = 0.0
        self._last_potholes_sent: int | None = None
        self._telemetry: dict[str, Any] = {
            "distance_cm": None,
            "obstacle": False,
            "obstacle_stop": False,
            "obstacle_stop_enabled": True,
            "camera_ok": simulation_mode,
            "psram": None,
        }

    @property
    def is_connected(self) -> bool:
        return not self.simulation_mode and self._is_ws_open(self._ws)

    @property
    def telemetry(self) -> dict[str, Any]:
        return dict(self._telemetry)

    def _get_lock(self) -> asyncio.Lock:
        if self._ws_lock is None:
            self._ws_lock = asyncio.Lock()
        return self._ws_lock

    @staticmethod
    def _is_ws_open(ws: Any) -> bool:
        if ws is None:
            return False
        state = getattr(ws, "state", None)
        if state is not None:
            return state is State.OPEN
        open_attr = getattr(ws, "open", None)
        if open_attr is not None:
            return bool(open_attr)
        return True

    @staticmethod
    def clamp_pwm(value: int) -> int:
        try:
            int_value = int(value)
        except (TypeError, ValueError):
            return 0
        return max(-255, min(255, int_value))

    def handle_incoming_message(self, raw_message: str | bytes) -> None:
        """Processa mensagens JSON de telemetria enviadas pela ESP32-S3."""
        try:
            text = raw_message.decode("utf-8") if isinstance(raw_message, bytes) else raw_message
            data = json.loads(text)
            if not isinstance(data, dict):
                return
            if data.get("type") == "telemetry" or "distance_cm" in data:
                for key in (
                    "distance_cm",
                    "obstacle",
                    "obstacle_stop",
                    "obstacle_stop_enabled",
                    "camera_ok",
                    "psram",
                ):
                    if key in data:
                        self._telemetry[key] = data[key]
        except Exception:
            pass

    async def _recv_loop(self, ws: Any) -> None:
        try:
            while self._is_ws_open(ws):
                message = await ws.recv()
                self.handle_incoming_message(message)
        except asyncio.CancelledError:
            return
        except Exception:
            return

    async def _ensure_connected(self) -> Any:
        if self._is_ws_open(self._ws):
            return self._ws

        await self._discard_connection()
        self._ws = await websockets.connect(
            self.esp32_ws_url,
            open_timeout=self.connect_timeout,
            close_timeout=self.connect_timeout,
            ping_interval=None,
        )
        self._connection_error_logged = False
        if hasattr(self._ws, "recv"):
            self._recv_task = asyncio.create_task(self._recv_loop(self._ws))
        return self._ws

    async def _discard_connection(self) -> None:
        if self._recv_task is not None:
            self._recv_task.cancel()
            try:
                await self._recv_task
            except (asyncio.CancelledError, Exception):
                pass
            finally:
                self._recv_task = None

        if self._ws is not None:
            try:
                await self._ws.close()
            except Exception:
                pass
            finally:
                self._ws = None

    async def close(self) -> None:
        """Fecha a conexão WebSocket persistente com a ESP32-S3."""
        async with self._get_lock():
            await self._discard_connection()

    async def _send_json_raw(self, payload: dict[str, Any]) -> bool:
        message = json.dumps(payload)
        async with self._get_lock():
            if (
                not self._is_ws_open(self._ws)
                and self._last_failed_connect_ts > 0.0
                and (time.monotonic() - self._last_failed_connect_ts) < self.reconnect_cooldown
            ):
                return False

            for attempt in range(2):
                try:
                    ws = await self._ensure_connected()
                    await ws.send(message)
                    self._connection_error_logged = False
                    self._last_failed_connect_ts = 0.0
                    return True
                except Exception as exc:
                    await self._discard_connection()
                    if attempt == 1:
                        self._last_failed_connect_ts = time.monotonic()
                        if not self._connection_error_logged:
                            print(f"[AVISO ESP32] Falha ao enviar comando: {exc}")
                            self._connection_error_logged = True
        return False

    async def send_command(self, left: int, right: int) -> dict[str, int]:
        safe_left = self.clamp_pwm(left)
        safe_right = self.clamp_pwm(right)
        payload = {"left": safe_left, "right": safe_right}

        if self.simulation_mode:
            # Imprime no terminal apenas quando os valores mudarem (evita poluir o log a cada 150ms)
            if (safe_left, safe_right) != self._last_logged:
                print(f"[SIMULAÇÃO MOTOR] Enviando para ESP32: {payload}")
                self._last_logged = (safe_left, safe_right)
            return payload

        await self._send_json_raw(payload)
        return payload

    async def send_pothole_alert(self, count: int) -> None:
        """Envia contagem atual de buracos detectados para exibição no display OLED da ESP32-S3."""
        safe_count = max(0, int(count))
        if safe_count == self._last_potholes_sent:
            return
        self._last_potholes_sent = safe_count

        if self.simulation_mode or not self.is_connected:
            return
        await self._send_json_raw({"potholes": safe_count})

    async def set_obstacle_stop(self, enabled: bool) -> bool:
        """Habilita ou desabilita o freio frontal automático do sonar na ESP32-S3."""
        self._telemetry["obstacle_stop_enabled"] = bool(enabled)
        if self.simulation_mode:
            return True
        return await self._send_json_raw({"obstacle_stop": 1 if enabled else 0})
