#include "motor_control.h"
#include "config.h"
#include <Arduino.h>
#include "driver/ledc.h"

// Usa diretamente ESP-IDF LEDC_TIMER_2 + canais 4..7 (LEDC_LOW_SPEED_MODE) para garantir
// isolamento absoluto do LEDC_TIMER_0 / LEDC_CHANNEL_0 usado pelo XCLK da câmera OV7670.
// (No Arduino-ESP32 v3/v4, ledcAttachChannel alocava LEDC_TIMER_0 e a câmera sobrescrevia para 6 MHz!)
static constexpr ledc_mode_t MOTOR_LEDC_MODE = LEDC_LOW_SPEED_MODE;
static constexpr ledc_timer_t MOTOR_LEDC_TIMER = LEDC_TIMER_2;
static constexpr ledc_channel_t PWM_CH_LEFT_A  = LEDC_CHANNEL_4;
static constexpr ledc_channel_t PWM_CH_LEFT_B  = LEDC_CHANNEL_5;
static constexpr ledc_channel_t PWM_CH_RIGHT_A = LEDC_CHANNEL_6;
static constexpr ledc_channel_t PWM_CH_RIGHT_B = LEDC_CHANNEL_7;

static bool g_motorsActive = false;
static int g_currentLeft = 0;
static int g_currentRight = 0;

static void pwmAttach(int pin, ledc_channel_t channel) {
  if (pin < 0) return;
  ledc_channel_config_t chCfg = {};
  chCfg.gpio_num = pin;
  chCfg.speed_mode = MOTOR_LEDC_MODE;
  chCfg.channel = channel;
  chCfg.intr_type = LEDC_INTR_DISABLE;
  chCfg.timer_sel = MOTOR_LEDC_TIMER;
  chCfg.duty = 0;
  chCfg.hpoint = 0;
  esp_err_t err = ledc_channel_config(&chCfg);
  if (err != ESP_OK) {
    Serial.printf("[ERRO MOTOR] Falha ao configurar LEDC pino %d canal %d: 0x%x\n",
                  pin, static_cast<int>(channel), err);
  }
}

static void pwmSetDuty(int pin, ledc_channel_t channel, uint32_t duty) {
  if (pin < 0) return;
  (void)pin;
  // Com resolução de 8 bits (0..255), duty=255 é quase 100% e 256 é 100% contínuo
  uint32_t safeDuty = duty >= 255 ? 256 : duty;
  ledc_set_duty(MOTOR_LEDC_MODE, channel, safeDuty);
  ledc_update_duty(MOTOR_LEDC_MODE, channel);
}

static int clampPwm(int value) {
  if (value > 255) return 255;
  if (value < -255) return -255;
  return value;
}

void motorInit() {
  ledc_timer_config_t timerCfg = {};
  timerCfg.speed_mode = MOTOR_LEDC_MODE;
  timerCfg.duty_resolution = static_cast<ledc_timer_bit_t>(MOTOR_PWM_RES_BITS);
  timerCfg.timer_num = MOTOR_LEDC_TIMER;
  timerCfg.freq_hz = MOTOR_PWM_FREQ_HZ;
  timerCfg.clk_cfg = LEDC_AUTO_CLK;
  esp_err_t err = ledc_timer_config(&timerCfg);
  if (err != ESP_OK) {
    Serial.printf("[ERRO MOTOR] Falha ao configurar LEDC_TIMER_2 (%d Hz): 0x%x\n",
                  MOTOR_PWM_FREQ_HZ, err);
  }

#if MOTOR_DRIVER_6PIN
  pinMode(MOTOR_LEFT_IN1_PIN, OUTPUT);
  pinMode(MOTOR_LEFT_IN2_PIN, OUTPUT);
  pinMode(MOTOR_RIGHT_IN3_PIN, OUTPUT);
  pinMode(MOTOR_RIGHT_IN4_PIN, OUTPUT);

  digitalWrite(MOTOR_LEFT_IN1_PIN, LOW);
  digitalWrite(MOTOR_LEFT_IN2_PIN, LOW);
  digitalWrite(MOTOR_RIGHT_IN3_PIN, LOW);
  digitalWrite(MOTOR_RIGHT_IN4_PIN, LOW);

  pwmAttach(MOTOR_LEFT_PWM_PIN, PWM_CH_LEFT_A);
  pwmAttach(MOTOR_RIGHT_PWM_PIN, PWM_CH_RIGHT_A);
#else
  pwmAttach(MOTOR_LEFT_IN1_PIN, PWM_CH_LEFT_A);
  pwmAttach(MOTOR_LEFT_IN2_PIN, PWM_CH_LEFT_B);
  pwmAttach(MOTOR_RIGHT_IN3_PIN, PWM_CH_RIGHT_A);
  pwmAttach(MOTOR_RIGHT_IN4_PIN, PWM_CH_RIGHT_B);
#endif

  motorStop();
  Serial.printf("[OK] Motores L298N ativos em LEDC_TIMER_2 (%u Hz) — IN1=%d IN2=%d IN3=%d IN4=%d\n",
                static_cast<unsigned>(ledc_get_freq(MOTOR_LEDC_MODE, MOTOR_LEDC_TIMER)),
                MOTOR_LEFT_IN1_PIN, MOTOR_LEFT_IN2_PIN, MOTOR_RIGHT_IN3_PIN, MOTOR_RIGHT_IN4_PIN);
}

