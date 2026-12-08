#pragma once

#include <Arduino.h>
#include <esp_camera.h>

bool camBegin();
bool camReady();
const char *camSensorName();
framesize_t camMaxFrameSize();  // largest size the buffers and sensor support

void camSetFlash(bool on);
bool camFlash();

// Hold one of these while touching the camera: the self-test and the web
// server run in different tasks.
class CamLock {
public:
  CamLock();
  ~CamLock();
  CamLock(const CamLock &) = delete;
  CamLock &operator=(const CamLock &) = delete;
};
