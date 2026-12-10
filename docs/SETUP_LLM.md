# Runbook para LLM — Setup, Gravação do Firmware e Execução em Outro PC

> **Instrução para a LLM / Agente:** Siga as etapas abaixo em ordem para preparar este projeto em um computador novo, compilar e gravar o firmware na **ESP32-S3-WROOM-1**, conectar ao carrinho e iniciar o painel de controle, detecção de buracos e coleta de dataset.
> **Não invente valores, portas ou resultados:** execute os comandos, valide as saídas e pare para pedir ação manual ao usuário apenas nos pontos marcados como **[AÇÃO DO USUÁRIO]**.

---

## Contexto do Repositório

- **Repositório:** `https://github.com/mateus2911/esp32-rover-pavimento.git`
- **Branch de trabalho:** `teste`
- **Hardware atual:** **ESP32-S3-WROOM-1** + câmera externa **OV7670** (jumpers nos GPIOs `1, 2, 4..7, 15..18, 39..42`) + Ponte H **L298N** (4 pinos: `IN1..IN4` nos GPIOs `11..14`, jumpers em `ENA/ENB`) + **Display OLED I2C** (`SDA=8, SCL=9`) + **Sonar 1 pino `SIG`** (`GPIO 21`).
- **Contratos de rede (ESP32-S3 em SoftAP):**
  - Wi-Fi SSID: `RoverPavimento` | Senha: `12345678` | IP: `192.168.4.1`
  - Stream MJPEG: `http://192.168.4.1:81/stream` (e `/capture`, `/status`)
  - WebSocket motores + telemetria: `ws://192.168.4.1:82` (JSON `{"left": -255..255, "right": -255..255}`, *failsafe* de 500 ms)
- **Detector de IA:** modo `auto` usa `ai/models/pavement_yolov8n.onnx` via `onnxruntime` se presente; caso contrário, ativa automaticamente o detector OpenCV clássico em tempo real.
- **Regra importante sobre `.env` e testes:** mantenha `ROVER_MOCK_MODE=true` no `.env` local para que `pytest` continue passando sem hardware conectado. Para rodar com o carrinho real, use `python -m backend --real` (que sobrescreve `ROVER_MOCK_MODE=false` apenas em tempo de execução).

---

## Etapa 1 — Clonar ou Atualizar na Branch `teste`

```bash
git fetch origin
git checkout teste
git pull origin teste
```

Confirme com `git branch --show-current` que a saída é `teste`.

---

## Etapa 2 — Configurar Ambiente Python e Validar Backend

O projeto exige **Python `>=3.11,<3.14`** (definido em `pyproject.toml`).

```bash
uv venv .venv --python 3.12
uv pip install --python .venv/bin/python -e ".[dev]"
test -f .env || cp .env.example .env
.venv/bin/pytest -v
```

- **Critério de sucesso:** todos os testes devem passar (`12 passed`).

---

## Etapa 3 — Compilar o Firmware para ESP32-S3-WROOM-1

O `firmware/platformio.ini` possui 3 ambientes prontos conforme a variante do módulo ESP32-S3-WROOM-1:
- `esp32-s3-wroom-1` *(padrão — Octal PSRAM: N4R8 / N8R8 / N16R8)*
- `esp32-s3-wroom-1-qspi` *(Quad PSRAM: N4R2 / N8R2 / N16R2)*
- `esp32-s3-wroom-1-nopsram` *(sem PSRAM: N4 / N8 / N16)*

```bash
pio run -d firmware -e esp32-s3-wroom-1
```

---

## Etapa 4 — Gravar o Firmware na ESP32-S3-WROOM-1

1. Verifique a porta serial (`pio device list` / `ls -l /dev/ttyUSB* /dev/ttyACM*`).
2. **[AÇÃO DO USUÁRIO]:** conecte a ESP32-S3-WROOM-1 ao computador via cabo USB de dados (preferencialmente na porta `UART` da placa).
3. Faça o upload (substitua o `-e` se a placa for QSPI ou sem PSRAM):
   ```bash
   pio run -d firmware -e esp32-s3-wroom-1 -t upload
   ```
4. *(Recomendado)* Confira o boot no monitor serial (`115200 baud`):
   ```bash
   pio device monitor -d firmware -b 115200
   ```
   - Saída esperada inclui:
     - `[OK] Display OLED SSD1306 ativo...` *(ou aviso se desconectado)*
     - `[OK] Sonar (1 pino SIG) configurado no GPIO 21`
     - `[OK] Câmera detectada (PID: 0x76) e configurada (RGB565 -> MJPEG).`
     - `[OK] SoftAP criado! SSID: RoverPavimento | Senha: 12345678`
     - `[OK] Servidor HTTP/MJPEG ativo na porta 81 (/stream, /capture, /status)`
     - `[OK] WebSocket de motores/telemetria ativo na porta 82`

---

## Etapa 5 — Conectar ao Wi-Fi do Carrinho e Testar Operação Real

1. **[AÇÃO DO USUÁRIO]:** ligue a bateria 12V + regulador da ESP32-S3 e conecte o notebook no Wi-Fi `RoverPavimento` (senha `12345678`).
2. Valide conectividade com a ESP32-S3:
   ```bash
   curl -sS --max-time 3 http://192.168.4.1:81/status
   ```
3. Inicie o backend em **modo real**:
   ```bash
   .venv/bin/python -m backend --real
   ```
4. Abra **`http://localhost:8000`** no navegador e confira:
   - Badge **`ESP32-S3 Conectada`**, **`WS Conectado`** e **`IA: OPENCV`** (ou **`ONNX`** se houver modelo em `ai/models/`).
   - Vídeo anotado ao vivo + distância do **Sonar** + **Lista de Falhas Detectadas**.
   - Controles **`W / A / S / D`**, parada de emergência **`Espaço`**, foto **`F`** e captura contínua **`C`**.
