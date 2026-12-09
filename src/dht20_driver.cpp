#include "dht20_driver.h"

DHT20Driver::DHT20Driver(uint8_t address, TwoWire &wire)
    : _addr(address), _wire(wire) {}

bool DHT20Driver::begin() {
  // Datasheet requires >= 100ms after power-on before first I2C transaction
  vTaskDelay(pdMS_TO_TICKS(120));

  if (!isConnected()) {
    return false;
  }

  uint8_t status = readStatus();
  // Check calibration bits (bits 3 and 4 should be 1 -> status & 0x18 == 0x18)
  if ((status & 0x18) != 0x18) {
    resetRegister(0x1B);
    resetRegister(0x1C);
    resetRegister(0x1E);
    vTaskDelay(pdMS_TO_TICKS(10));
  }

  return true;
}

bool DHT20Driver::isConnected() {
  _wire.beginTransmission(_addr);
  return (_wire.endTransmission() == 0);
}

uint8_t DHT20Driver::readStatus() {
  _wire.beginTransmission(_addr);
  _wire.write(0x71);
  if (_wire.endTransmission() != 0) {
    return 0xFF;
  }
  if (_wire.requestFrom(_addr, static_cast<uint8_t>(1)) != 1) {
    return 0xFF;
  }
  return _wire.read();
}

void DHT20Driver::resetRegister(uint8_t reg) {
  uint8_t buf[3] = {0};
  _wire.beginTransmission(_addr);
  _wire.write(reg);
  _wire.write(0x00);
  _wire.write(0x00);
  _wire.endTransmission();

  vTaskDelay(pdMS_TO_TICKS(5));
  if (_wire.requestFrom(_addr, static_cast<uint8_t>(3)) == 3) {
    buf[0] = _wire.read();
    buf[1] = _wire.read();
    buf[2] = _wire.read();
  }

  vTaskDelay(pdMS_TO_TICKS(10));
  _wire.beginTransmission(_addr);
  _wire.write(static_cast<uint8_t>(0xB0 | reg));
  _wire.write(buf[1]);
  _wire.write(buf[2]);
  _wire.endTransmission();
}

uint8_t DHT20Driver::calcCrc8(const uint8_t *data, size_t len) {
  uint8_t crc = 0xFF;
  for (size_t i = 0; i < len; ++i) {
    crc ^= data[i];
    for (uint8_t bit = 0; bit < 8; ++bit) {
      if (crc & 0x80) {
        crc = static_cast<uint8_t>((crc << 1) ^ 0x31);
      } else {
        crc <<= 1;
      }
    }
  }
  return crc;
}

bool DHT20Driver::read(float &temperatureC, float &humidityPct) {
  // Trigger measurement: 0xAC 0x33 0x00
  _wire.beginTransmission(_addr);
  _wire.write(0xAC);
  _wire.write(0x33);
  _wire.write(0x00);
  if (_wire.endTransmission() != 0) {
    return false;
  }

  // Wait >= 80ms for conversion to complete
  vTaskDelay(pdMS_TO_TICKS(85));

  uint8_t raw[7] = {0};
  bool ready = false;

  for (int attempt = 0; attempt < 5; ++attempt) {
    if (_wire.requestFrom(_addr, static_cast<uint8_t>(7)) == 7) {
      for (int i = 0; i < 7; ++i) {
        raw[i] = _wire.read();
      }
      // Bit 7 == 0 means measurement finished
      if ((raw[0] & 0x80) == 0) {
        ready = true;
        break;
      }
    }
    vTaskDelay(pdMS_TO_TICKS(20));
  }

  if (!ready) {
    return false;
  }

  // Verify CRC-8 checksum
  if (calcCrc8(raw, 6) != raw[6]) {
    return false;
  }

  uint32_t rawHumidity = (static_cast<uint32_t>(raw[1]) << 12) |
                         (static_cast<uint32_t>(raw[2]) << 4) |
                         (static_cast<uint32_t>(raw[3]) >> 4);

  uint32_t rawTemp = (static_cast<uint32_t>(raw[3] & 0x0F) << 16) |
                     (static_cast<uint32_t>(raw[4]) << 8) |
                     static_cast<uint32_t>(raw[5]);

  humidityPct  = (static_cast<float>(rawHumidity) * 100.0f) / 1048576.0f;
  temperatureC = (static_cast<float>(rawTemp) * 200.0f) / 1048576.0f - 50.0f;

  // Clamp to valid sensor limits
  if (humidityPct < 0.0f) humidityPct = 0.0f;
  if (humidityPct > 100.0f) humidityPct = 100.0f;

  return true;
}
