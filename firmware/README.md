# Firmware Arduino / PlatformIO — ESP32-S3-WROOM-1 + OV7670 + TinyML INT8 (Sem Backend)

Esta branch (`tinyml-esp32`) executa a **detecção de falhas no pavimento 100% embarcada na ESP32-S3-WROOM-1** usando **TensorFlow Lite Micro (`Chirale_TensorFLowLite`)** quantizado em **INT8**, dispensando o backend Python no notebook.

### O que roda na ESP32-S3
1. **Inferência TinyML INT8 embarcada** ([tinyml_detector.cpp](rover_esp32/tinyml_detector.cpp)):
   - Consome o framebuffer `RGB565` bruto da OV7670 diretamente antes do `frame2jpg()` (sem decodificar JPEG), aplicando redimensionamento para `96×96 int8` na orientação nativa `320×240` (`TINYML_ROTATE_90_CW=0`, compatível com o dataset `split`).
   - Roda em uma task FreeRTOS dedicada de baixa prioridade no **Core 0**, mantendo o `loop()`, o WebSocket e o failsafe de 500 ms determinísticos no **Core 1**.
   - Dois modelos treinados no dataset `split` (709 fotos) já inclusos em Flash:
     - **Padrão (`TINYML_MODEL_LITE=1`)**: `MobileNetV1 α=0.25 INT8` (`308 KB`, **94,6% val / 89,3% test**, ~2× mais rápida e roda com ou sem PSRAM).
     - **Alternativa (`TINYML_MODEL_LITE=0`)**: `MobileNetV2 α=0.35 INT8` (`627 KB`, **93,8% val / 87,5% test** — recomendada com PSRAM).
2. **Painel Web Mobile embarcado** (`http://192.168.4.1/`, [web_ui.h](rover_esp32/web_ui.h)):
   - Basta conectar o celular ou PC na rede Wi-Fi **`RoverPavimento`** (senha `12345678`) e abrir `http://192.168.4.1/`.
   - Exibe vídeo ao vivo da OV7670, borda + selo de alerta em tempo real (**`FALHA DETECTADA`** / **`PISTA NORMAL`**), barra de probabilidade, latência (`ms`), controle de limiar ao vivo (`15%..85%`, padrão `25%`), alerta sonoro opcional, controle D-Pad/WASD dos motores e captura de novas fotos em ZIP.
3. **Stream de vídeo MJPEG** em `http://192.168.4.1:81/stream`, foto avulsa em `/capture` e diagnóstico JSON (incluindo métricas da IA) em `/status`.
4. **Servidor WebSocket** na porta `82` (`ws://192.168.4.1:82`) recebendo comandos de motores `{"left": -255..255, "right": -255..255}` e ajuste de limiar `{"ai_threshold": 15..85}`, transmitindo telemetria + resultado da IA a cada `250 ms`.
5. **Display OLED I2C (SSD1306)** exibindo IP, status da câmera/WS, motores e alerta local da IA (`! FALHA PISO 88% !` ou `IA:Normal 14% 180ms`), inclusive de forma autônoma quando nenhum navegador está conectado.
6. **Failsafe automático de 500 ms** + proteção de sonar (quando ativado).

---

## 1. Mapeamento Real de Pinos (ESP32-S3-WROOM-1)

| Subsistema | Pino no Módulo | GPIO ESP32-S3 | Observação |
| :--- | :--- | :--- | :--- |
| **Câmera OV7670** | `SCL` (SIOC), `SDA` (SIOD) | `GPIO 39`, `GPIO 40` | Barramento `I2C_NUM_1` (isolado do OLED) |
| (Sincronismo) | `HS` (HREF), `VS` (VSYNC) | `GPIO 41`, `GPIO 42` | — |
| (Relógios) | `XLK` (XCLK), `PLK` (PCLK) | `GPIO 1`, `GPIO 2` | XCLK = 6 MHz (zero FB-OVF em jumpers) |
| (Dados `D0..D3`) | `D0`, `D1`, `D2`, `D3` | `GPIO 4`, `5`, `6`, `7` | Barramento paralelo LCD_CAM |
| (Dados `D4..D7`) | `D4`, `D5`, `D6`, `D7` | `GPIO 15`, `16`, `17`, `18` | Barramento paralelo LCD_CAM |
| (Controle OV7670) | `PWDN`, `RESET` (RET) | `GND`, `3.3V` | Ligar fixo na protoboard (`3.3V` na OV7670, nunca 5V!) |
| **Motores (L298N)** | `IN1`, `IN2` | `GPIO 11`, `GPIO 12` | Lado esquerdo (`ENA` com jumper) |
| (4WD — 4 pinos) | `IN3`, `IN4` | `GPIO 13`, `GPIO 14` | Lado direito (`ENB` com jumper) |
| **Display OLED** | `SDA`, `SCL` | `GPIO 8`, `GPIO 9` | Barramento `I2C_NUM_0` (`0x3C` ou `0x3D`) |
| **Sonar** | `SIG` | `GPIO 21` | Sensor ultrassônico 1 pino (trigger + echo) |
| **Alimentação** | `GND` | `GND` | Unir GND da bateria 12V/L298N com GND da ESP32-S3 |

