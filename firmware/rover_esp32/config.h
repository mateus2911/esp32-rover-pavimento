#ifndef ROVER_CONFIG_H
#define ROVER_CONFIG_H

// =============================================================================
// 1. CONFIGURAÇÃO DE REDE WI-FI (ESP32-S3-WROOM-1)
// =============================================================================
// true  = ESP32-S3 cria rede Wi-Fi própria (SoftAP) no IP 192.168.4.1 (padrão)
// false = ESP32-S3 conecta em uma rede Wi-Fi / hotspot existente (STA)
#define ROVER_WIFI_USE_AP true

#define WIFI_AP_SSID "RoverPavimento"
#define WIFI_AP_PASS "12345678" // Mínimo 8 caracteres para WPA2
#define WIFI_AP_CHANNEL 1
#define WIFI_AP_MAX_CLIENTS 4

// Usado apenas se ROVER_WIFI_USE_AP == false
#define WIFI_STA_SSID "NOME_DA_SUA_REDE"
#define WIFI_STA_PASS "SENHA_DA_SUA_REDE"

// Portas dos servidores (devem bater com .env / backend/config.py)
#define UI_HTTP_PORT     80 // http://192.168.4.1/ (painel web mobile embarcado)
#define STREAM_HTTP_PORT 81 // http://192.168.4.1:81/stream
#define CONTROL_WS_PORT  82 // ws://192.168.4.1:82

// =============================================================================
// 2. SEGURANÇA (FAILSAFE) E PONTE H L298N (4 PINOS — TRAÇÃO 4WD)
// =============================================================================
// Desliga os motores automaticamente se ficar mais de 500 ms sem comando
#define FAILSAFE_TIMEOUT_MS 500

// Frequência PWM em Hz (2 kHz funciona bem na L298N com motores DC de redução)
#define MOTOR_PWM_FREQ_HZ 2000
#define MOTOR_PWM_RES_BITS 8 // Resolução de 8 bits (0..255)

// Modo da Ponte H:
// 0 = 4 pinos (PWM direto em IN1/IN2 e IN3/IN4, jumpers mantidos em ENA/ENB na L298N) -> PADRÃO ATUAL
// 1 = 6 pinos (ENA + IN1 + IN2 e ENB + IN3 + IN4)
#define MOTOR_DRIVER_6PIN 0

// Mapeamento real da Ponte H L298N na ESP32-S3 (conforme pinagem do grupo)
#define MOTOR_LEFT_IN1_PIN  11 // IN1 (Lado esquerdo A)
#define MOTOR_LEFT_IN2_PIN  12 // IN2 (Lado esquerdo B)
#define MOTOR_RIGHT_IN3_PIN 13 // IN3 (Lado direito A)
#define MOTOR_RIGHT_IN4_PIN 14 // IN4 (Lado direito B)

// Não utilizados em modo 4 pinos (mantidos apenas por compatibilidade se MOTOR_DRIVER_6PIN == 1)
#define MOTOR_LEFT_PWM_PIN  -1
#define MOTOR_RIGHT_PWM_PIN -1

// Inverta para true caso algum lado gire ao contrário na montagem do chassi
#define INVERT_LEFT_MOTOR  true
#define INVERT_RIGHT_MOTOR false

// =============================================================================
// 3. CÂMERA EXTERNA VGA OV7670 (SEM JPEG POR HARDWARE)
// =============================================================================
// IMPORTANTE: Diferente da OV2640, a OV7670 NÃO gera JPEG em hardware.
// Capturamos em RGB565 e convertemos para JPEG em software (frame2jpg) na ESP32-S3.
//
// XCLK=6 MHz + PLL desativado (DBLV=0x0A, 1x) + CLKRC=0x00 + drive suave (COM2=0x00)
// gera PCLK=3 MHz (limite máximo com ZERO FB-OVF nos jumpers em QVGA 320x240)
#define CAMERA_XCLK_FREQ_HZ 6000000
#define CAMERA_SCCB_I2C_PORT 1 // Usa I2C_NUM_1 (GPIO 39/40), deixando I2C_NUM_0 livre para o OLED

// Com PSRAM: QVGA (320x240) com 1 framebuffer em PSRAM (evita overlap Wi-Fi TX + DMA)
// Sem PSRAM: QQVGA (160x120) com 1 framebuffer (~38 KB em DRAM interna)
#define CAMERA_FRAME_SIZE_PSRAM FRAMESIZE_QVGA
#define CAMERA_FRAME_SIZE_DRAM  FRAMESIZE_QQVGA

