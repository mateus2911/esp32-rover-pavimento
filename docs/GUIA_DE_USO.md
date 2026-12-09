# Guia de Uso — Rover de Inspeção de Pavimento (ESP32-S3 + OV7670)

Este guia explica passo a passo como operar o carrinho, visualizar a câmera ao vivo, capturar imagens para o dataset e gravar o firmware — tanto **direto pelo smartphone Android (sem PC)** quanto **pelo computador (servidor Python)**.

---

## 1. Uso pelo Smartphone Android (Sem PC — Recomendado para Campo)

A própria **ESP32-S3** hospeda uma interface web mobile completa na porta `80`, totalmente independente do computador.

### Passo a passo
1. **Ligue o carrinho** (alimente a placa ESP32-S3 em 5V estável / powerbank USB e a ponte H L298N na bateria 12V, com GND em comum).
2. No smartphone Android, conecte-se à rede Wi-Fi criada pela placa:
   - **Rede (SSID):** `RoverPavimento`
   - **Senha:** `12345678`
   - *Importante:* se o Android exibir o aviso *"Esta rede Wi-Fi não tem acesso à internet"*, toque na notificação e selecione **Manter conexão / Conectar mesmo assim** (ou desative temporariamente os dados móveis se o navegador não abrir o IP local).
3. Abra o **Google Chrome** no celular e acesse:
   - **`http://192.168.4.1`** *(se digitar `http://192.168.4.1:81`, ele redireciona automaticamente para a porta 80).*

### Recursos do Painel Mobile (`http://192.168.4.1`)
- **Status no topo:** `Câm OK` (vídeo conectado na porta `81`) e `Motores OK` (WebSocket conectado na porta `82`).
- **Vídeo ao vivo em pé:** já inicia rotacionado em **90° horário** (`240×320`). Se mudar a posição física da câmera no chassi, use o botão **`Girar: 90°`** para alternar entre `0°`, `90°`, `180°` e `270°`.
- **Controles do carrinho:**
  - Segure os botões touch **`▲`** (frente), **`▼`** (ré), **`◀`** (esquerda), **`▶`** (direita) ou toque em **`PARAR`** para parada imediata.
  - Ajuste a força dos motores no slider **`Velocidade (PWM)`** (`80` a `255`).
  - *Segurança:* se o celular perder conexão ou ficar mais de `500 ms` sem enviar sinal, o failsafe da ESP32-S3 desliga os motores automaticamente.
- **Captura de imagens para o dataset (salvas em *Downloads* do celular, já em pé):**
  - **`Tirar Foto (.jpg)`**: baixa uma foto avulsa imediatamente (`rover_YYYYMMDD_HHMMSS_mmm.jpg`).
  - **`Gravar Lote (2/s)`**: captura 2 imagens por segundo na memória do navegador (até 250 fotos por lote) sem travar o celular com múltiplos pop-ups de download.
  - **`Baixar ZIP (N)`**: empacota todas as fotos capturadas no lote em um único arquivo **`rover_dataset_YYYYMMDD_HHMMSS.zip`** e faz o download direto para o celular.
  - **`Limpar`**: esvazia o lote atual da memória para iniciar uma nova coleta.

---

## 2. Uso pelo Computador (Servidor Python FastAPI)

Use este modo quando quiser salvar as imagens diretamente na pasta `ai/dataset/raw/` do projeto no PC (ou preparar o ambiente para voltar a usar a detecção por IA no futuro).

### Pré-requisitos (primeira vez no PC)
Crie o ambiente virtual e instale as dependências com `uv` (Python 3.12):
```powershell
uv venv --python 3.12 .venv
uv pip install --python .venv\Scripts\python.exe -e ".[dev]"
```

Crie o arquivo `.env` a partir do `.env.example`:
```powershell
Copy-Item .env.example .env
```

### Rodando o servidor no PC
1. Inicie o servidor em **modo real** (conecta na ESP32-S3 em `192.168.4.1`):
   ```powershell
   .\.venv\Scripts\python.exe -m backend --real --host 0.0.0.0 --port 8000
   ```
   *(Para testar sem hardware conectado, use `--mock` no lugar de `--real`.)*
2. Conecte o Wi-Fi do computador na rede **`RoverPavimento`** (senha `12345678`).
3. Abra no navegador: **`http://localhost:8000`**

