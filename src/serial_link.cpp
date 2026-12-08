#include "serial_link.h"

#include <Arduino.h>

#include "cam.h"
#include "mlx90614.h"

static void sendFrame(char command, framesize_t size) {
  if (!camReady()) {
    Serial.printf("\n#ERR %c camera not ready\n", command);
    return;
  }

  CamLock lock;
  sensor_t *sensor = esp_camera_sensor_get();
  if (size > camMaxFrameSize()) size = camMaxFrameSize();
  if (sensor->status.framesize != size) {
    sensor->set_framesize(sensor, size);
    // Drop frames still in flight from the previous size.
    for (int i = 0; i < 4; i++) {
      camera_fb_t *old = esp_camera_fb_get();
      if (!old) break;
      esp_camera_fb_return(old);
    }
  }

  camera_fb_t *fb = esp_camera_fb_get();
  if (!fb) {
    Serial.printf("\n#ERR %c no frame\n", command);
    return;
  }

  // Lets the browser reject a frame if bytes were lost or a log got mixed in.
  uint32_t sum = 0;
  for (size_t i = 0; i < fb->len; i++) sum += fb->buf[i];

  Serial.printf("\n#JPG %c %u %lu\n", command, (unsigned)fb->len,
                (unsigned long)sum);
  Serial.write(fb->buf, fb->len);
  Serial.println();
  esp_camera_fb_return(fb);
}

static void sendTemperature() {
  TempReading t;
  if (mlxRead(t)) {
    Serial.printf("\n#TEMP %.2f %.2f\n", t.object, t.ambient);
  } else {
    Serial.print("\n#TEMP none\n");
  }
}

bool serialLinkCommand(int command) {
  switch (command) {
    case 'S': sendFrame('S', FRAMESIZE_QVGA); return true;
    case 'M': sendFrame('M', FRAMESIZE_VGA); return true;
    case 'L': sendFrame('L', FRAMESIZE_SVGA); return true;
    case 'X': sendFrame('X', camMaxFrameSize()); return true;
    case 'T': sendTemperature(); return true;
    default:  return false;
  }
}
