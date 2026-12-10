#ifndef ROVER_CAMERA_STREAM_H
#define ROVER_CAMERA_STREAM_H

bool cameraInit();
bool cameraIsReady();
bool cameraIsStreaming();
bool cameraGrabFrameForTinyMl();
bool startCameraStreamServer();
void cameraHandleSerialCommand(char cmd);

#endif // ROVER_CAMERA_STREAM_H
