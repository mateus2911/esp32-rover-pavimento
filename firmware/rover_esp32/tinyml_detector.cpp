#include "tinyml_detector.h"
#include "camera_stream.h"
#include "config.h"
#include <Arduino.h>
#include <cmath>
#include <cstring>
#include <new>

#if TINYML_ENABLED

#include <esp_heap_caps.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include <Chirale_TensorFlowLite.h>
#include "tensorflow/lite/micro/micro_interpreter.h"
#include "tensorflow/lite/micro/micro_mutable_op_resolver.h"
#include "tensorflow/lite/schema/schema_generated.h"

#if TINYML_MODEL_LITE
#include "tinyml_model_v1.h"
static const char *kModelName = "MobileNetV1-0.25 INT8";
static constexpr size_t kTensorArenaSize = 160 * 1024;
#else
#include "tinyml_model_v2.h"
static const char *kModelName = "MobileNetV2-0.35 INT8";
static constexpr size_t kTensorArenaSize = 320 * 1024;
#endif

static constexpr int kInputWidth = 96;
static constexpr int kInputHeight = 96;
static constexpr int kInputChannels = 3;
static constexpr size_t kInputSizeBytes = kInputWidth * kInputHeight * kInputChannels;

static portMUX_TYPE g_tinymlMux = portMUX_INITIALIZER_UNLOCKED;

static uint8_t *g_tensorArena = nullptr;
static int8_t *g_stagingInput = nullptr;
static const tflite::Model *g_model = nullptr;
static tflite::MicroInterpreter *g_interpreter = nullptr;
// Armazenamento estático para até 2 interpretadores (medição na PSRAM + versão final na SRAM)
alignas(tflite::MicroInterpreter) static uint8_t g_interpStorage[2][sizeof(tflite::MicroInterpreter)];
static TfLiteTensor *g_inputTensor = nullptr;
static TfLiteTensor *g_outputTensor = nullptr;
static TaskHandle_t g_tinymlTaskHandle = nullptr;

static volatile bool g_workerBusy = false;
static volatile bool g_tinymlReady = false;
static TinyMlStatus g_status = {
    .enabled = true,
    .ready = false,
    .faultDetected = false,
    .rawProb = 0.0f,
    .smoothProb = 0.0f,
    .threshold = TINYML_FAULT_THRESHOLD,
    .inferenceMs = 0,
    .totalInferences = 0,
    .faultEvents = 0,
    .arenaUsedBytes = 0,
    .modelName = kModelName,
};

static bool g_hasEma = false;
static bool g_prevFault = false;

static void convertRgb565ToInputInt8(const uint8_t *rgb565Buf, size_t w, size_t h, bool byteSwap,
                                     int8_t *dstInt8) {
  // Pré-processamento direto RGB565 -> 96x96 int8 (scale=1.0, zero_point=-128 -> pixel - 128).
  // Quando TINYML_ROTATE_90_CW=1, aplica rotação de 90° horário no próprio índice de amostragem
  // (custo zero de RAM) para casar com a orientação 240x320 das fotos coletadas pelo web_ui.h.
  int8_t *out = dstInt8;

  for (int oy = 0; oy < kInputHeight; ++oy) {
    for (int ox = 0; ox < kInputWidth; ++ox) {
      size_t sx = 0;
      size_t sy = 0;

#if TINYML_ROTATE_90_CW
      // Imagem rotacionada 90° CW tem largura dw=h e altura dh=w:
      // dx em [0..h-1], dy em [0..w-1] -> origem sx = dy, sy = (h - 1) - dx
      size_t dx = (static_cast<size_t>(ox) * h + (h >> 1)) / kInputWidth;
      size_t dy = (static_cast<size_t>(oy) * w + (w >> 1)) / kInputHeight;
      if (dx >= h) dx = h - 1;
      if (dy >= w) dy = w - 1;
      sx = dy;
      sy = (h - 1) - dx;
#else
      sx = (static_cast<size_t>(ox) * w + (w >> 1)) / kInputWidth;
      sy = (static_cast<size_t>(oy) * h + (h >> 1)) / kInputHeight;
      if (sx >= w) sx = w - 1;
      if (sy >= h) sy = h - 1;
#endif

      const size_t offset = (sy * w + sx) * 2;
      uint16_t px = byteSwap
                        ? (static_cast<uint16_t>(rgb565Buf[offset + 1]) << 8) | rgb565Buf[offset]
                        : (static_cast<uint16_t>(rgb565Buf[offset]) << 8) | rgb565Buf[offset + 1];

      // Expande RGB565 para RGB888 (0..255) com replicação dos bits mais significativos
      int r5 = (px >> 11) & 0x1F;
      int g6 = (px >> 5) & 0x3F;
      int b5 = px & 0x1F;
      int r = (r5 << 3) | (r5 >> 2);
      int g = (g6 << 2) | (g6 >> 4);
      int b = (b5 << 3) | (b5 >> 2);

      // Quantização int8: q = round(x / 1.0) - 128 -> [-128 .. 127]
      *out++ = static_cast<int8_t>(r - 128);
      *out++ = static_cast<int8_t>(g - 128);
      *out++ = static_cast<int8_t>(b - 128);
    }
  }
}