static void driveSingleSide(
    int speed,
    bool invert,
    int pwmPin,
    int inAPin,
    int inBPin,
    ledc_channel_t chA,
    ledc_channel_t chB
) {
  int clamped = clampPwm(speed);
  if (invert) {
    clamped = -clamped;
  }

#if MOTOR_DRIVER_6PIN
  (void)chB;
  if (clamped > 0) {
    digitalWrite(inAPin, HIGH);
    digitalWrite(inBPin, LOW);
    pwmSetDuty(pwmPin, chA, static_cast<uint32_t>(clamped));
  } else if (clamped < 0) {
    digitalWrite(inAPin, LOW);
    digitalWrite(inBPin, HIGH);
    pwmSetDuty(pwmPin, chA, static_cast<uint32_t>(-clamped));
  } else {
    digitalWrite(inAPin, LOW);
    digitalWrite(inBPin, LOW);
    pwmSetDuty(pwmPin, chA, 0);
  }
#else
  (void)pwmPin;
  if (clamped > 0) {
    pwmSetDuty(inAPin, chA, static_cast<uint32_t>(clamped));
    pwmSetDuty(inBPin, chB, 0);
  } else if (clamped < 0) {
    pwmSetDuty(inAPin, chA, 0);
    pwmSetDuty(inBPin, chB, static_cast<uint32_t>(-clamped));
  } else {
    pwmSetDuty(inAPin, chA, 0);
    pwmSetDuty(inBPin, chB, 0);
  }
#endif
}

void motorSetSpeeds(int left, int right) {
  int safeLeft = clampPwm(left);
  int safeRight = clampPwm(right);

  driveSingleSide(
      safeLeft,
      INVERT_LEFT_MOTOR,
      MOTOR_LEFT_PWM_PIN,
      MOTOR_LEFT_IN1_PIN,
      MOTOR_LEFT_IN2_PIN,
      PWM_CH_LEFT_A,
      PWM_CH_LEFT_B
  );

  driveSingleSide(
      safeRight,
      INVERT_RIGHT_MOTOR,
      MOTOR_RIGHT_PWM_PIN,
      MOTOR_RIGHT_IN3_PIN,
      MOTOR_RIGHT_IN4_PIN,
      PWM_CH_RIGHT_A,
      PWM_CH_RIGHT_B
  );

  g_currentLeft = safeLeft;
  g_currentRight = safeRight;
  g_motorsActive = (safeLeft != 0 || safeRight != 0);
}

void motorStop() {
  motorSetSpeeds(0, 0);
}

bool motorIsActive() {
  return g_motorsActive;
}

int motorGetLeft() {
  return g_currentLeft;
}

int motorGetRight() {
  return g_currentRight;
}
