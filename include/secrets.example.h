#pragma once

// ============================================================================
// SECRETS TEMPLATE (Safe to commit to GitHub)
// Copy this file to "include/secrets.h" and fill in your real credentials.
// "include/secrets.h" is listed in .gitignore so it will NOT be pushed.
// ============================================================================

// 1. Wi-Fi Credentials (2.4 GHz network only - ESP32-S3 does not support 5 GHz)
#define WIFI_SSID               "YOUR_WIFI_SSID"
#define WIFI_PASSWORD           "YOUR_WIFI_PASSWORD"

// 2. Connection Mode:
//    0 = MODE_PC_GATEWAY     (Send MQTT JSON to Huy's PC Gateway -> CoreIOT)
//    1 = MODE_COREIOT_DIRECT (Connect directly to CoreIOT for standalone testing & CoreIOT OTA)
#define DEFAULT_CONNECTION_MODE 0

// 3. PC Gateway MQTT Broker (used when CONNECTION_MODE == 0)
//    Enter the LAN IP address of Huy's PC running Mosquitto / Python Gateway
#define GATEWAY_MQTT_HOST       "192.168.1.100"
#define GATEWAY_MQTT_PORT       1883
#define GATEWAY_MQTT_USER       ""
#define GATEWAY_MQTT_PASS       ""

// 4. CoreIOT Direct Credentials (used when CONNECTION_MODE == 1)
//    Device Access Token from CoreIOT -> Devices -> Your Device -> Copy access token
#define COREIOT_HOST            "app.coreiot.io"
#define COREIOT_PORT            1883
#define COREIOT_HTTP_PORT       80
#define COREIOT_ACCESS_TOKEN    "YOUR_COREIOT_DEVICE_ACCESS_TOKEN"

// 5. OTA Password (used by ArduinoOTA & Local Web OTA)
#define OTA_PASSWORD            "smartgarden123"
