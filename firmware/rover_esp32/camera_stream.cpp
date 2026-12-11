#include "camera_stream.h"
#include "camera_pins.h"
#include "config.h"
#include "sonar_sensor.h"
#include "tinyml_detector.h"
#include "web_ui.h"
#include <Arduino.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include "esp_camera.h"
#include "esp_http_server.h"
#include "img_converters.h"

extern "C" {
  uint8_t SCCB_Read(uint8_t slv_addr, uint8_t reg);
  uint8_t SCCB_Write(uint8_t slv_addr, uint8_t reg, uint8_t data);
}

#define PART_BOUNDARY "123456789000000000000987654321"
static const char *STREAM_CONTENT_TYPE = "multipart/x-mixed-replace;boundary=" PART_BOUNDARY;
static const char *STREAM_BOUNDARY = "\r\n--" PART_BOUNDARY "\r\n";

static httpd_handle_t g_uiHttpd = nullptr;
static httpd_handle_t g_streamHttpd = nullptr;
static bool g_cameraReady = false;
static volatile bool g_streamActive = false;
static volatile uint32_t g_framesSent = 0;
static uint32_t g_frameErrors = 0;
static bool g_colorbarEnabled = false;
static bool g_rgb565Swap = false;
static pixformat_t g_currentPixFormat = PIXFORMAT_RGB565;

static void applyOv7670RegisterFixes(sensor_t *sensor, pixformat_t fmt) {
  if (sensor == nullptr || sensor->id.PID != OV7670_PID) {
    return;
  }

  const uint8_t addr = sensor->slv_addr;

  // Tabela oficial de calibração de cor/AWB/AEC/Gama do driver Linux para OV7670
  // (sem alterar COM7, COM3, COM14, SCALING ou janela HSTART/VSTART para preservar QVGA perfeito)
  static const uint8_t kOv7670ColorRegs[][2] = {
      // 1. Clock estável sem overclock PLL e drive 1x (zero FB-OVF e captura rápida entre beacons Wi-Fi)
      {0x6B, 0x0A}, // DBLV: Bypass PLL (1x), regulador interno ativo
      {0x11, 0x00}, // CLKRC: prescaler /1 (com XCLK=6 MHz -> PCLK=3 MHz em QVGA, ~65 ms/frame)
      {0x09, 0x00}, // COM2: output drive 1x (elimina ringing em PCLK)

      // 2. Registradores mágicos OmniVision obrigatórios para cor real (ausentes no esp32-camera)
      {0xB0, 0x84}, // RSVD (crítico para cor!)
      {0xB1, 0x0C}, // ABLC1
      {0xB2, 0x0E},
      {0xB3, 0x82}, // THL_ST
      {0xB8, 0x0A},

      // 3. Controle de exposição / ganho (AEC / AGC) equilibrado (evita imagem estourada)
      {0x24, 0x95}, // AEW: limite superior de luminância estável
      {0x25, 0x33}, // AEB: limite inferior de luminância estável
      {0x26, 0xE3}, // VPT: região de operação rápida AGC/AEC
      {0x14, 0x18}, // COM9: ganho máximo 4x (reduz ruído e estouro)
      {0x3B, 0x0A}, // COM11: filtro 50/60 Hz auto
      {0x9F, 0x78}, // HAECC1
      {0xA0, 0x68}, // HAECC2
      {0xA1, 0x03},
      {0xA6, 0xD8}, // HAECC3
      {0xA7, 0xD8}, // HAECC4
      {0xA8, 0xF0}, // HAECC5
      {0xA9, 0x90}, // HAECC6
      {0xAA, 0x94}, // HAECC7

      // 4. Balanço de branco automático (AWB) completo — elimina o tom verde-limão
      {0x43, 0x0A}, // AWBC1
      {0x44, 0xF0}, // AWBC2
      {0x45, 0x34}, // AWBC3
      {0x46, 0x58}, // AWBC4
      {0x47, 0x28}, // AWBC5
      {0x48, 0x3A}, // AWBC6
      {0x59, 0x88}, // AWBC7
      {0x5A, 0x88}, // AWBC8
      {0x5B, 0x44}, // AWBC9
      {0x5C, 0x67}, // AWBC10
      {0x5D, 0x49}, // AWBC11
      {0x5E, 0x0E}, // AWBC12
      {0x6C, 0x0A}, // AWBCTR3
      {0x6D, 0x55}, // AWBCTR2
      {0x6E, 0x11}, // AWBCTR1
      {0x6F, 0x9E}, // AWBCTR0 (AWB simples e estável)
      {0x6A, 0x40}, // GGAIN inicial neutro
      {0x01, 0x40}, // BLUE gain inicial neutro
      {0x02, 0x60}, // RED gain inicial neutro

      // 5. Matriz de cor (MTX1..6 + MTXS) e saturação/gama
      {0x4F, 0x80}, // MTX1
      {0x50, 0x80}, // MTX2
      {0x51, 0x00}, // MTX3
      {0x52, 0x22}, // MTX4
      {0x53, 0x5E}, // MTX5
      {0x54, 0x80}, // MTX6
      {0x58, 0x9E}, // MTXS: sinais da matriz + auto-contraste
      {0x41, 0x38}, // COM16: AWB gain enable + edge/denoise auto
      {0x3D, 0xC0}, // COM13: Gamma enable + UV auto-saturação
      {0x3A, 0x04}, // TSLB: ordem padrão

      // 6. Curva Gama padrão OmniVision (evita áreas estouradas/lavadas)
      {0x7A, 0x20}, {0x7B, 0x10}, {0x7C, 0x1E}, {0x7D, 0x35},
      {0x7E, 0x5A}, {0x7F, 0x69}, {0x80, 0x76}, {0x81, 0x80},
      {0x82, 0x88}, {0x83, 0x8F}, {0x84, 0x96}, {0x85, 0xA3},
      {0x86, 0xAF}, {0x87, 0xC4}, {0x88, 0xD7}, {0x89, 0xE8},

      // 7. Liga AGC + AWB + AEC
      {0x13, 0xE7}, // COM8: Fast AGC/AEC, unlimited step, banding, AGC, AWB, AEC ON
  };

  for (size_t i = 0; i < sizeof(kOv7670ColorRegs) / sizeof(kOv7670ColorRegs[0]); ++i) {
    SCCB_Write(addr, kOv7670ColorRegs[i][0], kOv7670ColorRegs[i][1]);
  }

  (void)fmt;
  delay(100);
  Serial.println("[CAM] Calibração completa OV7670 (clock 1x + AWB/AEC/Gama/MTX) aplicada.");
}

