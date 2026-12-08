#include "camera_stream.h"
#include "camera_pins.h"
#include "config.h"
#include "sonar_sensor.h"
#include <Arduino.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include "esp_camera.h"
#include "esp_http_server.h"
#include "img_converters.h"

#define PART_BOUNDARY "123456789000000000000987654321"
static const char *STREAM_CONTENT_TYPE = "multipart/x-mixed-replace;boundary=" PART_BOUNDARY;
static const char *STREAM_BOUNDARY = "\r\n--" PART_BOUNDARY "\r\n";
static const char *STREAM_PART = "Content-Type: image/jpeg\r\nContent-Length: %u\r\n\r\n";

static httpd_handle_t g_streamHttpd = nullptr;
static bool g_cameraReady = false;

bool cameraInit() {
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

  // OV7670 não possui encoder JPEG em hardware: captura em RGB565 e converte via frame2jpg()
  config.xclk_freq_hz = CAMERA_XCLK_FREQ_HZ;
  config.pixel_format = PIXFORMAT_RGB565;
  config.jpeg_quality = 12; // Usado apenas se um sensor JPEG nativo for conectado

  if (psramFound()) {
    config.frame_size = CAMERA_FRAME_SIZE_PSRAM;
    config.fb_count = 2;
    config.fb_location = CAMERA_FB_IN_PSRAM;
    config.grab_mode = CAMERA_GRAB_LATEST;
    Serial.printf("[INFO] PSRAM detectada (%u bytes) -> OV7670 em QVGA (320x240), 2 buffers.\n",
                  static_cast<unsigned>(ESP.getPsramSize()));
  } else {
    config.frame_size = CAMERA_FRAME_SIZE_DRAM;
    config.fb_count = 1;
    config.fb_location = CAMERA_FB_IN_DRAM;
    config.grab_mode = CAMERA_GRAB_WHEN_EMPTY;
    Serial.println("[AVISO] PSRAM não detectada -> OV7670 em QQVGA (160x120), 1 buffer em DRAM.");
  }

  esp_err_t err = esp_camera_init(&config);
  if (err != ESP_OK) {
    Serial.printf("[ERRO] Falha ao inicializar câmera OV7670: 0x%x\n", err);
    Serial.println("[DICA] Verifique 3.3V/GND, PWDN->GND, RESET->3.3V, SCL->39, SDA->40 e XCLK->1.");
    g_cameraReady = false;
    return false;
  }

  sensor_t *sensor = esp_camera_sensor_get();
  if (sensor != nullptr) {
    sensor->set_vflip(sensor, CAMERA_VFLIP ? 1 : 0);
    sensor->set_hmirror(sensor, CAMERA_HMIRROR ? 1 : 0);
    sensor->set_whitebal(sensor, 1);
    sensor->set_awb_gain(sensor, 1);
    sensor->set_exposure_ctrl(sensor, 1);
    sensor->set_gain_ctrl(sensor, 1);
    sensor->set_colorbar(sensor, 0);
    Serial.printf("[OK] Câmera detectada (PID: 0x%02X) e configurada (RGB565 -> MJPEG).\n",
                  sensor->id.PID);
  } else {
    Serial.println("[OK] Câmera OV7670 inicializada.");
  }

  g_cameraReady = true;
  return true;
}

bool cameraIsReady() {
  return g_cameraReady;
}

static bool frameToJpegBuffer(camera_fb_t *fb, uint8_t **outBuf, size_t *outLen, bool *mustFree) {
  if (fb->format == PIXFORMAT_JPEG) {
    *outBuf = fb->buf;
    *outLen = fb->len;
    *mustFree = false;
    return true;
  }

  bool ok = frame2jpg(fb, CAMERA_SW_JPEG_QUALITY, outBuf, outLen);
  *mustFree = ok;
  return ok;
}

static esp_err_t indexHandler(httpd_req_t *req) {
  httpd_resp_set_type(req, "text/plain");
  httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
  return httpd_resp_send(
      req,
      "ESP32-S3 Rover OV7670 Camera Stream OK. Use /stream, /capture or /status.",
      HTTPD_RESP_USE_STRLEN
  );
}

