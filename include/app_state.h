#pragma once

#include <Arduino.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

enum class RgbMode : uint8_t {
  AUTO_STATUS = 0,
  OFF         = 1,
  GREEN       = 2,
  BLUE        = 3,
  WARM_WHITE  = 4,
  ALERT_BLINK = 5
};

struct SystemState {
  // Sensor readings
  float temperature     = 0.0f;
  float humidity        = 0.0f;
  bool  dht20Ok         = false;

  float soilMoisture    = 0.0f;
  int   soilRawAdc      = 0;

  bool  pirMotion       = false;
  uint32_t lastPirMs    = 0;

  // Actuator states
  bool  fanOn           = false;
  bool  pumpOn          = false;
  bool  localAutoMode   = false;
  RgbMode rgbMode       = RgbMode::AUTO_STATUS;

  // Alert flags
  bool  overheatAlert   = false;
  bool  drySoilAlert    = false;

  // Network & Connectivity status
  uint8_t connectionMode = 0; // MODE_PC_GATEWAY or MODE_COREIOT_DIRECT
  bool  wifiConnected    = false;
  bool  apModeActive     = false;
  bool  mqttConnected    = false;
  int   wifiRssi         = 0;
  char  ipAddress[20]    = "0.0.0.0";
  char  mqttStatus[48]   = "Disconnected";

  // OTA status
  bool  otaInProgress    = false;
  int   otaProgress      = 0;
  char  otaMessage[64]   = "Idle";

  // Flag to request immediate MQTT telemetry push when actuator changes
  bool  telemetryDirty   = false;
};

// Global state & mutex (defined in main.cpp)
extern SystemState g_state;
extern SemaphoreHandle_t g_stateMutex;

inline bool stateLock(TickType_t timeoutTicks = pdMS_TO_TICKS(100)) {
  return g_stateMutex != nullptr && xSemaphoreTake(g_stateMutex, timeoutTicks) == pdTRUE;
}

inline void stateUnlock() {
  if (g_stateMutex != nullptr) {
    xSemaphoreGive(g_stateMutex);
  }
}

inline SystemState stateSnapshot() {
  SystemState copy;
  if (stateLock()) {
    copy = g_state;
    stateUnlock();
  }
  return copy;
}
