#include "mqtt_manager.h"

#include <ArduinoJson.h>
#include <ESPmDNS.h>
#include <HTTPClient.h>
#include <Preferences.h>
#include <PubSubClient.h>
#include <Update.h>
#include <WiFi.h>

#include "app_state.h"
#include "config.h"
#include "hardware_control.h"

static WiFiClient s_wifiClient;
static PubSubClient s_mqtt(s_wifiClient);
static Preferences s_prefs;

static uint8_t  s_connMode            = DEFAULT_CONNECTION_MODE;
static bool     s_modeSwitchRequested = false;
static bool     s_mdnsStarted         = false;
static uint32_t s_lastMqttAttemptMs   = 0;
static uint32_t s_lastPublishMs       = 0;
static uint32_t s_lastWifiCheckMs     = 0;

// Pending CoreIOT OTA state (triggered from MQTT callback, executed in networkLoop)
struct CoreIotOtaTarget {
  bool   pending = false;
  String title;
  String version;
  String url;
  size_t size = 0;
};
static CoreIotOtaTarget s_otaTarget;

static bool parseBoolValue(JsonVariantConst val, bool currentVal) {
  if (val.is<bool>()) {
    return val.as<bool>();
  }
  if (val.is<int>()) {
    return val.as<int>() != 0;
  }
  if (val.is<const char *>()) {
    const char *s = val.as<const char *>();
    if (strcasecmp(s, "ON") == 0 || strcasecmp(s, "TRUE") == 0 || strcmp(s, "1") == 0) {
      return true;
    }
    if (strcasecmp(s, "OFF") == 0 || strcasecmp(s, "FALSE") == 0 || strcmp(s, "0") == 0) {
      return false;
    }
    if (strcasecmp(s, "TOGGLE") == 0) {
      return !currentVal;
    }
  }
  return currentVal;
}

static bool parsePlainCommand(const char *payload, bool currentVal) {
  if (strcasecmp(payload, "ON") == 0 || strcasecmp(payload, "TRUE") == 0 || strcmp(payload, "1") == 0) {
    return true;
  }
  if (strcasecmp(payload, "OFF") == 0 || strcasecmp(payload, "FALSE") == 0 || strcmp(payload, "0") == 0) {
    return false;
  }
  if (strcasecmp(payload, "TOGGLE") == 0) {
    return !currentVal;
  }
  return currentVal;
}

static String urlEncode(const String &src) {
  String out;
  const char *hex = "0123456789ABCDEF";
  for (size_t i = 0; i < src.length(); ++i) {
    char c = src[i];
    if (isalnum(static_cast<unsigned char>(c)) || c == '-' || c == '_' || c == '.' || c == '~') {
      out += c;
    } else {
      out += '%';
      out += hex[(c >> 4) & 0x0F];
      out += hex[c & 0x0F];
    }
  }
  return out;
}

static void publishCoreIotFwState(const char *fwState, const char *fwError = nullptr) {
  if (!s_mqtt.connected() || s_connMode != MODE_COREIOT_DIRECT) {
    return;
  }
  JsonDocument doc;
  doc["current_fw_title"]   = FW_TITLE;
  doc["current_fw_version"] = FW_VERSION;
  doc["fw_state"]           = fwState;
  if (fwError && strlen(fwError) > 0) {
    doc["fw_error"] = fwError;
  }
  String payload;
  serializeJson(doc, payload);
  s_mqtt.publish("v1/devices/me/telemetry", payload.c_str());
  s_mqtt.loop();
}

