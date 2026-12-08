#include "mlx90614.h"

#include <Arduino.h>
#include <Wire.h>

#include "config.h"

static const uint8_t ADDRESS = 0x5A;
static const uint8_t REG_AMBIENT = 0x06;
static const uint8_t REG_OBJECT = 0x07;

// Read from both the serial loop and the web server task.
static SemaphoreHandle_t mutex = nullptr;

// SMBus packet error check: CRC-8, polynomial x^8 + x^2 + x + 1.
static uint8_t crc8(const uint8_t *data, size_t len) {
  uint8_t crc = 0;
  while (len--) {
    crc ^= *data++;
    for (int bit = 0; bit < 8; bit++) {
      crc = (crc & 0x80) ? (crc << 1) ^ 0x07 : crc << 1;
    }
  }
  return crc;
}

static bool probe() {
  Wire.beginTransmission(ADDRESS);
  return Wire.endTransmission() == 0;
}

static bool readTemperature(uint8_t reg, float &celsius) {
  Wire.beginTransmission(ADDRESS);
  Wire.write(reg);
  if (Wire.endTransmission(false) != 0) return false;  // repeated start
  if (Wire.requestFrom(ADDRESS, (uint8_t)3) != 3) return false;

  uint8_t lsb = Wire.read();
  uint8_t msb = Wire.read();
  uint8_t pec = Wire.read();

  const uint8_t frame[] = {ADDRESS << 1, reg, (ADDRESS << 1) | 1, lsb, msb};
  if (crc8(frame, sizeof(frame)) != pec) return false;

  uint16_t raw = (msb << 8) | lsb;
  if (raw & 0x8000) return false;  // sensor's own error flag

  celsius = raw * 0.02f - 273.15f;
  return true;
}

void mlxBegin() {
  mutex = xSemaphoreCreateMutex();
  Wire.begin(MLX_SDA_PIN, MLX_SCL_PIN, 100000);  // SMBus maximum is 100 kHz
}

bool mlxDetected() {
  xSemaphoreTake(mutex, portMAX_DELAY);
  bool found = probe();
  xSemaphoreGive(mutex);
  return found;
}

bool mlxRead(TempReading &out) {
  xSemaphoreTake(mutex, portMAX_DELAY);
  // Probe first: it fails quietly, while a failed read logs errors.
  bool ok = probe() && readTemperature(REG_AMBIENT, out.ambient) &&
            readTemperature(REG_OBJECT, out.object);
  xSemaphoreGive(mutex);
  return ok;
}