static void runInferenceOnStaging() {
  if (!g_tinymlReady || g_interpreter == nullptr || g_inputTensor == nullptr || g_outputTensor == nullptr) {
    return;
  }

  memcpy(g_inputTensor->data.int8, g_stagingInput, kInputSizeBytes);

  uint32_t t0 = millis();
  TfLiteStatus invokeStatus = g_interpreter->Invoke();
  uint32_t dtMs = millis() - t0;

  if (invokeStatus != kTfLiteOk) {
    Serial.println("[TINYML] Erro ao executar Invoke().");
    return;
  }

  float outScale = g_outputTensor->params.scale;
  int outZp = g_outputTensor->params.zero_point;
  int8_t rawQ = g_outputTensor->data.int8[0];
  float prob = (static_cast<float>(rawQ) - static_cast<float>(outZp)) * outScale;
  if (prob < 0.0f) prob = 0.0f;
  if (prob > 1.0f) prob = 1.0f;

  portENTER_CRITICAL(&g_tinymlMux);
  if (!g_hasEma) {
    g_status.smoothProb = prob;
    g_hasEma = true;
  } else {
    g_status.smoothProb = (TINYML_EMA_ALPHA * prob) + ((1.0f - TINYML_EMA_ALPHA) * g_status.smoothProb);
  }
  g_status.rawProb = prob;
  g_status.inferenceMs = dtMs;
  g_status.totalInferences++;

  bool faultNow = (g_status.smoothProb >= g_status.threshold);
  if (faultNow && !g_prevFault) {
    g_status.faultEvents++;
  }
  g_prevFault = faultNow;
  g_status.faultDetected = faultNow;
  uint32_t total = g_status.totalInferences;
  float smoothCopy = g_status.smoothProb;
  portEXIT_CRITICAL(&g_tinymlMux);

  if (total == 1 || (total % 10) == 0) {
    Serial.printf("[TINYML] #%u | %s | prob=%.1f%% (ema=%.1f%%) | %u ms\n",
                  static_cast<unsigned>(total),
                  faultNow ? "FALHA" : "NORMAL",
                  prob * 100.0f,
                  smoothCopy * 100.0f,
                  static_cast<unsigned>(dtMs));
  }
}

static void tinymlWorkerTask(void *param) {
  (void)param;
  Serial.printf("[TINYML] Worker iniciado no Core %d (%s).\n", xPortGetCoreID(), kModelName);

  while (true) {
    uint32_t notified = ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(TINYML_AUTONOMOUS_INTERVAL_MS));

    if (notified > 0) {
      runInferenceOnStaging();
      g_workerBusy = false;
    } else if (cameraIsReady() && !cameraIsStreaming()) {
      // Sem cliente conectado em /stream: captura um frame avulso para manter OLED/detecção ativos
      g_workerBusy = true;
      if (cameraGrabFrameForTinyMl()) {
        runInferenceOnStaging();
      }
      g_workerBusy = false;
    }

    // Garante fôlego para a task IDLE / Wi-Fi / WebSocket mesmo em carga contínua
    vTaskDelay(pdMS_TO_TICKS(15));
  }
}

