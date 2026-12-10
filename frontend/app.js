const statusBadge = document.getElementById("ws-status");
const modeBadge = document.getElementById("mode-badge");
const aiBadge = document.getElementById("ai-badge");
const potholeAlert = document.getElementById("pothole-alert");
const motorReadout = document.getElementById("motor-readout");
const sonarReadout = document.getElementById("sonar-readout");
const perfReadout = document.getElementById("perf-readout");
const speedSlider = document.getElementById("speed-slider");
const speedValue = document.getElementById("speed-value");
const estopBtn = document.getElementById("btn-estop");
const snapBtn = document.getElementById("btn-snap");
const captureToggle = document.getElementById("toggle-capture");
const captureModeBadge = document.getElementById("capture-mode-badge");
const captureCount = document.getElementById("capture-count");
const captureStatus = document.getElementById("capture-status");
const detectorModeSelect = document.getElementById("detector-mode");
const confSlider = document.getElementById("conf-slider");
const confValue = document.getElementById("conf-value");
const aiModelState = document.getElementById("ai-model-state");
const faultsList = document.getElementById("faults-list");
const faultsTotal = document.getElementById("faults-total");
const clearFaultsBtn = document.getElementById("btn-clear-faults");
const reloadModelBtn = document.getElementById("btn-reload-model");
const sonarBrakeToggle = document.getElementById("toggle-sonar-brake");
const sonarBrakeBadge = document.getElementById("sonar-brake-badge");

// Captura 3 imagens por segundo quando a chave estiver ativada (~333 ms)
const CAPTURE_RATE_HZ = 3;
const CAPTURE_INTERVAL_MS = 1000 / CAPTURE_RATE_HZ;

// Estado das teclas pressionadas no momento
const keysPressed = { w: false, a: false, s: false, d: false };
let captureIntervalId = null;
let isCapturing = false;
let configSynced = false;

// Conexão WebSocket com o backend FastAPI
const wsProtocol = window.location.protocol === "https:" ? "wss:" : "ws:";
const ws = new WebSocket(`${wsProtocol}//${window.location.host}/ws/control`);

ws.onopen = () => {
  statusBadge.textContent = "WS Conectado";
  statusBadge.className = "badge connected";
};

ws.onclose = () => {
  statusBadge.textContent = "WS Desconectado";
  statusBadge.className = "badge disconnected";
};

speedSlider.addEventListener("input", () => {
  speedValue.textContent = speedSlider.value;
});

function calculateMotorSpeeds(keys, maxSpeed) {
  const throttle = (keys.w ? maxSpeed : 0) - (keys.s ? maxSpeed : 0);
  const turn = (keys.d ? maxSpeed : 0) - (keys.a ? maxSpeed : 0);

  const clamp = (value) => Math.max(-255, Math.min(255, value));
  const left = clamp(throttle + turn);
  const right = clamp(throttle - turn);

  return { left: Math.round(left), right: Math.round(right) };
}

function sendCommand(left, right) {
  motorReadout.textContent = `L: ${left} | R: ${right}`;
  if (ws.readyState === WebSocket.OPEN) {
    ws.send(JSON.stringify({ left, right }));
  }
}

function triggerEmergencyStop() {
  for (const key of Object.keys(keysPressed)) {
    keysPressed[key] = false;
  }
  document.querySelectorAll(".btn-dir").forEach((btn) => {
    btn.classList.remove("active");
  });
  sendCommand(0, 0);
}

function formatPhotoCount(total) {
  return `${total} ${total === 1 ? "foto" : "fotos"}`;
}

function updateSonarReadout(telemetry) {
  if (!telemetry || telemetry.distance_cm === null || telemetry.distance_cm === undefined) {
    sonarReadout.textContent = "livre / --";
    sonarReadout.className = "";
    return;
  }

  const dist = Number(telemetry.distance_cm).toFixed(1);
  if (telemetry.obstacle_stop) {
    sonarReadout.textContent = `${dist} cm (BLOQUEADO)`;
    sonarReadout.className = "sonar-stop";
  } else if (telemetry.obstacle) {
    sonarReadout.textContent = `${dist} cm (ALERTA)`;
    sonarReadout.className = "sonar-warn";
  } else {
    sonarReadout.textContent = `${dist} cm`;
    sonarReadout.className = "";
  }
}