static camera_config_t buildCameraConfig(pixformat_t fmt) {
  camera_config_t config = {};
  config.ledc_channel = LEDC_CHANNEL_0;
  config.ledc_timer = LEDC_TIMER_0;
  config.pin_d0 = Y2_GPIO_NUM;
  config.pin_d1 = Y3_GPIO_NUM;
  config.pin_d2 = Y4_GPIO_NUM;
  config.pin_d3 = Y5_GPIO_NUM;
  config.pin_d4 = Y6_GPIO_NUM;
  config.pin_d5 = Y7_GPIO_NUM;
  config.pin_d6 = Y8_GPIO_NUM;
  config.pin_d7 = Y9_GPIO_NUM;
  config.pin_xclk = XCLK_GPIO_NUM;
  config.pin_pclk = PCLK_GPIO_NUM;
  config.pin_vsync = VSYNC_GPIO_NUM;
  config.pin_href = HREF_GPIO_NUM;
  config.pin_sccb_sda = SIOD_GPIO_NUM;
  config.pin_sccb_scl = SIOC_GPIO_NUM;
  config.pin_pwdn = PWDN_GPIO_NUM;
  config.pin_reset = RESET_GPIO_NUM;

  // Isola SCCB da câmera em I2C_NUM_1 para não conflitar com o OLED em I2C_NUM_0 (GPIO 8/9)
  config.sccb_i2c_port = CAMERA_SCCB_I2C_PORT;

  // OV7670 não possui encoder JPEG em hardware: captura em RGB565/YUV422 e converte via frame2jpg()
  config.xclk_freq_hz = CAMERA_XCLK_FREQ_HZ;
  config.pixel_format = fmt;
  config.jpeg_quality = 12;

  if (psramFound()) {
    config.frame_size = CAMERA_FRAME_SIZE_PSRAM;
    // fb_count=2 + GRAB_WHEN_EMPTY permite capturar o próximo frame em paralelo com frame2jpg,
    // dobrando/triplicando o FPS em 6 MHz (zero FB-OVF), com isGlitchedRgb565Frame filtrando eventuais picos RF.
    config.fb_count = 2;
    config.fb_location = CAMERA_FB_IN_PSRAM;
    config.grab_mode = CAMERA_GRAB_WHEN_EMPTY;
  } else {
    config.frame_size = CAMERA_FRAME_SIZE_DRAM;
    config.fb_count = 1;
    config.fb_location = CAMERA_FB_IN_DRAM;
    config.grab_mode = CAMERA_GRAB_WHEN_EMPTY;
  }
  return config;
}

