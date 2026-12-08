#pragma once

// MLX90614 contactless temperature sensor on its own I2C bus (Wire).
// The camera uses the other I2C port, so the two don't interfere.

struct TempReading {
  float ambient;  // temperature of the sensor itself, deg C
  float object;   // temperature of whatever it points at, deg C
};

void mlxBegin();
bool mlxDetected();               // something answers on the sensor's address
bool mlxRead(TempReading &out);   // false on bus, checksum or sensor error