function renderFaultsList(data) {
  const total = data.total_events ?? 0;
  faultsTotal.textContent = `${total} ${total === 1 ? "evento" : "eventos"}`;

  const currentCount = (data.current ?? []).length;
  if (currentCount > 0) {
    const top = data.current[0];
    const lbl = String(top.label || "falha").toUpperCase();
    potholeAlert.textContent = `${lbl} DETECTADO (${Math.round(top.confidence * 100)}%)`;
    potholeAlert.className = "badge alert-danger";
  } else {
    potholeAlert.textContent = "Pista Normal";
    potholeAlert.className = "badge alert-ok";
  }

  const history = data.history ?? [];
  if (history.length === 0) {
    faultsList.innerHTML = `<li class="fault-empty">Nenhuma falha registrada ainda.</li>`;
    return;
  }

  faultsList.innerHTML = history
    .slice(0, 20)
    .map((item) => {
      const confPct = Math.round((item.confidence ?? 0) * 100);
      const countTag = item.count > 1 ? ` (${item.count}x)` : "";
      return `
        <li class="fault-item">
          <span class="fault-label">#${item.id} ${item.label}${countTag} — ${confPct}%</span>
          <span class="fault-meta">${item.timestamp} · ${(item.backend || "").toUpperCase()}</span>
        </li>
      `;
    })
    .join("");
}

async function refreshStatusAndDetections() {
  try {
    const [statusResp, detResp] = await Promise.all([
      fetch("/api/status"),
      fetch("/api/detections"),
    ]);

    if (statusResp.ok) {
      const data = await statusResp.json();
      captureCount.textContent = formatPhotoCount(data.total_captures ?? 0);

      if (data.mock_mode) {
        modeBadge.textContent = "Modo Simulação";
        modeBadge.className = "badge mode-sim";
      } else if (data.stream_connected && data.esp32_ws_connected) {
        modeBadge.textContent = "ESP32-S3 Conectada";
        modeBadge.className = "badge mode-real-ok";
      } else {
        const cam = data.stream_connected ? "OV7670 OK" : "Sem Câm";
        const wsState = data.esp32_ws_connected ? "Motores OK" : "Sem Motores";
        modeBadge.textContent = `ESP32-S3 (${cam} | ${wsState})`;
        modeBadge.className = "badge mode-real-wait";
      }

      const activeBackend = (data.detector_active || "off").toUpperCase();
      aiBadge.textContent = `IA: ${activeBackend}`;
      aiBadge.className = activeBackend === "OFF" ? "badge ai-off" : "badge ai-active";
      if (data.model_loaded) {
        const classes = Array.isArray(data.class_names) && data.class_names.length
          ? ` (${data.class_names.join(", ")})`
          : "";
        aiModelState.textContent = `ONNX OK${classes}`;
        aiModelState.title = "Modelo ONNX carregado e ativo.";
      } else {
        aiModelState.textContent = "Sem .onnx (OpenCV)";
        aiModelState.title = data.model_error || "Arquivo .onnx não encontrado.";
      }

      const fps = Number(data.fps ?? 0).toFixed(1);
      const inf = Number(data.inference_ms ?? 0).toFixed(1);
      perfReadout.textContent = `${fps} FPS | ${inf} ms`;

      updateSonarReadout(data.telemetry);

      if (!configSynced) {
        detectorModeSelect.value = data.detector_mode || "auto";
        const pct = Math.round((data.confidence_threshold ?? 0.40) * 100);
        confSlider.value = String(pct);
        confValue.textContent = `${pct}%`;
        const brakeEnabled = data.telemetry?.obstacle_stop_enabled ?? true;
        sonarBrakeToggle.checked = Boolean(brakeEnabled);
        sonarBrakeBadge.textContent = brakeEnabled ? "ATIVO" : "DESLIGADO";
        sonarBrakeBadge.className = brakeEnabled ? "capture-badge on" : "capture-badge off";
        configSynced = true;
      }
    }

    if (detResp.ok) {
      const detData = await detResp.json();
      renderFaultsList(detData);
    }
  } catch {
    // Silencioso caso o servidor esteja reiniciando
  }
}

async function applyDetectorConfig() {
  const mode = detectorModeSelect.value;
  const threshold = Number(confSlider.value) / 100;
  confValue.textContent = `${confSlider.value}%`;

  try {
    await fetch("/api/detector/config", {
      method: "POST",
      headers: { "Content-Type": "application/json" },
      body: JSON.stringify({ mode, confidence_threshold: threshold }),
    });
    await refreshStatusAndDetections();
  } catch {
    // Ignora falha transitória
  }
}

async function reloadDetectorModel() {
  if (!reloadModelBtn) return;
  reloadModelBtn.disabled = true;
  reloadModelBtn.textContent = "Recarregando...";
  try {
    await fetch("/api/detector/reload", { method: "POST" });
    await refreshStatusAndDetections();
  } catch {
    // Ignora falha transitória
  } finally {
    reloadModelBtn.disabled = false;
    reloadModelBtn.textContent = "Recarregar Modelo (.onnx)";
  }
}

