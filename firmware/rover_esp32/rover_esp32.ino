#include <Arduino.h>
#include <WiFi.h>
#include <esp_wifi.h>
#include <WebSocketsServer.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "config.h"
#include "camera_stream.h"
#include "motor_control.h"
#include "oled_display.h"
#include "sonar_sensor.h"
#include "tinyml_detector.h"

static WebSocketsServer g_webSocket(CONTROL_WS_PORT);
static uint32_t g_lastCommandMs = 0;
static uint32_t g_lastTelemetryMs = 0;
static bool g_failsafeTripped = false;
static int g_potholesDetected = 0;
static char g_ipText[24] = "0.0.0.0";

static bool parseJsonIntField(const char *json, const char *fieldName, int &outValue) {
  char pattern[32];
  snprintf(pattern, sizeof(pattern), "\"%s\"", fieldName);

  const char *keyPos = strstr(json, pattern);
  if (keyPos == nullptr) {
    return false;
  }

  const char *colonPos = strchr(keyPos + strlen(pattern), ':');
  if (colonPos == nullptr) {
    return false;
  }

  const char *valStart = colonPos + 1;
  while (*valStart == ' ' || *valStart == '\t') {
    ++valStart;
  }

  if (strncmp(valStart, "true", 4) == 0) {
    outValue = 1;
    return true;
  }
  if (strncmp(valStart, "false", 5) == 0) {
    outValue = 0;
    return true;
  }

  char *endPtr = nullptr;
  long parsed = strtol(valStart, &endPtr, 10);
  if (endPtr == valStart) {
    return false;
  }

  outValue = static_cast<int>(parsed);
  return true;
}

static void applyMotorCommand(int left, int right) {
  // Segurança do sonar: se houver obstáculo muito próximo à frente, bloqueia avanço frontal,
  // mas permite ré ou giro sobre o eixo para desviar.
  if (sonarHasObstacleStop() && left > 0 && right > 0) {
    motorStop();
    return;
  }
  motorSetSpeeds(left, right);
}

static void broadcastTelemetry() {
  uint32_t now = millis();
  if ((now - g_lastTelemetryMs) < TELEMETRY_INTERVAL_MS) {
    return;
  }
  g_lastTelemetryMs = now;

  if (g_webSocket.connectedClients() == 0) {
    return;
  }

  char payload[640];
  float dist = sonarGetDistanceCm();
  TinyMlStatus ai = tinymlGetStatus();
  if (dist > 0.0f) {
    snprintf(
        payload,
        sizeof(payload),
        "{\"type\":\"telemetry\",\"cam_frames\":%u,\"distance_cm\":%.1f,\"obstacle\":%s,"
        "\"obstacle_stop\":%s,\"obstacle_stop_enabled\":%s,\"camera_ok\":%s,"
        "\"left\":%d,\"right\":%d,\"psram\":%s,"
        "\"ai_enabled\":%s,\"ai_ready\":%s,\"ai_fault\":%s,"
        "\"ai_prob\":%.3f,\"ai_raw\":%.3f,\"ai_threshold\":%.2f,"
        "\"ai_ms\":%u,\"ai_count\":%u,\"ai_events\":%u,\"ai_model\":\"%s\"}",
        static_cast<unsigned>(cameraGetFramesSent()),
        dist,
        sonarHasObstacleWarn() ? "true" : "false",
        sonarHasObstacleStop() ? "true" : "false",
        sonarIsObstacleStopEnabled() ? "true" : "false",
        cameraIsReady() ? "true" : "false",
        motorGetLeft(),
        motorGetRight(),
        psramFound() ? "true" : "false",
        ai.enabled ? "true" : "false",
        ai.ready ? "true" : "false",
        ai.faultDetected ? "true" : "false",
        ai.smoothProb,
        ai.rawProb,
        ai.threshold,
        static_cast<unsigned>(ai.inferenceMs),
        static_cast<unsigned>(ai.totalInferences),
        static_cast<unsigned>(ai.faultEvents),
        ai.modelName ? ai.modelName : ""
    );
  } else {
    snprintf(
        payload,
        sizeof(payload),
        "{\"type\":\"telemetry\",\"cam_frames\":%u,\"distance_cm\":null,\"obstacle\":false,"
        "\"obstacle_stop\":false,\"obstacle_stop_enabled\":%s,\"camera_ok\":%s,"
        "\"left\":%d,\"right\":%d,\"psram\":%s,"
        "\"ai_enabled\":%s,\"ai_ready\":%s,\"ai_fault\":%s,"
        "\"ai_prob\":%.3f,\"ai_raw\":%.3f,\"ai_threshold\":%.2f,"
        "\"ai_ms\":%u,\"ai_count\":%u,\"ai_events\":%u,\"ai_model\":\"%s\"}",
        static_cast<unsigned>(cameraGetFramesSent()),
        sonarIsObstacleStopEnabled() ? "true" : "false",
        cameraIsReady() ? "true" : "false",
        motorGetLeft(),
        motorGetRight(),
        psramFound() ? "true" : "false",
        ai.enabled ? "true" : "false",
        ai.ready ? "true" : "false",
        ai.faultDetected ? "true" : "false",
        ai.smoothProb,
        ai.rawProb,
        ai.threshold,
        static_cast<unsigned>(ai.inferenceMs),
        static_cast<unsigned>(ai.totalInferences),
        static_cast<unsigned>(ai.faultEvents),
        ai.modelName ? ai.modelName : ""
    );
  }

  g_webSocket.broadcastTXT(payload);
}