> **Atenção elétrica:** A **ESP32-S3** e o módulo **OV7670** operam em lógica **3.3V**. Alimente a L298N pela bateria 12V e a placa ESP32-S3 pelo regulador de tensão 5V estável (ou USB), mantendo apenas o **GND em comum**.

---

## 2. Como Compilar e Gravar (PlatformIO)

O arquivo [platformio.ini](platformio.ini) oferece ambientes prontos com TinyML embarcado:

- **Padrão — Octal PSRAM (`N4R8`, `N8R8`, `N16R8`) + `MobileNetV1 α=0.25 INT8` (94,6% val / 89,3% test)**:
  ```bash
  pio run -d firmware -e esp32-s3-wroom-1 -t upload
  ```
- **Alternativa — Octal PSRAM + `MobileNetV2 α=0.35 INT8` (93,8% val / 87,5% test)**:
  ```bash
  pio run -d firmware -e esp32-s3-wroom-1-v2 -t upload
  ```
- **Quad PSRAM 2 MB (`N4R2`, `N8R2`, `N16R2`) + `MobileNetV1 α=0.25 INT8`**:
  ```bash
  pio run -d firmware -e esp32-s3-wroom-1-qspi -t upload
  ```
- **Sem PSRAM (`N4`, `N8`, `N16`)** *(usa QQVGA 160x120 + `MobileNetV1 α=0.25 INT8` em DRAM)*:
  ```bash
  pio run -d firmware -e esp32-s3-wroom-1-nopsram -t upload
  ```

> **Dica USB da ESP32-S3-DevKitC-1:** A placa possui duas portas USB-C (`UART` e `USB`). Use preferencialmente a porta **`UART`** (CH340/CP2102) para gravação e Monitor Serial em `115200 baud`. Se conectar na porta **`USB`** nativa, troque `-DARDUINO_USB_CDC_ON_BOOT=0` para `1` em `platformio.ini`.

---

## 3. Como Gravar pela Arduino IDE (Alternativa)

1. Instale o pacote **esp32 by Espressif Systems** (v3.x) no Gerenciador de Placas.
2. Instale as bibliotecas no Library Manager:
   - **WebSockets** (`links2004`)
   - **Adafruit SSD1306** e **Adafruit GFX Library**
   - **Chirale_TensorFlowLite** (`spaziochirale`, v2.0+)
3. Abra `firmware/rover_esp32/rover_esp32.ino`.
4. Em **Ferramentas (Tools)**:
   - **Board:** `ESP32S3 Dev Module`
   - **PSRAM:** `OPI PSRAM` (para `R8`) / `QSPI PSRAM` (para `R2`) / `Disabled` (sem PSRAM — defina `#define TINYML_MODEL_LITE 1` em `config.h`)
   - **Partition Scheme:** `Huge APP (3MB No OTA/1MB SPIFFS)`
5. Clique em **Upload** e confira `[OK] TinyML pronto!` no Monitor Serial (`115200 baud`).

---

## 4. Como Retreinar o Modelo com Mais Fotos

Quando coletar mais fotos pelo botão **Gravar Lote** no painel mobile, rode:

```bash
python ai/train_tinyml_esp32.py --dataset-dir /caminho/dataset --export-firmware
```

Isso gera novamente os headers `firmware/rover_esp32/tinyml_model_v2.h` e `tinyml_model_v1.h` prontos para regravar na placa.