// Qualidade do conversor frame2jpg (escala 1..100, MAIOR = melhor qualidade)
// 64 melhora a nitidez de bordas/falhas mantendo frames compactos (~9-10 KB) para evitar rajadas TCP longas sobre o DMA
#define CAMERA_SW_JPEG_QUALITY      64
// Qualidade mais alta para capturas avulsas (/capture)
#define CAMERA_CAPTURE_JPEG_QUALITY 80

// Núcleo do servidor /stream (captura + JPEG). Core 1 separa o vídeo da inferência TinyML (Core 0)
#define STREAM_HTTPD_CORE 1

// Quantidade de frames descartados no boot para estabilizar AWB/AEC da OV7670
#define CAMERA_WARMUP_FRAMES 6

// Ajuste se a câmera estiver montada invertida no suporte
#define CAMERA_VFLIP   false
#define CAMERA_HMIRROR false

// =============================================================================
// 4. DISPLAY OLED I2C (TELEMETRIA LOCAL)
// =============================================================================
#define OLED_ENABLED    1
#define OLED_SDA_PIN    8
#define OLED_SCL_PIN    9
#define OLED_WIDTH      128
#define OLED_HEIGHT     64
#define OLED_I2C_ADDR   0x3C // Fallback automático para 0x3D se não responder
#define OLED_REFRESH_MS 1000

// =============================================================================
// 5. SENSOR ULTRASSÔNICO / SONAR (DESATIVADO POR ENQUANTO — MODO CAPTURA)
// =============================================================================
#define SONAR_ENABLED               0
#define SONAR_SIG_PIN               21
#define SONAR_READ_INTERVAL_MS      150   // Leitura a ~6.6 Hz sem travar o loop
#define SONAR_TIMEOUT_US            15000 // ~257 cm máx (evita bloquear WebSocket)
#define SONAR_MIN_VALID_CM          2.5f
#define SONAR_MAX_VALID_CM          250.0f
#define SONAR_OBSTACLE_WARN_CM      25.0f // Alerta visual no OLED e painel web
#define SONAR_OBSTACLE_STOP_CM      15.0f // Distância para freio de segurança frontal
#define SONAR_OBSTACLE_STOP_DEFAULT false // Desativado enquanto sonar estiver desligado

// Intervalo de envio de telemetria via WebSocket para o painel embarcado
#define TELEMETRY_INTERVAL_MS 250

// =============================================================================
// 6. TINYML EMBARCADO NA ESP32-S3 (INFERÊNCIA LOCAL SEM BACKEND)
// =============================================================================
// 1 = roda inferência TFLite Micro INT8 localmente na ESP32-S3
// 0 = desativa IA local (volta ao modo passivo recebendo alertas externos via WS)
#ifndef TINYML_ENABLED
#define TINYML_ENABLED 1
#endif

// 0 = MobileNetV2 alpha=0.35 INT8 (627 KB, 93.8% val / 87.5% test no split)
// 1 = MobileNetV1 alpha=0.25 INT8 (308 KB, 94.6% val / 89.3% test no split, ~2x mais rápida)
#ifndef TINYML_MODEL_LITE
#define TINYML_MODEL_LITE 1
#endif

// 0 = usa orientação nativa 320x240 da OV7670 (padrão do dataset split/)
// 1 = rotaciona 90° horário no resize (apenas se treinar com fotos 240x320)
#ifndef TINYML_ROTATE_90_CW
#define TINYML_ROTATE_90_CW 0
#endif

// Limiar padrão de probabilidade [0.0..1.0] para acusar "FALHA DETECTADA"
#define TINYML_FAULT_THRESHOLD 0.25f

// Suavização exponencial (EMA) entre inferências consecutivas (1.0 = sem suavização)
#define TINYML_EMA_ALPHA 0.55f

// RAM interna mínima que deve sobrar após mover a Tensor Arena para SRAM (Wi-Fi, lwIP, httpd, JPEG).
// Se não couber com essa folga, a arena permanece na PSRAM (mais lenta, mas segura).
#define TINYML_INTERNAL_RAM_RESERVE (110 * 1024)

// Intervalo (ms) para captura autônoma quando nenhum navegador está assistindo /stream
#define TINYML_AUTONOMOUS_INTERVAL_MS 450

#endif // ROVER_CONFIG_H