static void checkCoreIotOtaAttributes(JsonVariantConst obj) {
  if (!obj.is<JsonObjectConst>()) return;

  // Handle both direct attribute push and response {"shared":{...}}
  JsonObjectConst shared = obj["shared"].is<JsonObjectConst>()
                               ? obj["shared"].as<JsonObjectConst>()
                               : obj.as<JsonObjectConst>();

  const char *fwTitle   = shared["fw_title"]   | "";
  const char *fwVersion = shared["fw_version"] | "";
  const char *fwUrl     = shared["fw_url"]     | "";
  size_t fwSize         = shared["fw_size"]    | 0U;

  if (strlen(fwTitle) == 0 || strlen(fwVersion) == 0) {
    return;
  }

  if (strcmp(fwTitle, FW_TITLE) == 0 && strcmp(fwVersion, FW_VERSION) == 0) {
    Serial.printf("[CoreIOT OTA] Firmware is up to date (%s v%s)\n", FW_TITLE, FW_VERSION);
    return;
  }

  Serial.printf("[CoreIOT OTA] New firmware assigned: %s v%s (size=%u)\n",
                fwTitle, fwVersion, static_cast<unsigned>(fwSize));

  s_otaTarget.title   = fwTitle;
  s_otaTarget.version = fwVersion;
  s_otaTarget.url     = fwUrl;
  s_otaTarget.size    = fwSize;
  s_otaTarget.pending = true;
}

static void performCoreIotOta() {
  s_otaTarget.pending = false;

  if (stateLock()) {
    g_state.otaInProgress = true;
    g_state.otaProgress   = 0;
    snprintf(g_state.otaMessage, sizeof(g_state.otaMessage), "CoreIOT OTA");
    stateUnlock();
  }

  publishCoreIotFwState("DOWNLOADING");

  String downloadUrl = s_otaTarget.url;
  if (downloadUrl.length() == 0) {
    downloadUrl = String("http://") + COREIOT_HOST + ":" + String(COREIOT_HTTP_PORT) +
                  "/api/v1/" + COREIOT_ACCESS_TOKEN +
                  "/firmware?title=" + urlEncode(s_otaTarget.title) +
                  "&version=" + urlEncode(s_otaTarget.version);
  }

  Serial.printf("[CoreIOT OTA] Downloading from: %s\n", downloadUrl.c_str());

  HTTPClient http;
  http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
  http.setTimeout(15000);

  if (!http.begin(downloadUrl)) {
    Serial.println("[CoreIOT OTA] HTTP begin failed");
    publishCoreIotFwState("FAILED", "HTTP begin failed");
    if (stateLock()) { g_state.otaInProgress = false; stateUnlock(); }
    return;
  }

  int httpCode = http.GET();
  if (httpCode != HTTP_CODE_OK) {
    Serial.printf("[CoreIOT OTA] HTTP GET failed, code=%d\n", httpCode);
    char errBuf[32];
    snprintf(errBuf, sizeof(errBuf), "HTTP %d", httpCode);
    publishCoreIotFwState("FAILED", errBuf);
    http.end();
    if (stateLock()) { g_state.otaInProgress = false; stateUnlock(); }
    return;
  }

  int contentLength = http.getSize();
  if (contentLength <= 0 && s_otaTarget.size > 0) {
    contentLength = static_cast<int>(s_otaTarget.size);
  }

  if (!Update.begin(contentLength > 0 ? static_cast<size_t>(contentLength) : UPDATE_SIZE_UNKNOWN)) {
    Serial.println("[CoreIOT OTA] Not enough flash space for Update.begin");
    publishCoreIotFwState("FAILED", "Update.begin failed");
    http.end();
    if (stateLock()) { g_state.otaInProgress = false; stateUnlock(); }
    return;
  }

  WiFiClient *stream = http.getStreamPtr();
  size_t written = Update.writeStream(*stream);
  http.end();

  if (written == 0 || (contentLength > 0 && static_cast<int>(written) != contentLength)) {
    Serial.printf("[CoreIOT OTA] Incomplete write: %u / %d\n",
                  static_cast<unsigned>(written), contentLength);
    Update.abort();
    publishCoreIotFwState("FAILED", "Incomplete download");
    if (stateLock()) { g_state.otaInProgress = false; stateUnlock(); }
    return;
  }

  publishCoreIotFwState("DOWNLOADED");

  if (!Update.end(true)) {
    Serial.printf("[CoreIOT OTA] Update.end error: %s\n", Update.errorString());
    publishCoreIotFwState("FAILED", Update.errorString());
    if (stateLock()) { g_state.otaInProgress = false; stateUnlock(); }
    return;
  }

  publishCoreIotFwState("VERIFIED");
  vTaskDelay(pdMS_TO_TICKS(300));
  publishCoreIotFwState("UPDATING");
  vTaskDelay(pdMS_TO_TICKS(500));

  Serial.println("[CoreIOT OTA] Firmware flashed successfully! Rebooting...");
  ESP.restart();
}

