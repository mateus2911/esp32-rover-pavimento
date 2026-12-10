#ifndef ROVER_TINYML_DETECTOR_H
#define ROVER_TINYML_DETECTOR_H

#include <stddef.h>
#include <stdint.h>

struct TinyMlStatus {
  bool enabled;
  bool ready;
  bool faultDetected;
  float rawProb;
  float smoothProb;
  float threshold;
  uint32_t inferenceMs;
  uint32_t totalInferences;
  uint32_t faultEvents;
  size_t arenaUsedBytes;
  const char *modelName;
};

// Inicializa o interpretador TFLite Micro INT8 e cria a task FreeRTOS de inferência.
bool tinymlInit();

// Submete um frame RGB565 bruto da OV7670 para inferência assíncrona (não-bloqueante).
// Retorna true se o frame foi aceito (worker ocioso) ou false se ainda houver inferência em curso.
bool tinymlSubmitRgb565Frame(const uint8_t *rgb565Buf, size_t width, size_t height, bool byteSwap);

// Prepara diretamente o buffer de entrada sem disparar notificação (uso interno do worker autônomo).
bool tinymlStageRgb565Frame(const uint8_t *rgb565Buf, size_t width, size_t height, bool byteSwap);

// Lê o estado mais recente da detecção TinyML de forma thread-safe.
TinyMlStatus tinymlGetStatus();

// Ajusta o limiar de probabilidade [0.10 .. 0.95] em tempo real (ex.: slider do painel web).
void tinymlSetThreshold(float threshold);

// Retorna true se o interpretador TFLite Micro está pronto.
bool tinymlIsReady();

#endif // ROVER_TINYML_DETECTOR_H