static void configureSensorAndWarmup(pixformat_t fmt) {
  jpgSetChroma(CHROMA_420);
  jpgSetRgb565BE(!g_rgb565Swap);

  sensor_t *sensor = esp_camera_sensor_get();
  if (sensor != nullptr) {
    sensor->set_vflip(sensor, CAMERA_VFLIP ? 1 : 0);
    sensor->set_hmirror(sensor, CAMERA_HMIRROR ? 1 : 0);
    sensor->set_whitebal(sensor, 1);
    sensor->set_awb_gain(sensor, 1);
    sensor->set_exposure_ctrl(sensor, 1);
    sensor->set_gain_ctrl(sensor, 1);
    sensor->set_colorbar(sensor, g_colorbarEnabled ? 1 : 0);
    applyOv7670RegisterFixes(sensor, fmt);
    Serial.printf("[OK] Câmera detectada (PID: 0x%02X) e configurada (%s -> MJPEG).\n",
                  sensor->id.PID, fmt == PIXFORMAT_YUV422 ? "YUV422" : "RGB565");
  } else {
    Serial.println("[OK] Câmera OV7670 inicializada.");
  }

  // Aquecimento: descarta os primeiros frames para AWB/AEC convergirem e testa o barramento DMA no boot
  int warmupOk = 0;
  size_t lastLen = 0;
  size_t lastW = 0;
  size_t lastH = 0;
  for (int i = 0; i < CAMERA_WARMUP_FRAMES; ++i) {
    camera_fb_t *fb = esp_camera_fb_get();
    if (fb != nullptr) {
      ++warmupOk;
      lastLen = fb->len;
      lastW = fb->width;
      lastH = fb->height;
      esp_camera_fb_return(fb);
    } else {
      Serial.printf("[AVISO] Warmup frame #%d falhou.\n", i + 1);
    }
    delay(40);
  }
  Serial.printf("[INFO] Warmup OV7670: %d/%d frames OK (%ux%u, %u bytes).\n",
                warmupOk, CAMERA_WARMUP_FRAMES,
                static_cast<unsigned>(lastW), static_cast<unsigned>(lastH),
                static_cast<unsigned>(lastLen));
}

bool cameraInit() {
  g_currentPixFormat = PIXFORMAT_RGB565;
  camera_config_t config = buildCameraConfig(g_currentPixFormat);

  if (psramFound()) {
    Serial.printf("[INFO] PSRAM detectada (%u bytes) -> OV7670 em QVGA (320x240), 2 buffers, XCLK=%d Hz.\n",
                  static_cast<unsigned>(ESP.getPsramSize()), CAMERA_XCLK_FREQ_HZ);
  } else {
    Serial.printf("[AVISO] PSRAM não detectada -> OV7670 em QQVGA (160x120), 1 buffer em DRAM, XCLK=%d Hz.\n",
                  CAMERA_XCLK_FREQ_HZ);
  }

  esp_err_t err = esp_camera_init(&config);
  if (err != ESP_OK) {
    Serial.printf("[ERRO] Falha ao inicializar câmera OV7670: 0x%x\n", err);
    Serial.println("[DICA] Verifique 3.3V/GND, PWDN->GND, RESET->3.3V, SCL->39, SDA->40 e XCLK->1.");
    g_cameraReady = false;
    return false;
  }

  configureSensorAndWarmup(g_currentPixFormat);
  g_cameraReady = true;
  return true;
}

bool cameraIsReady() {
  return g_cameraReady;
}

static bool isGlitchedRgb565Frame(const camera_fb_t *fb) {
  // Detecta em <0.4 ms se um pico RF do Wi-Fi causou inversão de byte (faixa roxa/verde) no RGB565.
  // Desativado automaticamente durante teste de colorbar.
  if (g_colorbarEnabled || fb == nullptr || fb->format != PIXFORMAT_RGB565 || fb->width < 64 || fb->height < 32) {
    return false;
  }

  const uint8_t *buf = fb->buf;
  const size_t w = fb->width;
  const size_t h = fb->height;
  int neonRows = 0;
  int roughRows = 0;

  for (size_t y = 0; y < h; y += 2) {
    const uint8_t *row = buf + (y * w * 2);
    int neonCount = 0;
    int roughCount = 0;
    int samples = 0;
    int prevR = -1;
    int prevB = -1;

    for (size_t x = 16; x + 16 < w; x += 4) {
      uint16_t px = g_rgb565Swap
                        ? (static_cast<uint16_t>(row[x * 2 + 1]) << 8) | row[x * 2]
                        : (static_cast<uint16_t>(row[x * 2]) << 8) | row[x * 2 + 1];
      int r = ((px >> 11) & 0x1F) << 3;
      int g = ((px >> 5) & 0x3F) << 2;
      int b = (px & 0x1F) << 3;

      int cmax = r > g ? (r > b ? r : b) : (g > b ? g : b);
      int cmin = r < g ? (r < b ? r : b) : (g < b ? g : b);
      if ((cmax - cmin) > 110 && cmax > 140 &&
          (r > g + 80 || g > r + 90 || b > g + 90)) {
        ++neonCount;
      }

      if (prevR >= 0) {
        int dr = r > prevR ? (r - prevR) : (prevR - r);
        int db = b > prevB ? (b - prevB) : (prevB - b);
        if ((dr + db) > 90) {
          ++roughCount;
        }
      }
      prevR = r;
      prevB = b;
      ++samples;
    }

    if (samples > 0) {
      if ((neonCount * 5) > samples) {  // > 20% da linha com magenta/verde neon
        ++neonRows;
      }
      if ((roughCount * 4) > samples) { // > 25% da linha com saltos bruscos de R+B
        ++roughRows;
      }
      if (neonRows >= 2 && roughRows >= 2) {
        return true;
      }
    }
  }
  return false;
}

