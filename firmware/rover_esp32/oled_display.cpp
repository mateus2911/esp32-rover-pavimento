#include "oled_display.h"
#include "config.h"
#include <Arduino.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <cstdio>

static Adafruit_SSD1306 g_display(OLED_WIDTH, OLED_HEIGHT, &Wire, -1);
static bool g_oledReady = false;
static uint32_t g_lastRefreshMs = 0;

static bool probeI2cAddr(uint8_t addr) {
  Wire.beginTransmission(addr);
  return (Wire.endTransmission() == 0);
}

bool oledInit() {
#if !OLED_ENABLED
  return false;
#else
  // Usa I2C_NUM_0 (Wire padrão) nos GPIOs 8 (SDA) e 9 (SCL).
  // A câmera OV7670 usa I2C_NUM_1 nos GPIOs 40/39, evitando qualquer conflito de barramento.
  Wire.begin(OLED_SDA_PIN, OLED_SCL_PIN);
  Wire.setClock(400000);

  uint8_t detectedAddr = 0;
  if (probeI2cAddr(OLED_I2C_ADDR)) {
    detectedAddr = OLED_I2C_ADDR;
  } else if (probeI2cAddr(0x3D)) {
    detectedAddr = 0x3D;
  } else if (probeI2cAddr(0x3C)) {
    detectedAddr = 0x3C;
  }

  if (detectedAddr == 0) {
    Serial.printf("[AVISO] Display OLED não encontrado em I2C (SDA=%d, SCL=%d). Seguindo sem OLED.\n",
                  OLED_SDA_PIN, OLED_SCL_PIN);
    g_oledReady = false;
    return false;
  }

  if (!g_display.begin(SSD1306_SWITCHCAPVCC, detectedAddr, false, false)) {
    Serial.println("[AVISO] Falha ao inicializar driver SSD1306. Seguindo sem OLED.");
    g_oledReady = false;
    return false;
  }

  g_oledReady = true;
  g_display.clearDisplay();
  g_display.setTextColor(SSD1306_WHITE);
  g_display.setTextSize(1);
  g_display.setCursor(0, 0);
  g_display.println("ROVER PAVIMENTO S3");
  g_display.println("Inicializando...");
  g_display.display();

  Serial.printf("[OK] Display OLED SSD1306 ativo em 0x%02X (SDA=%d, SCL=%d)\n",
                detectedAddr, OLED_SDA_PIN, OLED_SCL_PIN);
  return true;
#endif
}

bool oledIsReady() {
  return g_oledReady;
}

void oledShowBootMessage(const char *line1, const char *line2) {
  if (!g_oledReady) return;
  g_display.clearDisplay();
  g_display.setTextColor(SSD1306_WHITE);
  g_display.setTextSize(1);
  g_display.setCursor(0, 0);
  g_display.println("ROVER PAVIMENTO S3");
  g_display.drawFastHLine(0, 10, OLED_WIDTH, SSD1306_WHITE);
  g_display.setCursor(0, 18);
  if (line1) g_display.println(line1);
  if (line2) g_display.println(line2);
  g_display.display();
}

void oledUpdate(const OledStatus &status) {
  if (!g_oledReady) return;

  uint32_t now = millis();
  if ((now - g_lastRefreshMs) < OLED_REFRESH_MS) {
    return;
  }
  g_lastRefreshMs = now;

  g_display.clearDisplay();
  g_display.setTextColor(SSD1306_WHITE);
  g_display.setTextSize(1);

  // Linha 0: IP do Rover
  g_display.setCursor(0, 0);
  g_display.print("IP:");
  g_display.println(status.ipText ? status.ipText : "---");
  g_display.drawFastHLine(0, 10, OLED_WIDTH, SSD1306_WHITE);

  // Linha 1: Câmera e WebSocket
  g_display.setCursor(0, 14);
  g_display.print(status.cameraOk ? "CAM:OV7670 " : "CAM:ERRO   ");
  g_display.print("WS:");
  g_display.println(status.wsClients);

  // Linha 2: Sonar
  g_display.setCursor(0, 26);
  if (status.sonarCm > 0.0f) {
    char buf[24];
    snprintf(buf, sizeof(buf), "SONAR: %.1f cm", status.sonarCm);
    g_display.println(buf);
  } else {
    g_display.println("SONAR: livre / --");
  }

  // Linha 3: Motores
  g_display.setCursor(0, 38);
  if (status.obstacleStop) {
    g_display.println("MOT: FREIO OBSTACULO");
  } else if (status.failsafeActive) {
    g_display.println("MOT: PARADO (FS)");
  } else {
    char buf[24];
    snprintf(buf, sizeof(buf), "MOT L:%d R:%d", status.leftPwm, status.rightPwm);
    g_display.println(buf);
  }

  // Linha 4 (Rodapé invertido em caso de alerta de falha no pavimento)
  if (status.aiReady) {
    int pct = static_cast<int>(status.aiProb * 100.0f + 0.5f);
    if (status.aiFault) {
      g_display.fillRect(0, 51, OLED_WIDTH, 13, SSD1306_WHITE);
      g_display.setTextColor(SSD1306_BLACK);
      g_display.setCursor(4, 54);
      char buf[24];
      snprintf(buf, sizeof(buf), "! FALHA PISO %d%% !", pct);
      g_display.print(buf);
    } else {
      g_display.drawFastHLine(0, 51, OLED_WIDTH, SSD1306_WHITE);
      g_display.setCursor(0, 55);
      char buf[24];
      snprintf(buf, sizeof(buf), "IA:Normal %d%% %ums", pct, static_cast<unsigned>(status.aiMs));
      g_display.print(buf);
    }
  } else if (status.potholesDetected > 0) {
    g_display.fillRect(0, 51, OLED_WIDTH, 13, SSD1306_WHITE);
    g_display.setTextColor(SSD1306_BLACK);
    g_display.setCursor(4, 54);
    char buf[24];
    snprintf(buf, sizeof(buf), "! BURACO DETEC (%d) !", status.potholesDetected);
    g_display.print(buf);
  } else {
    g_display.drawFastHLine(0, 51, OLED_WIDTH, SSD1306_WHITE);
    g_display.setCursor(0, 55);
    g_display.print("IA: Pista normal");
  }

  g_display.display();
}