static void handleRpcObject(JsonDocument &doc, const char *responseTopic) {
  SystemState st = stateSnapshot();
  bool handled = false;
  JsonDocument resp;

  if (doc["method"].is<const char *>()) {
    const char *method = doc["method"].as<const char *>();
    JsonVariantConst params = doc["params"];

    if (strcmp(method, "setFan") == 0) {
      bool target = parseBoolValue(params, st.fanOn);
      hardwareSetFan(target);
      resp["fan_status"] = target ? "ON" : "OFF";
      handled = true;
    } else if (strcmp(method, "setPump") == 0) {
      bool target = parseBoolValue(params, st.pumpOn);
      hardwareSetPump(target);
      resp["pump_status"] = target ? "ON" : "OFF";
      handled = true;
    } else if (strcmp(method, "getFan") == 0) {
      resp["fan_status"] = st.fanOn ? "ON" : "OFF";
      handled = true;
    } else if (strcmp(method, "getPump") == 0) {
      resp["pump_status"] = st.pumpOn ? "ON" : "OFF";
      handled = true;
    } else if (strcmp(method, "setLocalAuto") == 0) {
      bool target = parseBoolValue(params, st.localAutoMode);
      hardwareSetLocalAuto(target);
      resp["local_auto"] = target;
      handled = true;
    } else if (strcmp(method, "setRgbMode") == 0 && params.is<const char *>()) {
      RgbMode m = rgbModeFromString(params.as<const char *>());
      hardwareSetRgbMode(m);
      resp["rgb_mode"] = rgbModeToString(m);
      handled = true;
    }
  } else {
    // Also support direct JSON payloads from Huy's Python PC Gateway:
    // e.g. {"fan": true, "pump": false} or {"fan_status": "ON", "pump_status": "OFF"}
    if (!doc["fan"].isNull()) {
      hardwareSetFan(parseBoolValue(doc["fan"], st.fanOn));
      handled = true;
    }
    if (!doc["fan_status"].isNull()) {
      hardwareSetFan(parseBoolValue(doc["fan_status"], st.fanOn));
      handled = true;
    }
    if (!doc["pump"].isNull()) {
      hardwareSetPump(parseBoolValue(doc["pump"], st.pumpOn));
      handled = true;
    }
    if (!doc["pump_status"].isNull()) {
      hardwareSetPump(parseBoolValue(doc["pump_status"], st.pumpOn));
      handled = true;
    }
    if (!doc["local_auto"].isNull()) {
      hardwareSetLocalAuto(parseBoolValue(doc["local_auto"], st.localAutoMode));
      handled = true;
    }
    if (doc["rgb_mode"].is<const char *>()) {
      hardwareSetRgbMode(rgbModeFromString(doc["rgb_mode"].as<const char *>()));
      handled = true;
    }
  }

  if (handled && responseTopic != nullptr && strlen(responseTopic) > 0 && s_mqtt.connected()) {
    String respStr;
    serializeJson(resp, respStr);
    s_mqtt.publish(responseTopic, respStr.c_str());
  }
}