static void onWebSocketEvent(uint8_t num, WStype_t type, uint8_t *payload, size_t length) {
  switch (type) {
    case WStype_CONNECTED: {
      IPAddress ip = g_webSocket.remoteIP(num);
      Serial.printf("[WS] Cliente #%u conectado (%s)\n", num, ip.toString().c_str());
      g_lastCommandMs = millis();
      g_failsafeTripped = false;
      break;
    }

    case WStype_DISCONNECTED: {
      Serial.printf("[WS] Cliente #%u desconectado\n", num);
      if (g_webSocket.connectedClients() == 0) {
        motorStop();
        g_potholesDetected = 0;
      }
      break;
    }

    case WStype_TEXT: {
      if (payload == nullptr || length == 0) {
        return;
      }

      char msg[192];
      size_t copyLen = length < (sizeof(msg) - 1) ? length : (sizeof(msg) - 1);
      memcpy(msg, payload, copyLen);
      msg[copyLen] = '\0';

      bool handled = false;

      int left = 0;
      int right = 0;
      if (parseJsonIntField(msg, "left", left) && parseJsonIntField(msg, "right", right)) {
        if (left != motorGetLeft() || right != motorGetRight()) {
          Serial.printf("[MOTOR] L=%d R=%d\n", left, right);
        }
        applyMotorCommand(left, right);
        g_lastCommandMs = millis();
        g_failsafeTripped = false;
        handled = true;
      }

      int potholes = 0;
      if (parseJsonIntField(msg, "potholes", potholes)) {
        g_potholesDetected = potholes > 0 ? potholes : 0;
        handled = true;
      }

      int obstacleStop = 0;
      if (parseJsonIntField(msg, "obstacle_stop", obstacleStop)) {
        sonarSetObstacleStopEnabled(obstacleStop != 0);
        Serial.printf("[SONAR] Freio automático: %s\n", obstacleStop != 0 ? "ON" : "OFF");
        handled = true;
      }

      int aiThresholdPct = 0;
      if (parseJsonIntField(msg, "ai_threshold", aiThresholdPct)) {
        tinymlSetThreshold(static_cast<float>(aiThresholdPct) / 100.0f);
        Serial.printf("[TINYML] Limiar ajustado para %d%%\n", aiThresholdPct);
        handled = true;
      }

      if (!handled) {
        Serial.printf("[WS] JSON inválido ignorado: %s\n", msg);
      }
      break;
    }

    default:
      break;
  }
}

static void setupWifi() {
#if ROVER_WIFI_USE_AP
  WiFi.mode(WIFI_AP);
  IPAddress apIp(192, 168, 4, 1);
  IPAddress subnet(255, 255, 255, 0);
  WiFi.softAPConfig(apIp, apIp, subnet);

  if (!WiFi.softAP(WIFI_AP_SSID, WIFI_AP_PASS, WIFI_AP_CHANNEL, 0, WIFI_AP_MAX_CLIENTS)) {
    Serial.println("[ERRO] Falha ao iniciar rede Wi-Fi SoftAP!");
    snprintf(g_ipText, sizeof(g_ipText), "AP ERRO");
    return;
  }

  WiFi.setSleep(false);
  // Potência TX baixa (5 dBm) + beacon de 600 ms minimizam picos RF/corrente nos jumpers da OV7670
  WiFi.setTxPower(WIFI_POWER_5dBm);
  wifi_config_t apCfg = {};
  if (esp_wifi_get_config(WIFI_IF_AP, &apCfg) == ESP_OK) {
    apCfg.ap.beacon_interval = 600;
    esp_wifi_set_config(WIFI_IF_AP, &apCfg);
  }
  snprintf(g_ipText, sizeof(g_ipText), "%s", WiFi.softAPIP().toString().c_str());
  Serial.printf("[OK] SoftAP criado! SSID: %s | Senha: %s\n", WIFI_AP_SSID, WIFI_AP_PASS);
  Serial.printf("[OK] IP da ESP32-S3: %s\n", g_ipText);
#else
  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_STA_SSID, WIFI_STA_PASS);
  WiFi.setSleep(false);

  Serial.printf("[INFO] Conectando ao Wi-Fi %s", WIFI_STA_SSID);
  uint32_t startMs = millis();
  while (WiFi.status() != WL_CONNECTED && (millis() - startMs) < 20000) {
    delay(250);
    Serial.print(".");
  }
  Serial.println();

  if (WiFi.status() == WL_CONNECTED) {
    snprintf(g_ipText, sizeof(g_ipText), "%s", WiFi.localIP().toString().c_str());
    Serial.printf("[OK] Conectado! IP da ESP32-S3: %s\n", g_ipText);
  } else {
    snprintf(g_ipText, sizeof(g_ipText), "WIFI ERRO");
    Serial.println("[ERRO] Timeout ao conectar no Wi-Fi STA.");
  }
