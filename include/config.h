#pragma once

#include <Arduino.h>

#if __has_include("secrets.h")
#include "secrets.h"
#else
#include "secrets.example.h"
#endif

// ============================================================================
// FIRMWARE METADATA (Bump FW_VERSION before exporting .bin for OTA demo T14)
// ============================================================================
#define FW_TITLE "SmartGarden_YoloUNO"
#define FW_VERSION "1.0.1"
#define DEVICE_ID "YoloUNO_S3_Node"
#define MDNS_HOSTNAME "yolo-uno-garden"

// Fallback SoftAP (allows offline phone demo of T07 if Wi-Fi router is
// unavailable)
#define AP_FALLBACK_SSID "YoloUNO_SmartGarden"
#define AP_FALLBACK_PASS "12345678"
#define WIFI_CONNECT_TIMEOUT_MS 12000

// ============================================================================
// CONNECTION MODE CONSTANTS
// ============================================================================
#define MODE_PC_GATEWAY 0
#define MODE_COREIOT_DIRECT 1

// MQTT Topics for PC Gateway mode (matches JSON Data Contract in Brief)
#define GW_TOPIC_TELEMETRY "smartgarden/" DEVICE_ID "/telemetry"
#define GW_TOPIC_CMD "smartgarden/" DEVICE_ID "/cmd"
#define GW_TOPIC_CMD_WILDCARD "smartgarden/" DEVICE_ID "/cmd/#"
// Optional Tasmota-compatible command topics so Huy's bridge works either way:
#define GW_TOPIC_TASMOTA_FAN "cmnd/" DEVICE_ID "/POWER1"
#define GW_TOPIC_TASMOTA_PUMP "cmnd/" DEVICE_ID "/POWER2"

// ============================================================================
// OHSTEM YOLO UNO (ESP32-S3) HARDWARE PINOUT
// ============================================================================
// Red Grove I2C Port (I2C1 - I2C4): DHT20 Temperature & Humidity Sensor
#define I2C_SDA_PIN 11
#define I2C_SCL_PIN 12
#define DHT20_I2C_ADDR 0x38

// Yellow Grove Analog Port (A0-A1): Soil Moisture Sensor (ADC1_CH0 - Wi-Fi
// safe!)
#define SOIL_MOISTURE_PIN 1

// White Grove Digital Port (D3-D4): 2-Channel USB Switch / Dual Relay
//   Channel 1 (D3 / GPIO 6) -> Mini Fan
//   Channel 2 (D4 / GPIO 7) -> Mini USB Water Pump
#define FAN_PIN 10
#define PUMP_PIN 7

// White Grove Digital Port (D5-D6): PIR Motion Sensor
//   D5 / GPIO 8 -> PIR Digital Output
#define PIR_PIN 8

// White Grove Digital Port (D7-D8): External 4-LED RGB NeoPixel Module
//   D7 / GPIO 10 -> 4 RGB LEDs Data Input
#define ENABLE_EXTERNAL_RGB 0
#define RGB_EXT_PIN 10
#define RGB_EXT_COUNT 4

// Yolo UNO Onboard Indicators
#define NEO_ONBOARD_PIN 45
#define NEO_ONBOARD_COUNT 1
#define LED_STATUS_PIN 48

// ============================================================================
// ACTUATOR POLARITY & SENSOR CALIBRATION
// ============================================================================
// Set to true if your relay triggers on LOW signal; OhStem USB 2-ch switch is
// active-HIGH (false)
#define FAN_ACTIVE_LOW false
#define PUMP_ACTIVE_LOW false

// Soil Moisture ADC Calibration (12-bit ADC: 0..4095)
// Check live "Raw ADC" on the Local Web UI (http://<ip>) to calibrate your
// exact sensor:
//   - Typical OhStem capacitive/resistive probe: higher ADC = drier, lower ADC
//   = wetter
//   - If your module reads 0 in air and ~3000 in water, set SOIL_INVERT_READING
//   to false
//     and swap SOIL_ADC_DRY / SOIL_ADC_WET.
#define SOIL_INVERT_READING false
#define SOIL_ADC_DRY 0
#define SOIL_ADC_WET 2300
#define SOIL_ADC_SAMPLES 8

// PIR Sensor Configuration
#define ENABLE_PIR_SENSOR 1
#define PIR_HOLD_TIME_MS 5000UL

// ============================================================================
// AUTOMATION & ALERT THRESHOLDS (Matches CoreIOT rulechain.json)
// ============================================================================
#define TEMP_ALERT_THRESHOLD 31.0f // > 31 C -> Fan ON / Overheat Alert
#define TEMP_HYSTERESIS 0.0f       // Local auto turns Fan OFF below 31 C
#define SOIL_DRY_THRESHOLD 30.0f   // < 30 % -> Pump ON / Dry Soil Alert
#define SOIL_HYSTERESIS 20.0f      // Auto turns Pump OFF once at >= 50 %

// Local auto-control failsafe default:
//   false = CoreIOT RuleChain (T12) / manual controls decide Fan & Pump
//   true  = Device also enforces thresholds locally (great for offline LAN
//   demo)
#define DEFAULT_LOCAL_AUTO_MODE false

// ============================================================================
// TIMING & FREERTOS CONFIGURATION
// ============================================================================
#define SENSOR_READ_INTERVAL_MS 2000UL
#define TELEMETRY_PUBLISH_MS 3000UL
#define MQTT_RECONNECT_INTERVAL_MS 5000UL
#define HTTP_SERVER_PORT 80
