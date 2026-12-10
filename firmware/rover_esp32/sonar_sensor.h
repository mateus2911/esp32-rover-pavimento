#ifndef ROVER_SONAR_SENSOR_H
#define ROVER_SONAR_SENSOR_H

void sonarInit();
void sonarUpdate();
float sonarGetDistanceCm();
bool sonarHasValidReading();
bool sonarHasObstacleWarn();
bool sonarHasObstacleStop();
bool sonarIsObstacleStopEnabled();
void sonarSetObstacleStopEnabled(bool enabled);

#endif // ROVER_SONAR_SENSOR_H