static void onMqttMessage(char *topic, uint8_t *payload, unsigned int length) {
  char msg[768];
  size_t copyLen = (length < sizeof(msg) - 1) ? length : (sizeof(msg) - 1);
  memcpy(msg, payload, copyLen);
  msg[copyLen] = '\0';

  Serial.printf("[MQTT] RX [%s]: %s\n", topic, msg);

  // 1. CoreIOT RPC Request: v1/devices/me/rpc/request/<requestId>
  if (strncmp(topic, "v1/devices/me/rpc/request/", 26) == 0) {
    const char *reqId = topic + 26;
    char respTopic[64];
    snprintf(respTopic, sizeof(respTopic), "v1/devices/me/rpc/response/%s", reqId);

    JsonDocument doc;
    if (deserializeJson(doc, msg) == DeserializationError::Ok) {
      handleRpcObject(doc, respTopic);
    }
    return;
  }

  // 2. CoreIOT Shared Attributes / OTA metadata
  if (strcmp(topic, "v1/devices/me/attributes") == 0 ||
      strncmp(topic, "v1/devices/me/attributes/response/", 34) == 0) {
    JsonDocument doc;
    if (deserializeJson(doc, msg) == DeserializationError::Ok) {
      checkCoreIotOtaAttributes(doc.as<JsonVariantConst>());
    }
    return;
  }

  // 3. Tasmota-compatible & subtopic commands for PC Gateway compatibility
  SystemState st = stateSnapshot();
  if (strcmp(topic, GW_TOPIC_TASMOTA_FAN) == 0 || strcmp(topic, GW_TOPIC_CMD "/fan") == 0) {
    hardwareSetFan(parsePlainCommand(msg, st.fanOn));
    return;
  }
  if (strcmp(topic, GW_TOPIC_TASMOTA_PUMP) == 0 || strcmp(topic, GW_TOPIC_CMD "/pump") == 0) {
    hardwareSetPump(parsePlainCommand(msg, st.pumpOn));
    return;
  }

  // 4. Standard JSON command topic from PC Gateway
  JsonDocument doc;
  if (deserializeJson(doc, msg) == DeserializationError::Ok) {
    handleRpcObject(doc, nullptr);
  }
}

static void startFallbackAp() {
  WiFi.mode(WIFI_AP_STA);
  WiFi.softAP(AP_FALLBACK_SSID, AP_FALLBACK_PASS);
  IPAddress apIp = WiFi.softAPIP();

  if (stateLock()) {
    g_state.apModeActive  = true;
    g_state.wifiConnected = false;
    snprintf(g_state.ipAddress, sizeof(g_state.ipAddress), "%s", apIp.toString().c_str());
    snprintf(g_state.mqttStatus, sizeof(g_state.mqttStatus), "Offline AP Mode");
    stateUnlock();
  }
  Serial.printf("[WiFi] Fallback SoftAP started -> SSID: %s | Pass: %s | Open http://%s\n",
                AP_FALLBACK_SSID, AP_FALLBACK_PASS, apIp.toString().c_str());
}

static void onWifiConnected() {
  IPAddress ip = WiFi.localIP();
  if (stateLock()) {
    g_state.wifiConnected = true;
    g_state.apModeActive  = false;
    g_state.wifiRssi      = WiFi.RSSI();
    snprintf(g_state.ipAddress, sizeof(g_state.ipAddress), "%s", ip.toString().c_str());
    stateUnlock();
  }

  Serial.printf("[WiFi] Connected! IP: http://%s (RSSI: %d dBm)\n",
                ip.toString().c_str(), WiFi.RSSI());

  if (!s_mdnsStarted) {
    if (MDNS.begin(MDNS_HOSTNAME)) {
      MDNS.addService("http", "tcp", HTTP_SERVER_PORT);
      s_mdnsStarted = true;
      Serial.printf("[mDNS] Local URL: http://%s.local\n", MDNS_HOSTNAME);
    }
  }
}

