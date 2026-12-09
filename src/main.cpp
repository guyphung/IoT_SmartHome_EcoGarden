#include <Arduino.h>

#include "app_state.h"
#include "config.h"
#include "hardware_control.h"
#include "mqtt_manager.h"
#include "web_server.h"

// Global thread-safe system state
SystemState g_state;
SemaphoreHandle_t g_stateMutex = nullptr;

// Task 1: Sensor acquisition (DHT20 I2C, Soil Moisture ADC, PIR) & optional local failsafe
static void taskSensors(void *pvParameters) {
  (void)pvParameters;
  for (;;) {
    SystemState st = stateSnapshot();
    if (!st.otaInProgress) {
      hardwareReadSensors();
    }
    vTaskDelay(pdMS_TO_TICKS(SENSOR_READ_INTERVAL_MS));
  }
}

// Task 2: Wi-Fi, MQTT (PC Gateway / CoreIOT Direct), RPC commands & CoreIOT OTA
static void taskNetwork(void *pvParameters) {
  (void)pvParameters;
  networkInit();
  for (;;) {
    SystemState st = stateSnapshot();
    if (!st.otaInProgress) {
      networkLoop();
    }
    vTaskDelay(pdMS_TO_TICKS(50));
  }
}

// Task 3: Self-implemented Local Web Server (T07) + Web OTA & ArduinoOTA (T14)
static void taskWebAndOta(void *pvParameters) {
  (void)pvParameters;
  webServerInit();
  bool otaStarted = false;
  for (;;) {
    webServerLoop();
    SystemState st = stateSnapshot();
    if (st.wifiConnected) {
      if (!otaStarted) {
        arduinoOtaInit();
        otaStarted = true;
      }
      arduinoOtaLoop();
    }
    vTaskDelay(pdMS_TO_TICKS(10));
  }
}

// Task 4: Status indicators (4-LED RGB NeoPixel + Onboard NeoPixel + Onboard LED)
static void taskIndicators(void *pvParameters) {
  (void)pvParameters;
  uint32_t tick = 0;
  for (;;) {
    hardwareUpdateIndicators(tick++);
    vTaskDelay(pdMS_TO_TICKS(250));
  }
}

void setup() {
  Serial.begin(115200);
  delay(800);

  Serial.println();
  Serial.println("============================================================");
  Serial.printf("  %s v%s (%s)\n", FW_TITLE, FW_VERSION, DEVICE_ID);
  Serial.println("  Board: OhStem Yolo UNO (ESP32-S3) | Group: Hy - Huy - Hung");
  Serial.println("============================================================");

  g_stateMutex = xSemaphoreCreateMutex();
  hardwareInit();

  // Pin network stack to Core 0 and hardware/UI tasks to Core 1
  xTaskCreatePinnedToCore(taskSensors,    "Sensors",    4096, nullptr, 2, nullptr, 1);
  xTaskCreatePinnedToCore(taskNetwork,    "Network",    8192, nullptr, 2, nullptr, 0);
  xTaskCreatePinnedToCore(taskWebAndOta,  "WebAndOTA",  6144, nullptr, 1, nullptr, 1);
  xTaskCreatePinnedToCore(taskIndicators, "Indicators", 2048, nullptr, 1, nullptr, 1);
}

void loop() {
  // Handled entirely by FreeRTOS tasks
  vTaskDelay(pdMS_TO_TICKS(1000));
}