bool cameraIsStreaming() {
  return g_streamActive;
}

uint32_t cameraGetFramesSent() {
  return g_framesSent;
}

bool cameraGrabFrameForTinyMl() {
  if (!g_cameraReady || g_streamActive) {
    return false;
  }

  camera_fb_t *fb = esp_camera_fb_get();
  if (!fb) {
    return false;
  }

  bool staged = false;
  if (fb->format == PIXFORMAT_RGB565 && !isGlitchedRgb565Frame(fb)) {
    staged = tinymlStageRgb565Frame(fb->buf, fb->width, fb->height, g_rgb565Swap);
  }
  esp_camera_fb_return(fb);
  return staged;
}

static bool frameToJpegBuffer(camera_fb_t *fb, uint8_t **outBuf, size_t *outLen, bool *mustFree,
                              uint8_t quality = CAMERA_SW_JPEG_QUALITY) {
  if (fb->format == PIXFORMAT_JPEG) {
    *outBuf = fb->buf;
    *outLen = fb->len;
    *mustFree = false;
    return true;
  }

  bool ok = frame2jpg(fb, quality, outBuf, outLen);
  *mustFree = ok;
  return ok;
}

static esp_err_t uiPageHandler(httpd_req_t *req) {
  httpd_resp_set_type(req, "text/html; charset=utf-8");
  httpd_resp_set_hdr(req, "Cache-Control", "no-store");
  return httpd_resp_send(req, ROVER_MOBILE_HTML, HTTPD_RESP_USE_STRLEN);
}

static esp_err_t indexHandler(httpd_req_t *req) {
  // Redireciona http://192.168.4.1:81/ para o painel mobile dedicado na porta 80
  httpd_resp_set_status(req, "302 Found");
  httpd_resp_set_hdr(req, "Location", "http://192.168.4.1/");
  return httpd_resp_send(req, "", 0);
}

static esp_err_t statusHandler(httpd_req_t *req) {
  char payload[512];
  float dist = sonarGetDistanceCm();
  TinyMlStatus ai = tinymlGetStatus();
  if (dist > 0.0f) {
    snprintf(
        payload,
        sizeof(payload),
        "{\"board\":\"ESP32-S3-WROOM-1\",\"camera\":\"OV7670\",\"camera_ok\":%s,"
        "\"psram\":%s,\"free_heap\":%u,\"xclk_hz\":%d,\"frames_sent\":%u,"
        "\"frame_errors\":%u,\"colorbar\":%s,\"byteswap\":%s,"
        "\"distance_cm\":%.1f,\"obstacle\":%s,"
        "\"ai_enabled\":%s,\"ai_ready\":%s,\"ai_fault\":%s,"
        "\"ai_prob\":%.3f,\"ai_ms\":%u,\"ai_model\":\"%s\"}",
        g_cameraReady ? "true" : "false",
        psramFound() ? "true" : "false",
        static_cast<unsigned>(ESP.getFreeHeap()),
        CAMERA_XCLK_FREQ_HZ,
        static_cast<unsigned>(g_framesSent),
        static_cast<unsigned>(g_frameErrors),
        g_colorbarEnabled ? "true" : "false",
        g_rgb565Swap ? "true" : "false",
        dist,
        sonarHasObstacleWarn() ? "true" : "false",
        ai.enabled ? "true" : "false",
        ai.ready ? "true" : "false",
        ai.faultDetected ? "true" : "false",
        ai.smoothProb,
        static_cast<unsigned>(ai.inferenceMs),
        ai.modelName ? ai.modelName : ""
    );
  } else {
    snprintf(
        payload,
        sizeof(payload),
        "{\"board\":\"ESP32-S3-WROOM-1\",\"camera\":\"OV7670\",\"camera_ok\":%s,"
        "\"psram\":%s,\"free_heap\":%u,\"xclk_hz\":%d,\"frames_sent\":%u,"
        "\"frame_errors\":%u,\"colorbar\":%s,\"byteswap\":%s,"
        "\"distance_cm\":null,\"obstacle\":false,"
        "\"ai_enabled\":%s,\"ai_ready\":%s,\"ai_fault\":%s,"
        "\"ai_prob\":%.3f,\"ai_ms\":%u,\"ai_model\":\"%s\"}",
        g_cameraReady ? "true" : "false",
        psramFound() ? "true" : "false",
        static_cast<unsigned>(ESP.getFreeHeap()),
        CAMERA_XCLK_FREQ_HZ,
        static_cast<unsigned>(g_framesSent),
        static_cast<unsigned>(g_frameErrors),
        g_colorbarEnabled ? "true" : "false",
        g_rgb565Swap ? "true" : "false",
        ai.enabled ? "true" : "false",
        ai.ready ? "true" : "false",
        ai.faultDetected ? "true" : "false",
        ai.smoothProb,
        static_cast<unsigned>(ai.inferenceMs),
        ai.modelName ? ai.modelName : ""
    );
  }

  httpd_resp_set_type(req, "application/json");
  httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
  return httpd_resp_send(req, payload, HTTPD_RESP_USE_STRLEN);
}

