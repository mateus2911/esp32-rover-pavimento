#ifndef ROVER_CAMERA_PINS_H
#define ROVER_CAMERA_PINS_H

// =============================================================================
// Pinagem real da câmera externa OV7670 na ESP32-S3-WROOM-1 (ligada por jumpers)
// Conforme diagrama de pinagem do grupo (Drive / Artigo Tabela 2):
//   - SCCB: SCL -> GPIO 39 | SDA -> GPIO 40 (usa I2C_NUM_1, isolado do OLED)
//   - Sincronismo: HS (HREF) -> GPIO 41 | VS (VSYNC) -> GPIO 42
//   - Relógios: XLK (XCLK) -> GPIO 1 | PLK (PCLK) -> GPIO 2
//   - Dados paralelos 8 bits:
//       D0..D3 -> GPIO 4, 5, 6, 7
//       D4..D7 -> GPIO 15, 16, 17, 18
//   - Pinos de controle na protoboard:
//       PWDN  -> GND (sempre ativa)
//       RESET -> 3.3V (ou pull-up para 3.3V)
//
// Todos os pinos evitam GPIOs reservados da Flash/Octal PSRAM (26..37),
// strapping pins críticos (0, 3, 45, 46), USB (19, 20) e UART0 (43, 44).
// =============================================================================

#define PWDN_GPIO_NUM  -1
#define RESET_GPIO_NUM -1

#define SIOC_GPIO_NUM  39  // SCL (OV7670 SIOC)
#define SIOD_GPIO_NUM  40  // SDA (OV7670 SIOD)

#define HREF_GPIO_NUM  41  // HS  (OV7670 HREF)
#define VSYNC_GPIO_NUM 42  // VS  (OV7670 VSYNC)

#define XCLK_GPIO_NUM   1  // XLK (OV7670 XCLK)
#define PCLK_GPIO_NUM   2  // PLK (OV7670 PCLK)

#define Y2_GPIO_NUM     4  // D0
#define Y3_GPIO_NUM     5  // D1
#define Y4_GPIO_NUM     6  // D2
#define Y5_GPIO_NUM     7  // D3
#define Y6_GPIO_NUM    15  // D4
#define Y7_GPIO_NUM    16  // D5
#define Y8_GPIO_NUM    17  // D6
#define Y9_GPIO_NUM    18  // D7

#endif // ROVER_CAMERA_PINS_H