async function applySonarBrake() {
  const enabled = sonarBrakeToggle.checked;
  sonarBrakeBadge.textContent = enabled ? "ATIVO" : "DESLIGADO";
  sonarBrakeBadge.className = enabled ? "capture-badge on" : "capture-badge off";
  try {
    await fetch("/api/sonar/obstacle_stop", {
      method: "POST",
      headers: { "Content-Type": "application/json" },
      body: JSON.stringify({ enabled }),
    });
  } catch {
    // Ignora falha transitória
  }
}

async function clearFaultsHistory() {
  try {
    await fetch("/api/detections/history", { method: "DELETE" });
    await refreshStatusAndDetections();
  } catch {
    // Ignora falha transitória
  }
}

async function requestCapture(prefixLabel) {
  if (isCapturing) return;
  isCapturing = true;

  try {
    const response = await fetch("/api/capture", { method: "POST" });
    const data = await response.json();
    if (!response.ok) {
      throw new Error(data.detail || "Erro ao capturar frame.");
    }
    captureCount.textContent = formatPhotoCount(data.total_captures);
    captureStatus.textContent = `${prefixLabel}: ${data.filename}`;
    captureStatus.className = "capture-status ok";
  } catch (err) {
    captureStatus.textContent = err.message || "Falha na captura.";
    captureStatus.className = "capture-status error";
  } finally {
    isCapturing = false;
  }
}

async function captureFrame() {
  if (!captureToggle.checked) return;
  await requestCapture("Capturando (3/s)");
}

async function captureSinglePhoto() {
  await requestCapture("Foto salva");
}

function updateCaptureLoop() {
  if (captureToggle.checked) {
    captureModeBadge.textContent = "GRAVANDO";
    captureModeBadge.className = "capture-badge on";
    if (captureIntervalId === null) {
      captureFrame();
      captureIntervalId = setInterval(captureFrame, CAPTURE_INTERVAL_MS);
    }
  } else {
    captureModeBadge.textContent = "DESLIGADA";
    captureModeBadge.className = "capture-badge off";
    if (captureIntervalId !== null) {
      clearInterval(captureIntervalId);
      captureIntervalId = null;
    }
    captureStatus.textContent = "Captura pausada. Ative a chave (ou pressione C) para retomar.";
    captureStatus.className = "capture-status";
  }
}

window.addEventListener("keydown", (e) => {
  if (e.target && ["INPUT", "SELECT", "TEXTAREA"].includes(e.target.tagName)) {
    return;
  }
  const key = e.key.toLowerCase();
  if (e.code === "Space") {
    e.preventDefault();
    triggerEmergencyStop();
    return;
  }
  if (key === "f" && !e.repeat) {
    captureSinglePhoto();
    return;
  }
  if (key === "c" && !e.repeat) {
    captureToggle.checked = !captureToggle.checked;
    updateCaptureLoop();
    return;
  }
  if (key in keysPressed && !keysPressed[key]) {
    keysPressed[key] = true;
    document.querySelector(`[data-key="${key}"]`)?.classList.add("active");
  }
});

window.addEventListener("keyup", (e) => {
  const key = e.key.toLowerCase();
  if (key in keysPressed) {
    keysPressed[key] = false;
    document.querySelector(`[data-key="${key}"]`)?.classList.remove("active");
  }
});

document.querySelectorAll(".btn-dir").forEach((btn) => {
  const key = btn.dataset.key;
  btn.addEventListener("pointerdown", () => { keysPressed[key] = true; });
  btn.addEventListener("pointerup", () => { keysPressed[key] = false; });
  btn.addEventListener("pointerleave", () => { keysPressed[key] = false; });
  btn.addEventListener("pointercancel", () => { keysPressed[key] = false; });
});

window.addEventListener("blur", triggerEmergencyStop);
estopBtn.addEventListener("click", triggerEmergencyStop);
snapBtn.addEventListener("click", captureSinglePhoto);
captureToggle.addEventListener("change", updateCaptureLoop);
detectorModeSelect.addEventListener("change", applyDetectorConfig);
confSlider.addEventListener("input", () => { confValue.textContent = `${confSlider.value}%`; });
confSlider.addEventListener("change", applyDetectorConfig);
sonarBrakeToggle.addEventListener("change", applySonarBrake);
clearFaultsBtn.addEventListener("click", clearFaultsHistory);
reloadModelBtn?.addEventListener("click", reloadDetectorModel);

refreshStatusAndDetections();
setInterval(refreshStatusAndDetections, 1000);

setInterval(() => {
  const maxSpeed = Number(speedSlider.value);
  const { left, right } = calculateMotorSpeeds(keysPressed, maxSpeed);
  sendCommand(left, right);
}, 150);