### Atalhos no painel do PC
| Tecla / Controle | Ação |
| :--- | :--- |
| **`W` / `S` / `A` / `D`** | Frente / Ré / Esquerda / Direita |
| **`Espaço`** | Parada de emergência imediata |
| **`F`** | Tirar foto avulsa (salva em `ai/dataset/raw/`) |
| **`C`** | Ligar / desligar captura contínua (3 fotos/s em `ai/dataset/raw/`) |

> **Dica:** Também é possível controlar o servidor do PC pelo celular conectando **ambos** no Wi-Fi `RoverPavimento` e abrindo `http://<IP-DO-PC>:8000` (geralmente `http://192.168.4.2:8000`) no Chrome do Android.

---

## 3. Como Compilar e Gravar o Firmware na ESP32-S3

O projeto utiliza **PlatformIO** configurado em [firmware/platformio.ini](../firmware/platformio.ini).

### Gravação via terminal (PowerShell)
1. Conecte a ESP32-S3 ao PC via cabo USB-C:
   - Porta **`UART`** (CH343/CH340): gravação + Monitor Serial em `115200 baud`.
   - Porta **`USB`** (USB-Serial/JTAG nativa): gravação mais rápida (~7 s).
2. Descubra a porta COM conectada:
   ```powershell
   pio device list
   ```
3. Compile e grave (substitua `COM5` pela porta detectada):
   ```powershell
   pio run -d firmware -e esp32-s3-wroom-1 -t upload --upload-port COM5
   ```

---

## 4. Ajustes Rápidos de Configuração

### No firmware ([firmware/rover_esp32/config.h](../firmware/rover_esp32/config.h))
- **Inverter sentido de algum lado do motor:** altere `INVERT_LEFT_MOTOR` (`true` atualmente) ou `INVERT_RIGHT_MOTOR` (`false` atualmente).
- **Reativar o sensor ultrassônico (Sonar):** mude `#define SONAR_ENABLED 0` para `1` (e `#define SONAR_OBSTACLE_STOP_DEFAULT true` se quiser freio frontal automático).
- **Rede Wi-Fi:** altere `WIFI_AP_SSID` / `WIFI_AP_PASS` ou troque `ROVER_WIFI_USE_AP` para `false` para conectar em um roteador existente.

### No backend (`.env`)
- **Rotação da câmera no PC:** `ROVER_CAMERA_ROTATION=90` (valores aceitos: `0`, `90`, `180`, `270`).
- **Reativar detecção de buracos (IA/OpenCV):** altere `ROVER_DETECTOR_MODE=off` para `auto` (ou `onnx` / `opencv`) e remova o atributo `hidden` das seções correspondentes em [frontend/index.html](../frontend/index.html).

---

## 5. Endpoints de Diagnóstico da ESP32-S3

Com o dispositivo conectado no Wi-Fi `RoverPavimento`, você pode acessar diretamente no navegador:
- `http://192.168.4.1/` — Painel mobile completo (porta `80`)
- `http://192.168.4.1/status` ou `:81/status` — JSON de saúde (câmera, PSRAM, heap livre, frames enviados, erros)
- `http://192.168.4.1:81/stream` — Stream MJPEG puro
- `http://192.168.4.1:81/capture` — Captura JPEG avulsa direta da placa
- `http://192.168.4.1:81/colorbar?on=1` (`?on=0` desliga) — Barras de cor internas da OV7670 para testar integridade da fiação `D0..D7` e `PCLK`
- `http://192.168.4.1:81/swap?on=1` (`?on=0` desliga) — Inverte endianness `RGB565` em tempo real

---

## 6. Solução Rápida de Problemas

| Sintoma | O que verificar |
| :--- | :--- |
| Página `http://192.168.4.1` não abre no Android | Desative os **Dados Móveis** temporariamente ou confirme no aviso do Wi-Fi para **manter conexão sem internet**. |
| Vídeo parou ou ficou preto no celular | Toque em **`Reconectar Vídeo`** no painel mobile. Verifique se não há outra aba/PC conectado ao mesmo tempo no `/stream`. |
| Motores não giram | Verifique se a bateria 12V da L298N está ligada, se os jumpers `ENA`/`ENB` estão encaixados e se o `GND` da L298N está ligado ao `GND` da ESP32-S3. |
| Aumento de faixas coloridas no vídeo | Verifique a firmeza dos jumpers `PCLK` (`GPIO 2`), `HREF` (`GPIO 41`), `VSYNC` (`GPIO 42`) e `3.3V`/`GND` da câmera OV7670. |
