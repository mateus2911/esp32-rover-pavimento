# Registro Técnico de Correções e Melhorias

Este documento registra todas as falhas diagnosticadas e correções aplicadas no firmware da **ESP32-S3-WROOM-1 + OV7670 + L298N**, no **backend Python (FastAPI)** e no **frontend (PC e Mobile)**.

---

## 1. Câmera OV7670 — Overclock oculto de PLL no driver `esp32-camera` (`cam_hal: FB-OVF` e imagem inclinada)

- **Sintoma:** O log serial disparava `cam_hal: FB-OVF` em todos os frames; as imagens vinham com corte horizontal seco, faixa preta lateral, inclinação diagonal (~72 px em 240 linhas) e faixas alternadas verde/magenta (comprovado no teste de `colorbar` interno).
- **Causa raiz comprovada:** Ao inspecionar o binário compilado `ov7670.c.obj` da biblioteca `espressif/esp32-camera` (Arduino-ESP32 v4.0 / `espressif32@9.0.0`), descobrimos que `ov7670_default_regs` escreve `DBLV (0x6B) = 0x4A` (**PLL 4×**) e `CLKRC (0x11) = 0x00`. Com `XCLK = 10 MHz`, o clock interno da OV7670 subia para **40 MHz** (quase o dobro do limite de 24 MHz do datasheet!) e o `PCLK` atingia `16–20 MHz` sobre fios jumpers, causando *ringing* e pulsos extras que estouravam os 153.600 bytes do buffer QVGA.
- **Correção aplicada:**
  - `CAMERA_XCLK_FREQ_HZ` ajustado para `6000000` (6 MHz) em [firmware/rover_esp32/config.h](../firmware/rover_esp32/config.h).
  - Sobrescrita direta via `SCCB_Write` em [firmware/rover_esp32/camera_stream.cpp](../firmware/rover_esp32/camera_stream.cpp): `DBLV (0x6B) = 0x0A` (bypass PLL 1×), `CLKRC (0x11) = 0x00` (`/1` → `PCLK = 3 MHz` limpo em QVGA) e `COM2 (0x09) = 0x00` (drive suave 1× para reduzir *overshoot* nos jumpers), **sem reescrever `COM7 (0x12)`** (o que antes desconfigurava o escalonamento QVGA).
  - Descarte de 6 frames iniciais (`CAMERA_WARMUP_FRAMES = 6`) no boot para estabilização de exposição/AWB.
- **Resultado validado:** `cam_hal: FB-OVF` eliminado completamente (**zero overflows**) e barras de cor internas (`colorbar`) 100% verticais, nítidas e com todas as 8 cores corretas.

---

## 2. Câmera OV7670 — Imagem com forte tom verde-limão

- **Sintoma:** Mesmo após as barras de cor ficarem perfeitas, a cena real continuava com forte cast verde-limão e áreas estouradas.
- **Causa raiz comprovada:** A tabela `ov7670_default_regs` da Espressif contém apenas 21 registradores e omite os registradores críticos de calibração da OV7670 usados no driver oficial do kernel Linux (`MTXS 0x58`, `COM16 0x41`, `COM13 0x3D`, `AWBC7..12 0x59..0x5E`, curva Gama `0x7A..0x89`, controle AEC/AGC `0x24..0x26`/`0x9F..0xAA` e registradores OmniVision `0xB0..0xB8`).
- **Correção aplicada:** Adicionada a tabela completa de calibração de cor, AWB, AEC e curva Gama em `applyOv7670RegisterFixes()` dentro de [firmware/rover_esp32/camera_stream.cpp](../firmware/rover_esp32/camera_stream.cpp), aplicada via `SCCB_Write` (evitando também um possível ponteiro nulo em `sensor->set_reg`, não implementado em `ov7670.c`).
- **Resultado validado:** Cores naturais (paredes brancas/cinzas, porta marrom, lousa verde e lâmpadas nítidas) em `RGB565`.

---

## 3. Stream MJPEG congelado no 1º frame e fotos duplicadas no backend Python

- **Sintoma:** O painel congelava em uma única imagem e a captura contínua gravou 158 arquivos `.jpg` idênticos bit a bit (`36.814 bytes`, mesmo SHA-256). Nos logs apareceu `Stream timeout triggered after 30058 ms`.
- **Causa raiz comprovada:**
  1. `cv2.VideoCapture("http://192.168.4.1:81/stream")` utiliza o demuxer FFmpeg `mpjpeg`, que trava por até 30 segundos em streams `Transfer-Encoding: chunked` lentos do `esp_http_server`.
  2. Quando o stream desconectava ou travava, `VideoStreamManager._latest_frame` nunca era limpo, fazendo `/video_feed` e `POST /api/capture` reutilizarem eternamente o último frame congelado.