#endif
}

void setup() {
  Serial.begin(115200);
  delay(300);
  Serial.println("\n=== Rover de Inspeção de Pavimento (ESP32-S3-WROOM-1 + OV7670) ===");

  // 1. Garante motores parados desde o primeiro milissegundo (L298N 4 pinos: GPIO 11..14)
  motorInit();

  // 2. Inicializa display OLED local (I2C_NUM_0: SDA=8, SCL=9)
  oledInit();
  oledShowBootMessage("Motores: OK", "Iniciando sensores...");

  // 3. Inicializa sensor ultrassônico (1 pino SIG: GPIO 21)
  sonarInit();

  // 4. Inicializa câmera OV7670 (I2C_NUM_1: SCL=39, SDA=40 + LCD_CAM)
  oledShowBootMessage("OLED/Sonar: OK", "Iniciando OV7670...");
  bool camOk = cameraInit();
  if (!camOk) {
    Serial.println("[AVISO] Seguindo sem câmera (Wi-Fi + motores + sonar + OLED ativos).");
  }

  // 4.5. Inicializa modelo TinyML INT8 embarcado (TFLite Micro)
  oledShowBootMessage(camOk ? "OV7670: OK" : "OV7670: ERRO", "Carregando TinyML...");
  bool aiOk = tinymlInit();
  if (!aiOk) {
    Serial.println("[AVISO] Seguindo sem TinyML embarcado.");
  }

  // 5. Configura Wi-Fi e sobe servidor HTTP/MJPEG na porta 81
  oledShowBootMessage(aiOk ? "TinyML INT8: OK" : "TinyML: OFF", "Subindo Wi-Fi...");
  setupWifi();
  startCameraStreamServer();

  // 6. Sobe servidor WebSocket de controle + telemetria na porta 82
  g_webSocket.begin();
  g_webSocket.onEvent(onWebSocketEvent);
  g_lastCommandMs = millis();

  Serial.printf("[OK] WebSocket de motores/telemetria ativo na porta %d\n", CONTROL_WS_PORT);
  Serial.printf("[INFO] Painel Web (sem PC): http://%s/\n", g_ipText);
  Serial.printf("[INFO] Stream MJPEG:        http://%s:%d/stream\n", g_ipText, STREAM_HTTP_PORT);
  Serial.printf("[INFO] Status JSON:         http://%s:%d/status\n", g_ipText, STREAM_HTTP_PORT);
}

void loop() {
  while (Serial.available() > 0) {
    char cmd = static_cast<char>(Serial.read());
    if (cmd != '\r' && cmd != '\n') {
      cameraHandleSerialCommand(cmd);
    }
  }

  g_webSocket.loop();
  sonarUpdate();

  // Se obstáculo crítico surgir durante movimento à frente, interrompe avanço imediatamente
  if (sonarHasObstacleStop() && motorGetLeft() > 0 && motorGetRight() > 0) {
    motorStop();
    Serial.printf("[SONAR] Obstáculo a %.1f cm — avanço bloqueado.\n", sonarGetDistanceCm());
  }

  // Failsafe obrigatório: desliga os motores se ficar > 500 ms sem receber comandos
  if (motorIsActive() && (millis() - g_lastCommandMs) > FAILSAFE_TIMEOUT_MS) {
    motorStop();
    g_failsafeTripped = true;
    Serial.println("[FAILSAFE] Sem comandos > 500ms — motores desligados.");
  }

  broadcastTelemetry();

  TinyMlStatus ai = tinymlGetStatus();
  OledStatus st = {
      .ipText = g_ipText,
      .cameraOk = cameraIsReady(),
      .wsClients = static_cast<uint8_t>(g_webSocket.connectedClients()),
      .leftPwm = motorGetLeft(),
      .rightPwm = motorGetRight(),
      .sonarCm = sonarGetDistanceCm(),
      .obstacleStop = sonarHasObstacleStop(),
      .failsafeActive = g_failsafeTripped,
      .potholesDetected = ai.ready ? (ai.faultDetected ? 1 : 0) : g_potholesDetected,
      .aiReady = ai.ready,
      .aiFault = ai.faultDetected,
      .aiProb = ai.smoothProb,
      .aiMs = ai.inferenceMs,
  };
  oledUpdate(st);
}
