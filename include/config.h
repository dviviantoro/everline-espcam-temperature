#pragma once

// To join your own network, copy secrets.example.h to secrets.h and fill it in.
// secrets.h is not committed. Without it the board starts an access point.
#if __has_include("secrets.h")
#include "secrets.h"
#endif
#ifndef WIFI_SSID
#define WIFI_SSID     ""
#define WIFI_PASSWORD ""
#endif

// Access point used when WIFI_SSID is empty or the connection fails.
#define AP_SSID       "ESP32-CAM-Test"
#define AP_PASSWORD   "esp32cam123"  // at least 8 characters

// Frames measured per resolution in the self-test.
#define TEST_FRAMES   10

// MLX90614 temperature sensor (optional). Don't move it to GPIO 12 or 2: the
// pull-ups on the sensor board would stop the ESP32 from booting or flashing.
#define MLX_SDA_PIN   13
#define MLX_SCL_PIN   14