static bool parseQueryOnFlag(httpd_req_t *req, bool defaultVal) {
  char query[32];
  if (httpd_req_get_url_query_str(req, query, sizeof(query)) == ESP_OK) {
    char val[8];
    if (httpd_query_key_value(query, "on", val, sizeof(val)) == ESP_OK) {
      return (val[0] == '1' || val[0] == 't' || val[0] == 'T');
    }
  }
  return defaultVal;
}

static esp_err_t colorbarHandler(httpd_req_t *req) {
  g_colorbarEnabled = parseQueryOnFlag(req, !g_colorbarEnabled);
  sensor_t *sensor = esp_camera_sensor_get();
  if (sensor != nullptr) {
    sensor->set_colorbar(sensor, g_colorbarEnabled ? 1 : 0);
  }
  Serial.printf("[CAM] Colorbar de teste: %s\n", g_colorbarEnabled ? "ON" : "OFF");
  char payload[64];
  snprintf(payload, sizeof(payload), "{\"colorbar\":%s}", g_colorbarEnabled ? "true" : "false");
  httpd_resp_set_type(req, "application/json");
  httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
  return httpd_resp_send(req, payload, HTTPD_RESP_USE_STRLEN);
}

static esp_err_t swapHandler(httpd_req_t *req) {
  g_rgb565Swap = parseQueryOnFlag(req, !g_rgb565Swap);
  jpgSetRgb565BE(!g_rgb565Swap);
  Serial.printf("[CAM] RGB565 byte-swap: %s (BE=%s)\n",
                g_rgb565Swap ? "ON" : "OFF", !g_rgb565Swap ? "true" : "false");
  char payload[64];
  snprintf(payload, sizeof(payload), "{\"byteswap\":%s}", g_rgb565Swap ? "true" : "false");
  httpd_resp_set_type(req, "application/json");
  httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
  return httpd_resp_send(req, payload, HTTPD_RESP_USE_STRLEN);
}

static esp_err_t formatHandler(httpd_req_t *req) {
  char query[32];
  char val[16] = "";
  pixformat_t nextFmt = (g_currentPixFormat == PIXFORMAT_RGB565) ? PIXFORMAT_YUV422 : PIXFORMAT_RGB565;
  if (httpd_req_get_url_query_str(req, query, sizeof(query)) == ESP_OK &&
      httpd_query_key_value(query, "m", val, sizeof(val)) == ESP_OK) {
    if (strcmp(val, "yuv") == 0) {
      nextFmt = PIXFORMAT_YUV422;
    } else if (strcmp(val, "rgb") == 0) {
      nextFmt = PIXFORMAT_RGB565;
    }
  }

  camera_config_t cfg = buildCameraConfig(nextFmt);
  esp_err_t err = esp_camera_reconfigure(&cfg);
  if (err == ESP_OK) {
    g_currentPixFormat = nextFmt;
    configureSensorAndWarmup(g_currentPixFormat);
    g_cameraReady = true;
  }

  char payload[96];
  snprintf(payload, sizeof(payload), "{\"ok\":%s,\"format\":\"%s\"}",
           err == ESP_OK ? "true" : "false",
           g_currentPixFormat == PIXFORMAT_YUV422 ? "YUV422" : "RGB565");
  httpd_resp_set_type(req, "application/json");
  httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
  return httpd_resp_send(req, payload, HTTPD_RESP_USE_STRLEN);
}

static esp_err_t captureHandler(httpd_req_t *req) {
  if (!g_cameraReady) {
    httpd_resp_send_500(req);
    return ESP_FAIL;
  }

  camera_fb_t *fb = nullptr;
  for (int attempt = 0; attempt < 2; ++attempt) {
    fb = esp_camera_fb_get();
    if (!fb) {
      httpd_resp_send_500(req);
      return ESP_FAIL;
    }
    if (attempt == 0 && isGlitchedRgb565Frame(fb)) {
      esp_camera_fb_return(fb);
      fb = nullptr;
      continue;
    }
    break;
  }

  uint8_t *jpgBuf = nullptr;
  size_t jpgLen = 0;
  bool mustFree = false;
  if (!frameToJpegBuffer(fb, &jpgBuf, &jpgLen, &mustFree, CAMERA_CAPTURE_JPEG_QUALITY)) {
    esp_camera_fb_return(fb);
    httpd_resp_send_500(req);
    return ESP_FAIL;
  }

  httpd_resp_set_type(req, "image/jpeg");
  httpd_resp_set_hdr(req, "Content-Disposition", "inline; filename=capture.jpg");
  httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");

  esp_err_t res = httpd_resp_send(req, reinterpret_cast<const char *>(jpgBuf), jpgLen);

  if (mustFree && jpgBuf != nullptr) {
    free(jpgBuf);
  }
  esp_camera_fb_return(fb);
  return res;
}