bool tinymlInit() {
  Serial.printf("[TINYML] Inicializando %s (%u bytes em Flash)...\n",
                kModelName, static_cast<unsigned>(g_pavement_model_data_len));

  g_model = tflite::GetModel(g_pavement_model_data);
  if (g_model->version() != TFLITE_SCHEMA_VERSION) {
    Serial.printf("[TINYML][ERRO] Versão do schema incompatível (%lu != %d).\n",
                  static_cast<unsigned long>(g_model->version()), TFLITE_SCHEMA_VERSION);
    return false;
  }

  // Registra apenas os 7 operadores efetivamente usados pela MobileNetV1/V2 INT8
  static tflite::MicroMutableOpResolver<8> resolver;
  resolver.AddAdd();
  resolver.AddConv2D();
  resolver.AddDepthwiseConv2D();
  resolver.AddFullyConnected();
  resolver.AddLogistic();
  resolver.AddMean();
  resolver.AddMul();

  // Buffer de entrada (27 KB) em SRAM interna: é escrito a cada frame pela task do /stream
  g_stagingInput = static_cast<int8_t *>(
      heap_caps_aligned_alloc(16, kInputSizeBytes, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));
  if (g_stagingInput == nullptr && psramFound()) {
    g_stagingInput = static_cast<int8_t *>(
        heap_caps_aligned_alloc(16, kInputSizeBytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
  }

  // Passo 1: arena grande na PSRAM (ou DRAM sem PSRAM) apenas para medir o uso real do modelo
  size_t arenaSize = kTensorArenaSize;
  bool arenaInternal = false;
  if (psramFound()) {
    g_tensorArena = static_cast<uint8_t *>(
        heap_caps_aligned_alloc(16, arenaSize, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
  }
  if (g_tensorArena == nullptr) {
    g_tensorArena = static_cast<uint8_t *>(
        heap_caps_aligned_alloc(16, arenaSize, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));
    arenaInternal = (g_tensorArena != nullptr);
  }

  if (g_tensorArena == nullptr || g_stagingInput == nullptr) {
    Serial.printf("[TINYML][ERRO] Sem memória para arena (%u KB) + staging (%u KB).\n",
                  static_cast<unsigned>(kTensorArenaSize / 1024),
                  static_cast<unsigned>(kInputSizeBytes / 1024));
    return false;
  }

  g_interpreter = new (g_interpStorage[0]) tflite::MicroInterpreter(
      g_model, resolver, g_tensorArena, arenaSize);

  if (g_interpreter->AllocateTensors() != kTfLiteOk) {
    Serial.printf("[TINYML][ERRO] AllocateTensors() falhou (arena=%u bytes).\n",
                  static_cast<unsigned>(arenaSize));
    return false;
  }

  // Passo 2: se o uso real couber na SRAM interna com folga para Wi-Fi/httpd/JPEG, recria o
  // interpretador lá. Arena em PSRAM deixa o Invoke() bem mais lento e disputa o barramento
  // com o DMA da câmera e o frame2jpg (engasgos no vídeo e mais frames com glitch).
  if (!arenaInternal) {
    const size_t want = (g_interpreter->arena_used_bytes() + 2048 + 15) & ~static_cast<size_t>(15);
    const size_t freeInt = heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    const size_t largest = heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    if (largest >= want && freeInt >= want + TINYML_INTERNAL_RAM_RESERVE) {
      uint8_t *fastArena = static_cast<uint8_t *>(
          heap_caps_aligned_alloc(16, want, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));
      if (fastArena != nullptr) {
        tflite::MicroInterpreter *fast = new (g_interpStorage[1]) tflite::MicroInterpreter(
            g_model, resolver, fastArena, want);
        if (fast->AllocateTensors() == kTfLiteOk) {
          g_interpreter->~MicroInterpreter();
          heap_caps_free(g_tensorArena);
          g_interpreter = fast;
          g_tensorArena = fastArena;
          arenaSize = want;
          arenaInternal = true;
        } else {
          fast->~MicroInterpreter();
          heap_caps_free(fastArena);
        }
      }
    } else {
      Serial.printf("[TINYML] Arena fica na PSRAM (precisa %u B, SRAM livre %u B, maior bloco %u B).\n",
                    static_cast<unsigned>(want), static_cast<unsigned>(freeInt),
                    static_cast<unsigned>(largest));
    }
  }

  g_inputTensor = g_interpreter->input(0);
  g_outputTensor = g_interpreter->output(0);
  if (g_inputTensor == nullptr || g_outputTensor == nullptr ||
      g_inputTensor->type != kTfLiteInt8 || g_inputTensor->bytes != kInputSizeBytes) {
    Serial.println("[TINYML][ERRO] Formato de tensor de entrada inesperado.");
    return false;
  }

  size_t usedBytes = g_interpreter->arena_used_bytes();
  portENTER_CRITICAL(&g_tinymlMux);
  g_status.ready = true;
  g_status.arenaUsedBytes = usedBytes;
  portEXIT_CRITICAL(&g_tinymlMux);
  g_tinymlReady = true;

  Serial.printf("[OK] TinyML pronto! Modelo: %s | Arena usada: %u / %u bytes (%s)\n",
                kModelName,
                static_cast<unsigned>(usedBytes),
                static_cast<unsigned>(arenaSize),
                arenaInternal ? "SRAM interna" : "PSRAM");

  // Cria worker de baixa prioridade no Core 0 para nunca bloquear loop()/WebSocket/failsafe (Core 1)
  BaseType_t ok = xTaskCreatePinnedToCore(
      tinymlWorkerTask,
      "tinyml_worker",
      6144,
      nullptr,
      1,
      &g_tinymlTaskHandle,
      0);
  if (ok != pdPASS) {
    Serial.println("[TINYML][ERRO] Falha ao criar task FreeRTOS do TinyML.");
    g_tinymlReady = false;
    return false;
  }

  return true;
}

bool tinymlStageRgb565Frame(const uint8_t *rgb565Buf, size_t width, size_t height, bool byteSwap) {
  if (!g_tinymlReady || g_stagingInput == nullptr || rgb565Buf == nullptr || width == 0 || height == 0) {
    return false;
  }
  convertRgb565ToInputInt8(rgb565Buf, width, height, byteSwap, g_stagingInput);
  return true;
}

bool tinymlSubmitRgb565Frame(const uint8_t *rgb565Buf, size_t width, size_t height, bool byteSwap) {
  if (!g_tinymlReady || g_tinymlTaskHandle == nullptr || rgb565Buf == nullptr || width == 0 || height == 0) {
    return false;
  }
  if (g_workerBusy) {
    return false;
  }

  g_workerBusy = true;
  convertRgb565ToInputInt8(rgb565Buf, width, height, byteSwap, g_stagingInput);
  xTaskNotifyGive(g_tinymlTaskHandle);
  return true;
}

TinyMlStatus tinymlGetStatus() {
  TinyMlStatus copy;
  portENTER_CRITICAL(&g_tinymlMux);
  copy = g_status;
  portEXIT_CRITICAL(&g_tinymlMux);
  return copy;
}

void tinymlSetThreshold(float threshold) {
  if (threshold < 0.10f) threshold = 0.10f;
  if (threshold > 0.95f) threshold = 0.95f;
  portENTER_CRITICAL(&g_tinymlMux);
  g_status.threshold = threshold;
  g_status.faultDetected = (g_status.smoothProb >= g_status.threshold);
  portEXIT_CRITICAL(&g_tinymlMux);
}

bool tinymlIsReady() {
  return g_tinymlReady;
}

#else

bool tinymlInit() { return false; }
bool tinymlSubmitRgb565Frame(const uint8_t *, size_t, size_t, bool) { return false; }
bool tinymlStageRgb565Frame(const uint8_t *, size_t, size_t, bool) { return false; }
TinyMlStatus tinymlGetStatus() {
  return {false, false, false, 0.0f, 0.0f, 0.50f, 0, 0, 0, 0, "disabled"};
}
void tinymlSetThreshold(float) {}
bool tinymlIsReady() { return false; }

#endif // TINYML_ENABLED
