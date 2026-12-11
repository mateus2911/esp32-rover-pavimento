#ifndef ROVER_CAMERA_STREAM_H
#define ROVER_CAMERA_STREAM_H

#include <stdint.h>

bool cameraInit();
bool cameraIsReady();
bool cameraIsStreaming();
uint32_t cameraGetFramesSent();
bool cameraGrabFrameForTinyMl();
bool startCameraStreamServer();
void cameraHandleSerialCommand(char cmd);

#endif // ROVER_CAMERA_STREAM_H