static esp_err_t streamHandler(httpd_req_t *req) {
  if (!g_cameraReady) {
    httpd_resp_send_500(req);
    return ESP_FAIL;
  }

  esp_err_t res = httpd_resp_set_type(req, STREAM_CONTENT_TYPE);
  if (res != ESP_OK) {
    return res;
  }
  httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
  httpd_resp_set_hdr(req, "X-Framerate", "15");

  char partHeader[128];
  Serial.println("[STREAM] Cliente conectado em /stream");
  g_streamActive = true;

  // Descarta 1 frame potencialmente antigo acumulado no buffer antes de iniciar o envio
  if (camera_fb_t *stale = esp_camera_fb_get()) {
    esp_camera_fb_return(stale);
  }

  uint32_t sessionFrames = 0;
  uint32_t glitchSkipped = 0;
  uint8_t consecutiveSkips = 0;
  uint32_t fpsWindowStart = millis();

  while (true) {
    camera_fb_t *fb = esp_camera_fb_get();
    if (!fb) {
      ++g_frameErrors;
      Serial.println("[AVISO] Falha ao capturar frame da OV7670.");
      res = ESP_FAIL;
      break;
    }

    // Descarta automaticamente frame raro atingido por rajada RF do Wi-Fi (máx. 2 seguidos p/ nunca travar)
    if (consecutiveSkips < 2 && isGlitchedRgb565Frame(fb)) {
      esp_camera_fb_return(fb);
      ++glitchSkipped;
      ++consecutiveSkips;
      continue;
    }
    consecutiveSkips = 0;

    // Submete o frame RGB565 válido de forma não-bloqueante para a task TinyML (sem decodificar JPEG!)
    if (fb->format == PIXFORMAT_RGB565) {
      tinymlSubmitRgb565Frame(fb->buf, fb->width, fb->height, g_rgb565Swap);
    }

    uint8_t *jpgBuf = nullptr;
    size_t jpgLen = 0;
    bool mustFree = false;
    bool converted = frameToJpegBuffer(fb, &jpgBuf, &jpgLen, &mustFree);

    // Libera o framebuffer logo após a conversão JPEG para o segundo buffer já preparar o próximo frame
    if (mustFree) {
      esp_camera_fb_return(fb);
      fb = nullptr;
    }

    if (!converted || jpgBuf == nullptr || jpgLen == 0) {
      ++g_frameErrors;
      Serial.println("[AVISO] Falha na conversão RGB565 -> JPEG.");
      if (mustFree && jpgBuf != nullptr) {
        free(jpgBuf);
      }
      if (fb != nullptr) {
        esp_camera_fb_return(fb);
      }
      delay(2);
      continue;
    }

    // Combina boundary + cabeçalho em 1 único envio TCP para reduzir latência e rajadas Wi-Fi
    size_t headerLen = snprintf(partHeader, sizeof(partHeader),
                                "%sContent-Type: image/jpeg\r\nContent-Length: %u\r\n\r\n",
                                STREAM_BOUNDARY, static_cast<unsigned>(jpgLen));
    res = httpd_resp_send_chunk(req, partHeader, headerLen);
    if (res == ESP_OK) {
      res = httpd_resp_send_chunk(req, reinterpret_cast<const char *>(jpgBuf), jpgLen);
    }

    if (mustFree && jpgBuf != nullptr) {
      free(jpgBuf);
    }
    if (fb != nullptr) {
      esp_camera_fb_return(fb);
    }

    if (res != ESP_OK) {
      break;
    }

    g_framesSent = g_framesSent + 1;
    ++sessionFrames;
    if ((sessionFrames % 20) == 0) {
      uint32_t now = millis();
      float elapsedSec = (now - fpsWindowStart) / 1000.0f;
      float fps = elapsedSec > 0.0f ? (20.0f / elapsedSec) : 0.0f;
      Serial.printf("[STREAM] %u frames | %.1f FPS | JPEG=%u B | glitches_filtrados=%u\n",
                    static_cast<unsigned>(sessionFrames), fps, static_cast<unsigned>(jpgLen),
                    static_cast<unsigned>(glitchSkipped));
      fpsWindowStart = now;
    }
  }

  g_streamActive = false;
  Serial.printf("[STREAM] Cliente desconectado após %u frames.\n",
                static_cast<unsigned>(sessionFrames));
  return res;
}

