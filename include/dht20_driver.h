#pragma once

#include <Arduino.h>
#include <Wire.h>

class DHT20Driver {
public:
  explicit DHT20Driver(uint8_t address = 0x38, TwoWire &wire = Wire);

  bool begin();
  bool isConnected();
  bool read(float &temperatureC, float &humidityPct);

private:
  uint8_t _addr;
  TwoWire &_wire;

  uint8_t readStatus();
  void resetRegister(uint8_t reg);
  static uint8_t calcCrc8(const uint8_t *data, size_t len);
};