static bool connectMqtt() {
  s_mqtt.setBufferSize(1024);
  s_mqtt.setKeepAlive(30);
  s_mqtt.setCallback(onMqttMessage);

  String clientId = String(DEVICE_ID) + "_" + String(static_cast<uint32_t>(ESP.getEfuseMac()), HEX);
  bool connected = false;

  if (s_connMode == MODE_COREIOT_DIRECT) {
    s_mqtt.setServer(COREIOT_HOST, COREIOT_PORT);
    Serial.printf("[MQTT] Connecting directly to CoreIOT (%s:%d)...\n", COREIOT_HOST, COREIOT_PORT);
    connected = s_mqtt.connect(clientId.c_str(), COREIOT_ACCESS_TOKEN, nullptr);
  } else {
    s_mqtt.setServer(GATEWAY_MQTT_HOST, GATEWAY_MQTT_PORT);
    Serial.printf("[MQTT] Connecting to PC Gateway (%s:%d)...\n", GATEWAY_MQTT_HOST, GATEWAY_MQTT_PORT);
    if (strlen(GATEWAY_MQTT_USER) > 0) {
      connected = s_mqtt.connect(clientId.c_str(), GATEWAY_MQTT_USER, GATEWAY_MQTT_PASS);
    } else {
      connected = s_mqtt.connect(clientId.c_str());
    }
  }

  if (connected) {
    if (s_connMode == MODE_COREIOT_DIRECT) {
      s_mqtt.subscribe("v1/devices/me/rpc/request/+");
      s_mqtt.subscribe("v1/devices/me/attributes");
      s_mqtt.subscribe("v1/devices/me/attributes/response/+");

      // Report current firmware version & ask CoreIOT for any pending OTA package
      publishCoreIotFwState("UPDATED");
      s_mqtt.publish("v1/devices/me/attributes/request/1",
                     "{\"sharedKeys\":\"fw_title,fw_version,fw_size,fw_checksum,fw_checksum_algorithm,fw_url\"}");
    } else {
      s_mqtt.subscribe(GW_TOPIC_CMD);
      s_mqtt.subscribe(GW_TOPIC_CMD_WILDCARD);
      s_mqtt.subscribe(GW_TOPIC_TASMOTA_FAN);
      s_mqtt.subscribe(GW_TOPIC_TASMOTA_PUMP);
    }

    if (stateLock()) {
      g_state.mqttConnected = true;
      snprintf(g_state.mqttStatus, sizeof(g_state.mqttStatus), "%s",
               (s_connMode == MODE_COREIOT_DIRECT) ? "CoreIOT OK" : "Gateway OK");
      g_state.telemetryDirty = true;
      stateUnlock();
    }
    Serial.println("[MQTT] Connected & subscribed!");
  } else {
    int rc = s_mqtt.state();
    if (stateLock()) {
      g_state.mqttConnected = false;
      snprintf(g_state.mqttStatus, sizeof(g_state.mqttStatus), "Err rc=%d", rc);
      stateUnlock();
    }
    Serial.printf("[MQTT] Connect failed (rc=%d), retrying in %lus\n",
                  rc, MQTT_RECONNECT_INTERVAL_MS / 1000UL);
  }

  return connected;
}

bool mqttPublishTelemetryNow() {
  if (!s_mqtt.connected()) {
    return false;
  }

  SystemState st = stateSnapshot();
  JsonDocument doc;

  // Exact JSON Data Contract agreed in BRIEF_IOT_ASSIGNMENTS.pdf & CoreIOT Dashboard/RuleChain
  doc["device_id"]     = DEVICE_ID;
  doc["temperature"]   = st.temperature;
  doc["humidity"]      = st.humidity;
  doc["soil_moisture"] = st.soilMoisture;
  doc["pir_motion"]    = st.pirMotion;
  doc["fan_status"]    = st.fanOn ? "ON" : "OFF";
  doc["pump_status"]   = st.pumpOn ? "ON" : "OFF";

  String payload;
  serializeJson(doc, payload);

  const char *topic = (s_connMode == MODE_COREIOT_DIRECT)
                          ? "v1/devices/me/telemetry"
                          : GW_TOPIC_TELEMETRY;

  bool ok = s_mqtt.publish(topic, payload.c_str());
  if (ok) {
    Serial.printf("[MQTT] TX [%s]: %s\n", topic, payload.c_str());
    if (stateLock()) {
      g_state.telemetryDirty = false;
      stateUnlock();
    }
  }
  return ok;
}

void mqttSetConnectionMode(uint8_t mode) {
  if (mode != MODE_PC_GATEWAY && mode != MODE_COREIOT_DIRECT) return;

  s_connMode = mode;
  s_prefs.begin("smartgarden", false);
  s_prefs.putUChar("conn_mode", mode);
  s_prefs.end();

  if (stateLock()) {
    g_state.connectionMode = mode;
    snprintf(g_state.mqttStatus, sizeof(g_state.mqttStatus), "Switching...");
    stateUnlock();
  }
  s_modeSwitchRequested = true;
  Serial.printf("[MQTT] Connection mode switched to: %s\n",
                (mode == MODE_COREIOT_DIRECT) ? "COREIOT_DIRECT" : "PC_GATEWAY");
}

