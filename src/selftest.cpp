#include "selftest.h"

#include <Arduino.h>
#include <esp_system.h>

#include "cam.h"
#include "config.h"
#include "mlx90614.h"

static int passed = 0;
static int total = 0;
static char summary[24] = "not run";

static void report(const char *name, bool ok, const char *detail) {
  total++;
  if (ok) passed++;
  Serial.printf("[%s] %-14s %s\n", ok ? "PASS" : "FAIL", name, detail);
}

static const char *resetReason() {
  switch (esp_reset_reason()) {
    case ESP_RST_POWERON:  return "power on";
    case ESP_RST_SW:       return "software";
    case ESP_RST_PANIC:    return "crash";
    case ESP_RST_BROWNOUT: return "BROWNOUT (weak power supply)";
    case ESP_RST_INT_WDT:
    case ESP_RST_TASK_WDT:
    case ESP_RST_WDT:      return "watchdog";
    default:               return "other";
  }
}

void printBoardInfo() {
  Serial.printf("Chip:       %s rev %d, %d MHz\n", ESP.getChipModel(),
                ESP.getChipRevision(), ESP.getCpuFreqMHz());
  Serial.printf("Flash:      %u KB\n", ESP.getFlashChipSize() / 1024);
  Serial.printf("PSRAM:      %u KB (%u KB free)\n", ESP.getPsramSize() / 1024,
                ESP.getFreePsram() / 1024);
  Serial.printf("Free heap:  %u KB\n", ESP.getFreeHeap() / 1024);
  Serial.printf("Last reset: %s\n", resetReason());
  Serial.printf("Sensor:     %s\n", camSensorName());
}

static void testPsram() {
  const size_t bytes = 1024 * 1024;
  const size_t words = bytes / sizeof(uint32_t);
  uint32_t *buf = psramFound() ? (uint32_t *)ps_malloc(bytes) : nullptr;
  if (!buf) {
    report("PSRAM", false, "not found or cannot allocate 1 MB");
    return;
  }

  for (size_t i = 0; i < words; i++) buf[i] = i ^ 0xA5A5A5A5;
  size_t errors = 0;
  for (size_t i = 0; i < words; i++) {
    if (buf[i] != (i ^ 0xA5A5A5A5)) errors++;
  }
  free(buf);

  char detail[48];
  snprintf(detail, sizeof(detail), "1 MB write/read, %u errors", (unsigned)errors);
  report("PSRAM", errors == 0, detail);
}

// Reads the size from the JPEG header, so we check what the sensor really sent.
static bool jpegSize(const uint8_t *d, size_t len, uint16_t &w, uint16_t &h) {
  if (len < 4 || d[0] != 0xFF || d[1] != 0xD8) return false;
  size_t i = 2;
  while (i + 9 < len) {
    if (d[i] != 0xFF) return false;
    uint8_t marker = d[i + 1];
    if (marker == 0xFF) {
      i++;
      continue;
    }
    if (marker >= 0xC0 && marker <= 0xC2) {
      h = (d[i + 5] << 8) | d[i + 6];
      w = (d[i + 7] << 8) | d[i + 8];
      return true;
    }
    i += 2 + ((d[i + 2] << 8) | d[i + 3]);
  }
  return false;
}

static bool jpegHasEnd(const uint8_t *d, size_t len) {
  for (size_t i = len; i >= 2 && len - i < 64; i--) {
    if (d[i - 2] == 0xFF && d[i - 1] == 0xD9) return true;
  }
  return false;
}

static void testResolution(framesize_t size, const char *name) {
  sensor_t *sensor = esp_camera_sensor_get();
  char detail[96];

  if (sensor->set_framesize(sensor, size) != 0) {
    report(name, false, "sensor rejected frame size");
    return;
  }

  // Drop frames still in flight from the previous setting.
  for (int i = 0; i < 4; i++) {
    camera_fb_t *fb = esp_camera_fb_get();
    if (!fb) {
      report(name, false, "no frame (capture timeout)");
      return;
    }
    esp_camera_fb_return(fb);
  }

  const uint16_t wantW = resolution[size].width;
  const uint16_t wantH = resolution[size].height;
  uint16_t gotW = 0, gotH = 0;
  size_t totalBytes = 0;
  int good = 0;

  uint32_t start = millis();
  for (int i = 0; i < TEST_FRAMES; i++) {
    camera_fb_t *fb = esp_camera_fb_get();
    if (!fb) break;
    if (jpegSize(fb->buf, fb->len, gotW, gotH) && gotW == wantW &&
        gotH == wantH && jpegHasEnd(fb->buf, fb->len)) {
      good++;
      totalBytes += fb->len;
    }
    esp_camera_fb_return(fb);
  }
  uint32_t elapsed = millis() - start;

  bool ok = good == TEST_FRAMES;
  if (ok) {
    snprintf(detail, sizeof(detail), "%4ux%-4u  %5.1f fps  %4u KB avg", wantW,
             wantH, TEST_FRAMES * 1000.0f / elapsed,
             (unsigned)(totalBytes / good / 1024));
  } else {
    snprintf(detail, sizeof(detail), "%d/%d good frames, last header %ux%u",
             good, TEST_FRAMES, gotW, gotH);
  }
  report(name, ok, detail);
}

// Optional hardware: skipped, not failed, when nothing is connected.
static void testTemperature() {
  if (!mlxDetected()) {
    Serial.printf("[SKIP] %-14s not detected (SDA=GPIO%d, SCL=GPIO%d)\n",
                  "MLX90614", MLX_SDA_PIN, MLX_SCL_PIN);
    return;
  }

  const int reads = 10;
  TempReading t = {};
  int good = 0;
  for (int i = 0; i < reads; i++) {
    if (mlxRead(t)) good++;
    delay(20);
  }

  char detail[64];
  if (good == reads) {
    snprintf(detail, sizeof(detail), "object %.2f C, ambient %.2f C", t.object,
             t.ambient);
  } else {
    snprintf(detail, sizeof(detail), "%d/%d good reads", good, reads);
  }
  report("MLX90614", good == reads, detail);
}

void runSelfTest() {
  static const struct {
    framesize_t size;
    const char *name;
  } sizes[] = {
      {FRAMESIZE_QQVGA, "QQVGA"}, {FRAMESIZE_QVGA, "QVGA"},
      {FRAMESIZE_CIF, "CIF"},     {FRAMESIZE_VGA, "VGA"},
      {FRAMESIZE_SVGA, "SVGA"},   {FRAMESIZE_XGA, "XGA"},
      {FRAMESIZE_HD, "HD"},       {FRAMESIZE_SXGA, "SXGA"},
      {FRAMESIZE_UXGA, "UXGA"},
  };

  passed = total = 0;
  Serial.println("\n=== Self-test ===");
  testPsram();
  testTemperature();

  report("Camera init", camReady(), camReady() ? camSensorName() : "see error above");
  if (camReady()) {
    CamLock lock;
    sensor_t *sensor = esp_camera_sensor_get();
    framesize_t previous = sensor->status.framesize;

    for (const auto &s : sizes) {
      if (s.size <= camMaxFrameSize()) testResolution(s.size, s.name);
    }

    sensor->set_framesize(sensor, previous);
  }

  snprintf(summary, sizeof(summary), "%d/%d passed", passed, total);
  Serial.printf("=== %s ===\n\n", summary);
}

const char *selfTestSummary() { return summary; }
