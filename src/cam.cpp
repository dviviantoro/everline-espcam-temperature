#include "cam.h"
#include "camera_pins.h"

static SemaphoreHandle_t mutex = nullptr;
static bool ready = false;
static bool flashOn = false;
static const char *sensorName = "none";
static framesize_t maxFrameSize = FRAMESIZE_SVGA;

CamLock::CamLock() { xSemaphoreTake(mutex, portMAX_DELAY); }
CamLock::~CamLock() { xSemaphoreGive(mutex); }

bool camBegin() {
  mutex = xSemaphoreCreateMutex();
  pinMode(FLASH_LED_PIN, OUTPUT);
  camSetFlash(false);

  camera_config_t config = {};
  config.ledc_channel = LEDC_CHANNEL_0;
  config.ledc_timer = LEDC_TIMER_0;
  config.pin_d0 = Y2_GPIO_NUM;
  config.pin_d1 = Y3_GPIO_NUM;
  config.pin_d2 = Y4_GPIO_NUM;
  config.pin_d3 = Y5_GPIO_NUM;
  config.pin_d4 = Y6_GPIO_NUM;
  config.pin_d5 = Y7_GPIO_NUM;
  config.pin_d6 = Y8_GPIO_NUM;
  config.pin_d7 = Y9_GPIO_NUM;
  config.pin_xclk = XCLK_GPIO_NUM;
  config.pin_pclk = PCLK_GPIO_NUM;
  config.pin_vsync = VSYNC_GPIO_NUM;
  config.pin_href = HREF_GPIO_NUM;
  config.pin_sccb_sda = SIOD_GPIO_NUM;
  config.pin_sccb_scl = SIOC_GPIO_NUM;
  config.pin_pwdn = PWDN_GPIO_NUM;
  config.pin_reset = RESET_GPIO_NUM;
  config.xclk_freq_hz = 20000000;
  config.pixel_format = PIXFORMAT_JPEG;

  // Buffers are sized at init, so start at the largest size we want to test.
  if (psramFound()) {
    config.frame_size = FRAMESIZE_UXGA;
    config.jpeg_quality = 10;
    config.fb_count = 2;
    config.fb_location = CAMERA_FB_IN_PSRAM;
    config.grab_mode = CAMERA_GRAB_LATEST;
  } else {
    config.frame_size = FRAMESIZE_SVGA;
    config.jpeg_quality = 12;
    config.fb_count = 1;
    config.fb_location = CAMERA_FB_IN_DRAM;
    config.grab_mode = CAMERA_GRAB_WHEN_EMPTY;
  }

  esp_err_t err = esp_camera_init(&config);
  if (err != ESP_OK) {
    Serial.printf("Camera init failed: 0x%x (%s)\n", err, esp_err_to_name(err));
    Serial.println("Check the ribbon cable, the camera pins and the 5V supply.");
    return false;
  }

  sensor_t *sensor = esp_camera_sensor_get();
  maxFrameSize = config.frame_size;
  camera_sensor_info_t *info = esp_camera_sensor_get_info(&sensor->id);
  if (info) {
    sensorName = info->name;
    if (info->max_size < maxFrameSize) maxFrameSize = info->max_size;
  } else {
    sensorName = "unknown";
  }

  sensor->set_framesize(sensor, FRAMESIZE_VGA);
  ready = true;
  return true;
}

bool camReady() { return ready; }
const char *camSensorName() { return sensorName; }
framesize_t camMaxFrameSize() { return maxFrameSize; }

// Plain digitalWrite on purpose: analogWrite could take over the LEDC channel
// that generates the camera clock.
void camSetFlash(bool on) {
  flashOn = on;
  digitalWrite(FLASH_LED_PIN, on ? HIGH : LOW);
}

bool camFlash() { return flashOn; }