bool startCameraStreamServer() {
  // 1. Servidor leve na porta 80 exclusivo para o painel mobile + /status (nunca bloqueado por /stream)
  httpd_config_t uiConfig = HTTPD_DEFAULT_CONFIG();
  uiConfig.server_port = UI_HTTP_PORT;
  uiConfig.ctrl_port = UI_HTTP_PORT + 32000;
  uiConfig.max_open_sockets = 3;
  uiConfig.lru_purge_enable = true;
  uiConfig.stack_size = 4096;

  httpd_uri_t uiRootUri = {
      .uri = "/",
      .method = HTTP_GET,
      .handler = uiPageHandler,
      .user_ctx = nullptr,
  };
  httpd_uri_t uiStatusUri = {
      .uri = "/status",
      .method = HTTP_GET,
      .handler = statusHandler,
      .user_ctx = nullptr,
  };

  if (httpd_start(&g_uiHttpd, &uiConfig) == ESP_OK) {
    httpd_register_uri_handler(g_uiHttpd, &uiRootUri);
    httpd_register_uri_handler(g_uiHttpd, &uiStatusUri);
    Serial.printf("[OK] Painel Mobile Web ativo na porta %d (http://192.168.4.1/)\n", UI_HTTP_PORT);
  } else {
    Serial.println("[AVISO] Falha ao iniciar servidor HTTP do painel mobile (porta 80).");
  }

  // 2. Servidor dedicado na porta 81 para /stream MJPEG e diagnósticos da câmera
  httpd_config_t config = HTTPD_DEFAULT_CONFIG();
  config.server_port = STREAM_HTTP_PORT;
  config.ctrl_port = STREAM_HTTP_PORT + 32000;
  config.max_open_sockets = 4;
  config.lru_purge_enable = true;
  config.stack_size = 8192; // Pilha extra para o encoder JPEG em software (frame2jpg)
  // Fixa captura + frame2jpg no Core 1: o Core 0 fica livre para Wi-Fi/lwIP + inferência TinyML,
  // evitando que o JPEG e a rede disputem CPU com o Invoke() (causa de engasgos no vídeo).
  config.core_id = STREAM_HTTPD_CORE;

  httpd_uri_t indexUri = {
      .uri = "/",
      .method = HTTP_GET,
      .handler = indexHandler,
      .user_ctx = nullptr,
  };

  httpd_uri_t statusUri = {
      .uri = "/status",
      .method = HTTP_GET,
      .handler = statusHandler,
      .user_ctx = nullptr,
  };

  httpd_uri_t captureUri = {
      .uri = "/capture",
      .method = HTTP_GET,
      .handler = captureHandler,
      .user_ctx = nullptr,
  };

  httpd_uri_t streamUri = {
      .uri = "/stream",
      .method = HTTP_GET,
      .handler = streamHandler,
      .user_ctx = nullptr,
  };

  httpd_uri_t colorbarUri = {
      .uri = "/colorbar",
      .method = HTTP_GET,
      .handler = colorbarHandler,
      .user_ctx = nullptr,
  };

  httpd_uri_t swapUri = {
      .uri = "/swap",
      .method = HTTP_GET,
      .handler = swapHandler,
      .user_ctx = nullptr,
  };

  httpd_uri_t formatUri = {
      .uri = "/format",
      .method = HTTP_GET,
      .handler = formatHandler,
      .user_ctx = nullptr,
  };

  if (httpd_start(&g_streamHttpd, &config) != ESP_OK) {
    Serial.println("[ERRO] Falha ao iniciar servidor HTTP MJPEG.");
    return false;
  }

  httpd_register_uri_handler(g_streamHttpd, &indexUri);
  httpd_register_uri_handler(g_streamHttpd, &statusUri);
  httpd_register_uri_handler(g_streamHttpd, &captureUri);
  httpd_register_uri_handler(g_streamHttpd, &streamUri);
  httpd_register_uri_handler(g_streamHttpd, &colorbarUri);
  httpd_register_uri_handler(g_streamHttpd, &swapUri);
  httpd_register_uri_handler(g_streamHttpd, &formatUri);

  Serial.printf("[OK] Servidor HTTP/MJPEG ativo na porta %d (/stream, /capture, /status, /colorbar, /swap, /format)\n",
                STREAM_HTTP_PORT);
  return true;
}