static esp_err_t statusHandler(httpd_req_t *req) {
  char payload[256];
  float dist = sonarGetDistanceCm();
  if (dist > 0.0f) {
    snprintf(
        payload,
        sizeof(payload),
        "{\"board\":\"ESP32-S3-WROOM-1\",\"camera\":\"OV7670\",\"camera_ok\":%s,"
        "\"psram\":%s,\"free_heap\":%u,\"distance_cm\":%.1f,\"obstacle\":%s}",
        g_cameraReady ? "true" : "false",
        psramFound() ? "true" : "false",
        static_cast<unsigned>(ESP.getFreeHeap()),
        dist,
        sonarHasObstacleWarn() ? "true" : "false"
    );
  } else {
    snprintf(
        payload,
        sizeof(payload),
        "{\"board\":\"ESP32-S3-WROOM-1\",\"camera\":\"OV7670\",\"camera_ok\":%s,"
        "\"psram\":%s,\"free_heap\":%u,\"distance_cm\":null,\"obstacle\":false}",
        g_cameraReady ? "true" : "false",
        psramFound() ? "true" : "false",
        static_cast<unsigned>(ESP.getFreeHeap())
    );
  }

  httpd_resp_set_type(req, "application/json");
  httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
  return httpd_resp_send(req, payload, HTTPD_RESP_USE_STRLEN);
}

static esp_err_t captureHandler(httpd_req_t *req) {
  if (!g_cameraReady) {
    httpd_resp_send_500(req);
    return ESP_FAIL;
  }

  camera_fb_t *fb = esp_camera_fb_get();
  if (!fb) {
    httpd_resp_send_500(req);
    return ESP_FAIL;
  }

  uint8_t *jpgBuf = nullptr;
  size_t jpgLen = 0;
  bool mustFree = false;
  if (!frameToJpegBuffer(fb, &jpgBuf, &jpgLen, &mustFree)) {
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

  char partHeader[64];

  while (true) {
    camera_fb_t *fb = esp_camera_fb_get();
    if (!fb) {
      Serial.println("[AVISO] Falha ao capturar frame da OV7670.");
      res = ESP_FAIL;
      break;
    }

    uint8_t *jpgBuf = nullptr;
    size_t jpgLen = 0;
    bool mustFree = false;
    bool converted = frameToJpegBuffer(fb, &jpgBuf, &jpgLen, &mustFree);

    // Libera o framebuffer da câmera assim que a conversão para JPEG terminar
    if (mustFree) {
      esp_camera_fb_return(fb);
      fb = nullptr;
    }

    if (!converted || jpgBuf == nullptr || jpgLen == 0) {
      Serial.println("[AVISO] Falha na conversão RGB565 -> JPEG.");
      if (fb != nullptr) {
        esp_camera_fb_return(fb);
      }
      delay(5);
      continue;
    }

    size_t headerLen = snprintf(partHeader, sizeof(partHeader), STREAM_PART,
                                static_cast<unsigned>(jpgLen));
    res = httpd_resp_send_chunk(req, STREAM_BOUNDARY, strlen(STREAM_BOUNDARY));
    if (res == ESP_OK) {
      res = httpd_resp_send_chunk(req, partHeader, headerLen);
    }
    if (res == ESP_OK) {
      res = httpd_resp_send_chunk(req, reinterpret_cast<const char *>(jpgBuf), jpgLen);
    }

    if (mustFree) {
      free(jpgBuf);
    } else if (fb != nullptr) {
      esp_camera_fb_return(fb);
    }

    if (res != ESP_OK) {
      break;
    }

    // Cede CPU brevemente para manter Wi-Fi, WebSocket, sonar e OLED responsivos
    delay(2);
  }

  return res;
}

bool startCameraStreamServer() {
  httpd_config_t config = HTTPD_DEFAULT_CONFIG();
  config.server_port = STREAM_HTTP_PORT;
  config.ctrl_port = STREAM_HTTP_PORT + 32000;
  config.max_open_sockets = 4;
  config.lru_purge_enable = true;
  config.stack_size = 8192; // Pilha extra para o encoder JPEG em software (frame2jpg)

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

  if (httpd_start(&g_streamHttpd, &config) != ESP_OK) {
    Serial.println("[ERRO] Falha ao iniciar servidor HTTP MJPEG.");
    return false;
  }

  httpd_register_uri_handler(g_streamHttpd, &indexUri);
  httpd_register_uri_handler(g_streamHttpd, &statusUri);
  httpd_register_uri_handler(g_streamHttpd, &captureUri);
  httpd_register_uri_handler(g_streamHttpd, &streamUri);

  Serial.printf("[OK] Servidor HTTP/MJPEG ativo na porta %d (/stream, /capture, /status)\n",
                STREAM_HTTP_PORT);
  return true;
}
