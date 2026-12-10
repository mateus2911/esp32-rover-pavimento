#include "sonar_sensor.h"
#include "config.h"
#include <Arduino.h>

static float g_distanceCm = -1.0f;
static bool g_validReading = false;
static uint32_t g_lastReadMs = 0;
static uint32_t g_lastValidMs = 0;
static bool g_obstacleStopEnabled = SONAR_OBSTACLE_STOP_DEFAULT;
static uint8_t g_closeHitStreak = 0;

#if SONAR_ENABLED
// Buffer circular de 3 amostras para filtro de mediana (remove picos de ruído)
static float g_samples[3] = {0.0f, 0.0f, 0.0f};
static uint8_t g_sampleCount = 0;
static uint8_t g_sampleIdx = 0;

static float median3(float a, float b, float c) {
  if (a > b) { float t = a; a = b; b = t; }
  if (b > c) { float t = b; b = c; c = t; }
  if (a > b) { float t = a; a = b; b = t; }
  return b;
}

static float measureOnceCm() {
  // Protocolo 1-pino SIG (PING))) / Grove / HC-SR04 3-pinos):
  // 1. Pulso trigger HIGH de 10 us no pino SIG
  pinMode(SONAR_SIG_PIN, OUTPUT);
  digitalWrite(SONAR_SIG_PIN, LOW);
  delayMicroseconds(2);
  digitalWrite(SONAR_SIG_PIN, HIGH);
  delayMicroseconds(10);
  digitalWrite(SONAR_SIG_PIN, LOW);

  // 2. Comuta para entrada e mede a duração do pulso de eco (Time-of-Flight)
  pinMode(SONAR_SIG_PIN, INPUT);
  unsigned long durationUs = pulseIn(SONAR_SIG_PIN, HIGH, SONAR_TIMEOUT_US);
  if (durationUs == 0) {
    return -1.0f;
  }

  // d = (c * dt) / 2, com c = 343 m/s = 0.0343 cm/us
  float distCm = (static_cast<float>(durationUs) * 0.0343f) * 0.5f;
  if (distCm < SONAR_MIN_VALID_CM || distCm > SONAR_MAX_VALID_CM) {
    return -1.0f;
  }
  return distCm;
}
#endif

void sonarInit() {
#if SONAR_ENABLED
  pinMode(SONAR_SIG_PIN, INPUT);
  g_distanceCm = -1.0f;
  g_validReading = false;
  g_sampleCount = 0;
  g_sampleIdx = 0;
  g_closeHitStreak = 0;
  g_lastReadMs = 0;
  Serial.printf("[OK] Sonar (1 pino SIG) configurado no GPIO %d\n", SONAR_SIG_PIN);
#else
  Serial.println("[INFO] Sonar desativado (SONAR_ENABLED=0).");
#endif
}

void sonarUpdate() {
#if !SONAR_ENABLED
  return;
#else
  uint32_t now = millis();
  if ((now - g_lastReadMs) < SONAR_READ_INTERVAL_MS) {
    return;
  }
  g_lastReadMs = now;

  float rawCm = measureOnceCm();
  if (rawCm > 0.0f) {
    g_samples[g_sampleIdx] = rawCm;
    g_sampleIdx = (g_sampleIdx + 1) % 3;
    if (g_sampleCount < 3) {
      ++g_sampleCount;
    }

    if (g_sampleCount == 3) {
      g_distanceCm = median3(g_samples[0], g_samples[1], g_samples[2]);
    } else {
      g_distanceCm = rawCm;
    }

    g_validReading = true;
    g_lastValidMs = now;

    if (g_distanceCm <= SONAR_OBSTACLE_STOP_CM) {
      if (g_closeHitStreak < 10) {
        ++g_closeHitStreak;
      }
    } else {
      g_closeHitStreak = 0;
    }
  } else {
    g_closeHitStreak = 0;
    // Se ficar > 1.5s sem eco válido (sem obstáculo próximo ou sensor desconectado), limpa leitura antiga
    if (g_validReading && (now - g_lastValidMs) > 1500) {
      g_validReading = false;
      g_distanceCm = -1.0f;
      g_sampleCount = 0;
    }
  }
#endif
}

float sonarGetDistanceCm() {
  return g_validReading ? g_distanceCm : -1.0f;
}

bool sonarHasValidReading() {
  return g_validReading;
}

bool sonarHasObstacleWarn() {
  return g_validReading && (g_distanceCm <= SONAR_OBSTACLE_WARN_CM);
}

bool sonarHasObstacleStop() {
  return g_obstacleStopEnabled && g_validReading && (g_closeHitStreak >= 2) &&
         (g_distanceCm <= SONAR_OBSTACLE_STOP_CM);
}

bool sonarIsObstacleStopEnabled() {
  return g_obstacleStopEnabled;
}

void sonarSetObstacleStopEnabled(bool enabled) {
  g_obstacleStopEnabled = enabled;
}