- **Correção aplicada:**
  - Implementado leitor HTTP MJPEG nativo `HttpMjpegCapture` em [backend/camera_stream.py](../backend/camera_stream.py) usando `urllib.request` com timeout curto de socket (`3,0 s`) e extração direta de cada JPEG pelos marcadores `SOI (0xFFD8)` / `EOI (0xFFD9)`.
  - Adicionado `_clear_latest_frame()` ao desconectar ou falhar na leitura, garantindo que `/api/capture` retorne `503` em vez de gravar frames repetidos.
  - Adicionado teste unitário dedicado (`test_http_mjpeg_capture_parses_frames_and_clears_on_disconnect`) em [tests/test_backend_robustness.py](../tests/test_backend_robustness.py).

---

## 4. Faixas horizontais roxas e verdes durante o stream Wi-Fi

- **Sintoma:** Com o vídeo já limpo pela USB, ao conectar via Wi-Fi surgiam faixas horizontais roxas/verdes periódicas (inicialmente separadas por ~120 linhas ≈ 102 ms; depois esporadicamente em ~19% dos frames).
- **Causa raiz comprovada:** As rajadas RF do Wi-Fi SoftAP em potência máxima (`19,5 dBm`) — especialmente os *beacons* periódicos (a cada `102,4 ms`) e transmissões TCP simultâneas ao DMA — geravam picos de corrente/EMI que inseriam 1 pulso falso em `PCLK`, invertendo a paridade de bytes `HI/LO` do `RGB565` a partir daquela linha.
- **Correção aplicada:**
  - Redução da potência TX do SoftAP para `WIFI_POWER_5dBm` e aumento do intervalo de beacon para `600 ms` em [firmware/rover_esp32/rover_esp32.ino](../firmware/rover_esp32/rover_esp32.ino).
  - Refresh do display OLED espaçado de `250 ms` para `1000 ms` em [firmware/rover_esp32/config.h](../firmware/rover_esp32/config.h).
  - Implementado filtro ultrarrápido (`< 0,4 ms`) `isGlitchedRgb565Frame()` em [firmware/rover_esp32/camera_stream.cpp](../firmware/rover_esp32/camera_stream.cpp), calibrado em 79 capturas reais (**15/15 frames com faixa detectados, 0/64 falsos positivos**), com trava de segurança de no máximo 2 descartes consecutivos e desativação automática durante `colorbar`.

---

## 5. Aumento do FPS do vídeo sem travar

- **Sintoma:** O vídeo em `6 MHz` com `fb_count = 1` rodava em torno de `~2,17 FPS` (`avg_grab = 396 ms`, `avg_jpg = 64 ms`).
- **Benchmarks realizados na ESP32-S3:**
  - `10 MHz` (`PCLK = 5 MHz`): `cam_hal: FB-OVF` em todos os frames (limite físico dos jumpers excedido).
  - `8 MHz` (`PCLK = 4 MHz`): `cam_hal: FB-OVF` em todos os frames.
  - `6 MHz` (`PCLK = 3 MHz`): **zero `FB-OVF`**.
- **Correção aplicada:**
  - Mantido `XCLK = 6 MHz` (teto limpo dos jumpers) com **`fb_count = 2`** + `CAMERA_GRAB_WHEN_EMPTY` (capturando o próximo frame em paralelo com `frame2jpg`), subamostragem **`CHROMA_420`**, qualidade **`CAMERA_SW_JPEG_QUALITY = 48`** e envio unificado de `boundary + headers` em um único chunk TCP.
- **Resultado validado:** Salto de `2,17 FPS` para **`4,13 FPS` reais** em QVGA `320×240` (`avg_grab = 175 ms`, `avg_jpg = 66 ms`, `~6,5 KB/frame`, **zero `FB-OVF`**).

---

## 6. Motores L298N não respondiam (conflito de timer LEDC + timeout WebSocket)

- **Sintoma:** Os comandos `W/A/S/D` chegavam ao painel, mas os motores do carrinho não giravam.
- **Causa raiz comprovada:**
  1. Em [firmware/rover_esp32/motor_control.cpp](../firmware/rover_esp32/motor_control.cpp), `ledcAttachChannel(..., canais 4..7)` no Arduino-ESP32 v3/v4 aloca dinamicamente o primeiro timer livre (**`LEDC_TIMER_0`**). Logo em seguida, `cameraInit()` reconfigurava o mesmo `LEDC_TIMER_0` de `2 kHz / 8 bits` para **`6 MHz / 1 bit`** (XCLK da câmera), inutilizando o PWM dos 4 canais dos motores na ponte H L298N.
  2. Em [backend/rover_bridge.py](../backend/rover_bridge.py), `connect_timeout` era de apenas `0,5 s`, causando `timed out during opening handshake` durante o stream.