uint8_t mqttGetConnectionMode() {
  return s_connMode;
}

void networkInit() {
  s_prefs.begin("smartgarden", true);
  s_connMode = s_prefs.getUChar("conn_mode", DEFAULT_CONNECTION_MODE);
  s_prefs.end();
  if (s_connMode != MODE_PC_GATEWAY && s_connMode != MODE_COREIOT_DIRECT) {
    s_connMode = DEFAULT_CONNECTION_MODE;
  }

  if (stateLock()) {
    g_state.connectionMode = s_connMode;
    stateUnlock();
  }

  WiFi.mode(WIFI_STA);
  WiFi.setHostname(MDNS_HOSTNAME);
  WiFi.setAutoReconnect(true);

  if (strcmp(WIFI_SSID, "YOUR_WIFI_SSID") == 0 || strlen(WIFI_SSID) == 0) {
    Serial.println("[WiFi] Default placeholder SSID detected -> starting offline SoftAP mode.");
    startFallbackAp();
    return;
  }

  Serial.printf("[WiFi] Connecting to '%s'...\n", WIFI_SSID);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);

  uint32_t startMs = millis();
  while (WiFi.status() != WL_CONNECTED && (millis() - startMs) < WIFI_CONNECT_TIMEOUT_MS) {
    vTaskDelay(pdMS_TO_TICKS(300));
    Serial.print(".");
  }
  Serial.println();

  if (WiFi.status() == WL_CONNECTED) {
    onWifiConnected();
  } else {
    Serial.println("[WiFi] Connection timeout -> enabling SoftAP fallback while retrying STA.");
    startFallbackAp();
  }
}

void networkLoop() {
  uint32_t now = millis();

  // Monitor Wi-Fi state every 3 seconds
  if (now - s_lastWifiCheckMs >= 3000UL) {
    s_lastWifiCheckMs = now;
    if (WiFi.status() == WL_CONNECTED) {
      SystemState st = stateSnapshot();
      if (!st.wifiConnected) {
        WiFi.softAPdisconnect(true);
        WiFi.mode(WIFI_STA);
        onWifiConnected();
      } else if (stateLock()) {
        g_state.wifiRssi = WiFi.RSSI();
        stateUnlock();
      }
    } else {
      SystemState st = stateSnapshot();
      if (st.wifiConnected) {
        Serial.println("[WiFi] Disconnected! Attempting reconnect...");
        if (stateLock()) {
          g_state.wifiConnected = false;
          g_state.mqttConnected = false;
          snprintf(g_state.mqttStatus, sizeof(g_state.mqttStatus), "No WiFi");
          stateUnlock();
        }
        WiFi.reconnect();
      }
    }
  }

  if (WiFi.status() != WL_CONNECTED) {
    return;
  }

  // Handle user-requested mode switch (PC Gateway <-> CoreIOT Direct)
  if (s_modeSwitchRequested) {
    s_modeSwitchRequested = false;
    if (s_mqtt.connected()) {
      s_mqtt.disconnect();
    }
    if (stateLock()) {
      g_state.mqttConnected = false;
      stateUnlock();
    }
    s_lastMqttAttemptMs = 0;
  }

  // Execute CoreIOT OTA download if scheduled
  if (s_otaTarget.pending) {
    performCoreIotOta();
    return;
  }

  // Maintain MQTT connection
  if (!s_mqtt.connected()) {
    if (stateLock()) {
      g_state.mqttConnected = false;
      stateUnlock();
    }
    if (now - s_lastMqttAttemptMs >= MQTT_RECONNECT_INTERVAL_MS || s_lastMqttAttemptMs == 0) {
      s_lastMqttAttemptMs = now;
      connectMqtt();
    }
    return;
  }

  s_mqtt.loop();

  // Publish telemetry periodically OR immediately when Fan/Pump/PIR changes
  SystemState st = stateSnapshot();
  if (st.telemetryDirty || (now - s_lastPublishMs >= TELEMETRY_PUBLISH_MS)) {
    s_lastPublishMs = now;
    mqttPublishTelemetryNow();
  }
}
