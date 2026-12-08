# Firmware Arduino / PlatformIO — ESP32-S3-WROOM-1 + OV7670 + L298N + OLED + Sonar

Este firmware implementa na **ESP32-S3-WROOM-1**:
1. **Stream de vídeo MJPEG** da câmera externa **OV7670** em `http://192.168.4.1:81/stream` (porta `81`), foto avulsa em `/capture` e diagnóstico JSON em `/status`.
   - Como a OV7670 **não gera JPEG em hardware** (diferente da OV2640), o firmware captura em `RGB565` (com XCLK estável de `10 MHz` para cabos jumpers) e converte para JPEG em software via `frame2jpg()`.
   - O barramento SCCB da câmera fica isolado em `I2C_NUM_1` (`GPIO 39/40`), sem conflito com o OLED em `I2C_NUM_0` (`GPIO 8/9`).
2. **Servidor WebSocket** na porta `82` (`ws://192.168.4.1:82`) recebendo `{"left": -255..255, "right": -255..255}`, alertas de buracos `{"potholes": N}` e controle do freio sonar `{"obstacle_stop": 0|1}`, além de transmitir telemetria do sonar/câmera de volta ao backend.
3. **Controle PWM dos motores (L298N 4 pinos)** com jumpers mantidos em `ENA`/`ENB` e PWM direto em `IN1..IN4`, compatível com Arduino-ESP32 v2.x e v3.x.
4. **Display OLED I2C (SSD1306)** exibindo IP, status da câmera/WS, distância do sonar, PWM dos motores e alerta visual de buraco detectado pela IA.
5. **Sensor Ultrassônico (1 pino `SIG`)** com filtro de mediana de 3 amostras e freio frontal de segurança (permite ré e giro livremente).
6. **Failsafe automático de 500 ms**: desliga os motores se perder conexão ou ficar mais de 500 ms sem receber comandos.

---

## 1. Mapeamento Real de Pinos (ESP32-S3-WROOM-1)

| Subsistema | Pino no Módulo | GPIO ESP32-S3 | Observação |
| :--- | :--- | :--- | :--- |
| **Câmera OV7670** | `SCL` (SIOC), `SDA` (SIOD) | `GPIO 39`, `GPIO 40` | Barramento `I2C_NUM_1` (isolado do OLED) |
| (Sincronismo) | `HS` (HREF), `VS` (VSYNC) | `GPIO 41`, `GPIO 42` | — |
| (Relógios) | `XLK` (XCLK), `PLK` (PCLK) | `GPIO 1`, `GPIO 2` | XCLK = 10 MHz (mais estável em jumpers) |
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

O arquivo [platformio.ini](platformio.ini) oferece 3 ambientes conforme a variante gravada na tampa metálica do módulo **ESP32-S3-WROOM-1**:

- **Padrão — Octal PSRAM (`N4R8`, `N8R8`, `N16R8`)**:
  ```bash
  pio run -d firmware -e esp32-s3-wroom-1 -t upload
  ```
- **Quad PSRAM 2 MB (`N4R2`, `N8R2`, `N16R2`)**:
  ```bash
  pio run -d firmware -e esp32-s3-wroom-1-qspi -t upload
  ```
- **Sem PSRAM (`N4`, `N8`, `N16`)** *(usa QQVGA 160x120 em DRAM automaticamente)*:
  ```bash
  pio run -d firmware -e esp32-s3-wroom-1-nopsram -t upload
  ```

> **Dica USB da ESP32-S3-DevKitC-1:** A placa possui duas portas USB-C (`UART` e `USB`). Use preferencialmente a porta **`UART`** (CH340/CP2102) para gravação e Monitor Serial em `115200 baud`. Se conectar na porta **`USB`** nativa, troque `-DARDUINO_USB_CDC_ON_BOOT=0` para `1` em `platformio.ini`.

---

## 3. Como Gravar pela Arduino IDE (Alternativa)

1. Instale o pacote **esp32 by Espressif Systems** (v3.x) no Gerenciador de Placas.
2. Instale as bibliotecas:
   - **WebSockets** (`links2004`)
   - **Adafruit SSD1306** e **Adafruit GFX Library**
3. Abra `firmware/rover_esp32/rover_esp32.ino`.
4. Em **Ferramentas (Tools)**:
   - **Board:** `ESP32S3 Dev Module`
   - **PSRAM:** `OPI PSRAM` (para `R8`) / `QSPI PSRAM` (para `R2`) / `Disabled` (sem PSRAM)
   - **Partition Scheme:** `Huge APP (3MB No OTA/1MB SPIFFS)`
5. Clique em **Upload** e confira a inicialização no Monitor Serial (`115200 baud`).