- **Correção aplicada:**
  - Reescrita de [firmware/rover_esp32/motor_control.cpp](../firmware/rover_esp32/motor_control.cpp) usando diretamente a API ESP-IDF `driver/ledc.h` no **`LEDC_TIMER_2`** (`2000 Hz`, 8 bits, canais `4..7`), 100% isolado do `LEDC_TIMER_0` da câmera.
  - Aumento de `connect_timeout` para `2,0 s` e adição de `reconnect_cooldown = 1,0 s` em [backend/rover_bridge.py](../backend/rover_bridge.py).
  - Logs seriais de mudança de velocidade (`[MOTOR] L=... R=...`) adicionados em [firmware/rover_esp32/rover_esp32.ino](../firmware/rover_esp32/rover_esp32.ino).

---

## 7. Direção dos motores invertida (`A/D` frente/ré e `W/S` girando)

- **Sintoma:** `W` e `S` giravam o carrinho no próprio eixo, `A` andava para frente e `D` para trás.
- **Causa raiz:** O lado esquerdo dos motores estava montado com polaridade invertida em relação ao lado direito (`left = -max, right = +max` produzia movimento à frente).
- **Correção aplicada:** `#define INVERT_LEFT_MOTOR true` em [firmware/rover_esp32/config.h](../firmware/rover_esp32/config.h), corrigindo simultaneamente `W` (frente), `S` (ré), `A` (esquerda) e `D` (direita).

---

## 8. Imagem da câmera deitada (90°)

- **Sintoma:** A câmera OV7670 montada no chassi capturava a cena rotacionada em 90° (deitada).
- **Correção aplicada:**
  - Adicionada configuração `ROVER_CAMERA_ROTATION=90` em [backend/config.py](../backend/config.py) e [.env.example](../.env.example).
  - Aplicado `cv2.rotate(..., cv2.ROTATE_90_CLOCKWISE)` em [backend/camera_stream.py](../backend/camera_stream.py) para que tanto o vídeo ao vivo quanto as fotos salvas no dataset saiam em pé (`240×320`).
  - Ajustado `.video-panel img` em [frontend/styles.css](../frontend/styles.css) (`max-height: 72vh; object-fit: contain;`) para enquadrar bem o formato retrato.

---

## 9. Modo focado em captura (desativação temporária de Sonar e IA)

- **Objetivo:** Simplificar a operação e maximizar a estabilidade durante a coleta de imagens para o dataset.
- **Alterações aplicadas:**
  - `#define SONAR_ENABLED 0` e `#define SONAR_OBSTACLE_STOP_DEFAULT false` em [firmware/rover_esp32/config.h](../firmware/rover_esp32/config.h) e proteção `#if SONAR_ENABLED` em [firmware/rover_esp32/sonar_sensor.cpp](../firmware/rover_esp32/sonar_sensor.cpp) — removeu também o `pulseIn()` bloqueante de até 15 ms do loop principal.
  - `ROVER_DETECTOR_MODE=off` como padrão para captura e envio direto do frame bruto sem overlay de HUD em [backend/main.py](../backend/main.py).
  - Seções de Sonar, Detector de Buracos e Lista de Falhas ocultadas via atributo `hidden` em [frontend/index.html](../frontend/index.html) (fáceis de reativar depois).

---

## 10. Painel Web Mobile embarcado na ESP32-S3 (controle pelo Android sem PC)

- **Objetivo:** Permitir dirigir o carrinho e coletar fotos em campo usando apenas um smartphone Android conectado ao Wi-Fi `RoverPavimento`.
- **Implementação:**
  - Criado [firmware/rover_esp32/web_ui.h](../firmware/rover_esp32/web_ui.h) com interface touch responsiva (vídeo em `<canvas>` rotacionado em 90° ajustável, botões `▲ ◀ ▼ ▶`, parada de emergência, slider PWM, captura `.jpg` avulsa e gravador de lote `2 fotos/s` com empacotador `.zip` puro em JavaScript).
  - Subido um servidor HTTP leve dedicado na **porta `80`** (`http://192.168.4.1/`) em [firmware/rover_esp32/camera_stream.cpp](../firmware/rover_esp32/camera_stream.cpp), completamente isolado do servidor MJPEG da porta `81` para nunca bloquear a interface durante o streaming, além de redirecionamento `302` em `:81/` → `:80/`.
  - Mantidos também comandos de diagnóstico via Serial (`c`, `f`, `b`, `s`, `p`, `y`, `r`) e endpoints HTTP (`/status`, `/colorbar`, `/swap`, `/format`) em [firmware/rover_esp32/camera_stream.h](../firmware/rover_esp32/camera_stream.h) e [firmware/rover_esp32/camera_stream.cpp](../firmware/rover_esp32/camera_stream.cpp).

---

## Validação Final
- **Testes automatizados (`pytest`):** 13/13 passando.
- **Firmware PlatformIO (`esp32-s3-wroom-1`):** compilado e gravado com sucesso (RAM `21,7%`, Flash `35,9%`).
