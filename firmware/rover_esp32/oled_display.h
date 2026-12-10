#ifndef ROVER_OLED_DISPLAY_H
#define ROVER_OLED_DISPLAY_H

#include <stdint.h>

struct OledStatus {
  const char *ipText;
  bool cameraOk;
  uint8_t wsClients;
  int leftPwm;
  int rightPwm;
  float sonarCm;
  bool obstacleStop;
  bool failsafeActive;
  int potholesDetected;
  bool aiReady;
  bool aiFault;
  float aiProb;
  uint32_t aiMs;
};

bool oledInit();
bool oledIsReady();
void oledShowBootMessage(const char *line1, const char *line2);
void oledUpdate(const OledStatus &status);

#endif // ROVER_OLED_DISPLAY_H