static void printBase64(const uint8_t *data, size_t len) {
  static const char tbl[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  char line[77];
  size_t linePos = 0;
  for (size_t i = 0; i < len; i += 3) {
    uint32_t v = static_cast<uint32_t>(data[i]) << 16;
    if (i + 1 < len) v |= static_cast<uint32_t>(data[i + 1]) << 8;
    if (i + 2 < len) v |= static_cast<uint32_t>(data[i + 2]);
    line[linePos++] = tbl[(v >> 18) & 0x3F];
    line[linePos++] = tbl[(v >> 12) & 0x3F];
    line[linePos++] = (i + 1 < len) ? tbl[(v >> 6) & 0x3F] : '=';
    line[linePos++] = (i + 2 < len) ? tbl[v & 0x3F] : '=';
    if (linePos >= 76) {
      line[linePos] = '\0';
      Serial.println(line);
      linePos = 0;
    }
  }
  if (linePos > 0) {
    line[linePos] = '\0';
    Serial.println(line);
  }
}

static void captureToSerial() {
  if (!g_cameraReady) {
    Serial.println("IMG_ERR not_ready");
    return;
  }
  // Descarta 2 frames antigos para garantir frame fresco com configuração atual
  for (int i = 0; i < 2; ++i) {
    if (camera_fb_t *old = esp_camera_fb_get()) {
      esp_camera_fb_return(old);
    }
    delay(40);
  }
  camera_fb_t *fb = esp_camera_fb_get();
  if (!fb) {
    Serial.println("IMG_ERR fb_null");
    return;
  }
  uint8_t *jpgBuf = nullptr;
  size_t jpgLen = 0;
  bool mustFree = false;
  bool ok = frameToJpegBuffer(fb, &jpgBuf, &jpgLen, &mustFree);
  Serial.printf("IMG_META fmt=%s swap=%d bar=%d raw_len=%u w=%u h=%u jpg_len=%u\n",
                g_currentPixFormat == PIXFORMAT_YUV422 ? "YUV422" : "RGB565",
                g_rgb565Swap ? 1 : 0, g_colorbarEnabled ? 1 : 0,
                static_cast<unsigned>(fb->len), static_cast<unsigned>(fb->width),
                static_cast<unsigned>(fb->height), static_cast<unsigned>(jpgLen));
  esp_camera_fb_return(fb);
  if (!ok || jpgBuf == nullptr || jpgLen == 0) {
    Serial.println("IMG_ERR jpg_fail");
    return;
  }
  Serial.printf("IMG_BEGIN %u\n", static_cast<unsigned>(jpgLen));
  printBase64(jpgBuf, jpgLen);
  Serial.println("IMG_END");
  if (mustFree) {
    free(jpgBuf);
  }
}

void cameraHandleSerialCommand(char cmd) {
  if (cmd == 'c') {
    captureToSerial();
  } else if (cmd == 'f') {
    // Benchmark real de 10 frames consecutivos (captura + frame2jpg)
    uint32_t t0 = millis();
    uint32_t grabTotal = 0;
    uint32_t jpgTotal = 0;
    size_t bytesTotal = 0;
    int okCount = 0;
    for (int i = 0; i < 10; ++i) {
      uint32_t a = millis();
      camera_fb_t *fb = esp_camera_fb_get();
      uint32_t b = millis();
      if (!fb) continue;
      uint8_t *jpgBuf = nullptr;
      size_t jpgLen = 0;
      bool mustFree = false;
      bool ok = frameToJpegBuffer(fb, &jpgBuf, &jpgLen, &mustFree);
      uint32_t c = millis();
      if (mustFree && jpgBuf) free(jpgBuf);
      esp_camera_fb_return(fb);
      if (ok) {
        ++okCount;
        grabTotal += (b - a);
        jpgTotal += (c - b);
        bytesTotal += jpgLen;
      }
    }
    uint32_t dt = millis() - t0;
    float fps = dt > 0 ? (okCount * 1000.0f / dt) : 0.0f;
    Serial.printf("BENCH ok=%d/10 fps=%.2f avg_grab=%ums avg_jpg=%ums avg_bytes=%u\n",
                  okCount, fps,
                  okCount ? static_cast<unsigned>(grabTotal / okCount) : 0,
                  okCount ? static_cast<unsigned>(jpgTotal / okCount) : 0,
                  okCount ? static_cast<unsigned>(bytesTotal / okCount) : 0);
  } else if (cmd == 's') {
    g_rgb565Swap = !g_rgb565Swap;
    jpgSetRgb565BE(!g_rgb565Swap);
    captureToSerial();
  } else if (cmd == 'b') {
    g_colorbarEnabled = !g_colorbarEnabled;
    if (sensor_t *s = esp_camera_sensor_get()) {
      s->set_colorbar(s, g_colorbarEnabled ? 1 : 0);
    }
    delay(150);
    captureToSerial();
  } else if (cmd == 'p') {
    // Alterna inversão de borda do PCLK (COM10 = 0x32 vs 0x22)
    static bool pclkInv = false;
    pclkInv = !pclkInv;
    if (sensor_t *s = esp_camera_sensor_get()) {
      SCCB_Write(s->slv_addr, 0x15, pclkInv ? 0x32 : 0x22);
      Serial.printf("[CAM] COM10=0x%02X (PCLK inv=%d)\n", pclkInv ? 0x32 : 0x22, pclkInv ? 1 : 0);
    }
    delay(150);
    captureToSerial();
  } else if (cmd == 'y' || cmd == 'r') {
    pixformat_t nextFmt = (cmd == 'y') ? PIXFORMAT_YUV422 : PIXFORMAT_RGB565;
    camera_config_t cfg = buildCameraConfig(nextFmt);
    if (esp_camera_reconfigure(&cfg) == ESP_OK) {
      g_currentPixFormat = nextFmt;
      configureSensorAndWarmup(g_currentPixFormat);
      g_cameraReady = true;
    }
    captureToSerial();
  }
}
