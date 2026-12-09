#include "hardware_control.h"

#include <Adafruit_NeoPixel.h>
#include <Wire.h>
#include "config.h"
#include "dht20_driver.h"

static DHT20Driver s_dht20(DHT20_I2C_ADDR, Wire);
static Adafruit_NeoPixel s_onboardNeo(NEO_ONBOARD_COUNT, NEO_ONBOARD_PIN, NEO_GRB + NEO_KHZ800);

#if ENABLE_EXTERNAL_RGB
static Adafruit_NeoPixel s_extRgb(RGB_EXT_COUNT, RGB_EXT_PIN, NEO_GRB + NEO_KHZ800);
#endif

static void writeActuatorPin(uint8_t pin, bool on, bool activeLow) {
  bool level = activeLow ? !on : on;
  digitalWrite(pin, level ? HIGH : LOW);
}

static void setAllNeoColor(uint8_t r, uint8_t g, uint8_t b) {
  s_onboardNeo.setPixelColor(0, s_onboardNeo.Color(r, g, b));
  s_onboardNeo.show();

#if ENABLE_EXTERNAL_RGB
  for (int i = 0; i < RGB_EXT_COUNT; ++i) {
    s_extRgb.setPixelColor(i, s_extRgb.Color(r, g, b));
  }
  s_extRgb.show();
#endif
}

void hardwareInit() {
  // 1. I2C Bus & DHT20
  Wire.begin(I2C_SDA_PIN, I2C_SCL_PIN);
  Wire.setClock(100000);
  bool ok = s_dht20.begin();
  Serial.printf("[HW] I2C initialized (SDA=GPIO%d, SCL=GPIO%d) | DHT20: %s\n",
                I2C_SDA_PIN, I2C_SCL_PIN, ok ? "DETECTED (0x38)" : "NOT FOUND");

  // 2. Soil Moisture ADC (12-bit, full 0-3.3V range on ADC1)
  analogReadResolution(12);
  analogSetPinAttenuation(SOIL_MOISTURE_PIN, ADC_11db);
  pinMode(SOIL_MOISTURE_PIN, INPUT);

  // 3. Fan & Pump Outputs (safe OFF at boot)
  pinMode(FAN_PIN, OUTPUT);
  pinMode(PUMP_PIN, OUTPUT);
  writeActuatorPin(FAN_PIN, false, FAN_ACTIVE_LOW);
  writeActuatorPin(PUMP_PIN, false, PUMP_ACTIVE_LOW);

  // 4. PIR Motion Sensor (pull-down prevents floating noise when unplugged)
#if ENABLE_PIR_SENSOR
  pinMode(PIR_PIN, INPUT_PULLDOWN);
#endif

  // 5. Status LED & NeoPixels
  pinMode(LED_STATUS_PIN, OUTPUT);
  digitalWrite(LED_STATUS_PIN, LOW);

  s_onboardNeo.begin();
  s_onboardNeo.setBrightness(40);
  s_onboardNeo.clear();
  s_onboardNeo.show();

#if ENABLE_EXTERNAL_RGB
  s_extRgb.begin();
  s_extRgb.setBrightness(60);
  s_extRgb.clear();
  s_extRgb.show();
#endif

  if (stateLock()) {
    g_state.dht20Ok       = ok;
    g_state.fanOn         = false;
    g_state.pumpOn        = false;
    g_state.localAutoMode = DEFAULT_LOCAL_AUTO_MODE;
    g_state.rgbMode       = RgbMode::AUTO_STATUS;
    stateUnlock();
  }
}

void hardwareSetFan(bool on) {
  writeActuatorPin(FAN_PIN, on, FAN_ACTIVE_LOW);
  bool changed = false;
  if (stateLock()) {
    if (g_state.fanOn != on) {
      g_state.fanOn = on;
      g_state.telemetryDirty = true;
      changed = true;
    }
    stateUnlock();
  }
  if (changed) {
    Serial.printf("[HW] Fan -> %s (GPIO%d)\n", on ? "ON" : "OFF", FAN_PIN);
  }
}

void hardwareSetPump(bool on) {
  writeActuatorPin(PUMP_PIN, on, PUMP_ACTIVE_LOW);
  bool changed = false;
  if (stateLock()) {
    if (g_state.pumpOn != on) {
      g_state.pumpOn = on;
      g_state.telemetryDirty = true;
      changed = true;
    }
    stateUnlock();
  }
  if (changed) {
    Serial.printf("[HW] Pump -> %s (GPIO%d)\n", on ? "ON" : "OFF", PUMP_PIN);
  }
}

void hardwareSetLocalAuto(bool enabled) {
  if (stateLock()) {
    g_state.localAutoMode = enabled;
    stateUnlock();
  }
  Serial.printf("[HW] Local Auto Mode -> %s\n", enabled ? "ENABLED" : "DISABLED");
}

void hardwareSetRgbMode(RgbMode mode) {
  if (stateLock()) {
    g_state.rgbMode = mode;
    stateUnlock();
  }
  Serial.printf("[HW] RGB Mode -> %s\n", rgbModeToString(mode));
}

void hardwareReadSensors() {
  // --- 1. DHT20 Temperature & Humidity ---
  float temp = 0.0f;
  float hum  = 0.0f;
  bool dhtOk = s_dht20.read(temp, hum);

  if (!dhtOk) {
    // Attempt automatic recovery if sensor was re-plugged
    if (s_dht20.begin()) {
      dhtOk = s_dht20.read(temp, hum);
    }
  }

  // --- 2. Soil Moisture (averaged ADC samples) ---
  long adcSum = 0;
  for (int i = 0; i < SOIL_ADC_SAMPLES; ++i) {
    adcSum += analogRead(SOIL_MOISTURE_PIN);
    vTaskDelay(pdMS_TO_TICKS(2));
  }
  int rawAdc = static_cast<int>(adcSum / SOIL_ADC_SAMPLES);

  float soilPct = 0.0f;
  if (SOIL_INVERT_READING) {
    float span = static_cast<float>(SOIL_ADC_DRY - SOIL_ADC_WET);
    if (span > 1.0f) {
      soilPct = (static_cast<float>(SOIL_ADC_DRY - rawAdc) * 100.0f) / span;
    }
  } else {
    float span = static_cast<float>(SOIL_ADC_WET - SOIL_ADC_DRY);
    if (span > 1.0f) {
      soilPct = (static_cast<float>(rawAdc - SOIL_ADC_DRY) * 100.0f) / span;
    }
  }
  if (soilPct < 0.0f) soilPct = 0.0f;
  if (soilPct > 100.0f) soilPct = 100.0f;

  // Round to 1 decimal place for clean telemetry
  temp    = roundf(temp * 10.0f) / 10.0f;
  hum     = roundf(hum * 10.0f) / 10.0f;
  soilPct = roundf(soilPct * 10.0f) / 10.0f;

  // --- 3. PIR Motion Sensor (with hold timer) ---
  uint32_t now = millis();
  bool pirPinHigh = false;
#if ENABLE_PIR_SENSOR
  pirPinHigh = (digitalRead(PIR_PIN) == HIGH);
#endif

  bool localAuto = false;
  bool currentFan = false;
  bool currentPump = false;
  bool pirChanged = false;

  if (stateLock()) {
    g_state.dht20Ok = dhtOk;
    if (dhtOk) {
      g_state.temperature = temp;
      g_state.humidity    = hum;
    }
    g_state.soilRawAdc   = rawAdc;
    g_state.soilMoisture = soilPct;

    bool prevPir = g_state.pirMotion;
    if (pirPinHigh) {
      g_state.lastPirMs = now;
      g_state.pirMotion = true;
    } else if (g_state.pirMotion && (now - g_state.lastPirMs >= PIR_HOLD_TIME_MS)) {
      g_state.pirMotion = false;
    }
    if (g_state.pirMotion != prevPir) {
      g_state.telemetryDirty = true;
      pirChanged = true;
    }

    g_state.overheatAlert = g_state.dht20Ok && (g_state.temperature > TEMP_ALERT_THRESHOLD);
    g_state.drySoilAlert  = (g_state.soilMoisture < SOIL_DRY_THRESHOLD);

    localAuto   = g_state.localAutoMode;
    currentFan  = g_state.fanOn;
    currentPump = g_state.pumpOn;
    stateUnlock();
  }

  if (pirChanged) {
    Serial.printf("[HW] PIR Motion -> %s\n", pirPinHigh ? "DETECTED" : "CLEARED");
  }

  // --- 4. Edge-triggered Auto-OFF (so manual Dashboard/Web control works freely in safe range) ---
  static bool s_fanAutoPendingOff = false;
  static bool s_pumpAutoPendingOff = false;

  if (dhtOk) {
    if (temp > TEMP_ALERT_THRESHOLD) {
      if (localAuto && !currentFan) {
        hardwareSetFan(true);
        currentFan = true;
      }
      if (currentFan) {
        s_fanAutoPendingOff = true;
      }
    } else if (temp < (TEMP_ALERT_THRESHOLD - TEMP_HYSTERESIS)) {
      if (s_fanAutoPendingOff && currentFan) {
        hardwareSetFan(false);
      }
      s_fanAutoPendingOff = false;
    }
  }

  if (soilPct < SOIL_DRY_THRESHOLD) {
    if (localAuto && !currentPump) {
      hardwareSetPump(true);
      currentPump = true;
    }
    if (currentPump) {
      s_pumpAutoPendingOff = true;
    }
  } else if (soilPct >= (SOIL_DRY_THRESHOLD + SOIL_HYSTERESIS)) {
    if (s_pumpAutoPendingOff && currentPump) {
      hardwareSetPump(false);
    }
    s_pumpAutoPendingOff = false;
  }
}

void hardwareUpdateIndicators(uint32_t tick) {
  SystemState st = stateSnapshot();

  // 1. Onboard D13 Status LED (GPIO 48)
  if (st.otaInProgress) {
    digitalWrite(LED_STATUS_PIN, (tick % 2 == 0) ? HIGH : LOW);
  } else if (st.mqttConnected) {
    // Heartbeat blink every ~2s
    digitalWrite(LED_STATUS_PIN, (tick % 8 == 0) ? HIGH : LOW);
  } else if (st.wifiConnected) {
    // Medium blink: Wi-Fi OK, waiting for MQTT
    digitalWrite(LED_STATUS_PIN, (tick % 4 < 2) ? HIGH : LOW);
  } else if (st.apModeActive) {
    // Solid ON in AP-only offline mode
    digitalWrite(LED_STATUS_PIN, HIGH);
  } else {
    // Fast blink while connecting Wi-Fi
    digitalWrite(LED_STATUS_PIN, (tick % 2 == 0) ? HIGH : LOW);
  }

  // 2. RGB LEDs (Onboard GPIO 45 + External 4-LED Strip GPIO 10)
  if (st.otaInProgress) {
    bool pulse = (tick % 2 == 0);
    setAllNeoColor(pulse ? 140 : 20, 0, pulse ? 255 : 60);
    return;
  }

  switch (st.rgbMode) {
    case RgbMode::OFF:
      setAllNeoColor(0, 0, 0);
      break;

    case RgbMode::GREEN:
      setAllNeoColor(0, 200, 60);
      break;

    case RgbMode::BLUE:
      setAllNeoColor(0, 110, 255);
      break;

    case RgbMode::WARM_WHITE:
      setAllNeoColor(255, 200, 120);
      break;

    case RgbMode::ALERT_BLINK:
      if (tick % 2 == 0) {
        setAllNeoColor(255, 0, 0);
      } else {
        setAllNeoColor(0, 0, 0);
      }
      break;

    case RgbMode::AUTO_STATUS:
    default:
      if (st.overheatAlert || st.pirMotion) {
        // Emergency alert: Red flashing
        if (tick % 2 == 0) {
          setAllNeoColor(255, 0, 0);
        } else {
          setAllNeoColor(25, 0, 0);
        }
      } else if (st.drySoilAlert) {
        // Dry soil warning: Amber / Yellow
        setAllNeoColor(255, 140, 0);
      } else if (st.fanOn || st.pumpOn) {
        // Actuator active: Cyan / Blue
        setAllNeoColor(0, 150, 255);
      } else {
        // Normal healthy status: Calm Green
        setAllNeoColor(0, 180, 70);
      }
      break;
  }
}

const char *rgbModeToString(RgbMode mode) {
  switch (mode) {
    case RgbMode::AUTO_STATUS: return "auto";
    case RgbMode::OFF:         return "off";
    case RgbMode::GREEN:       return "green";
    case RgbMode::BLUE:        return "blue";
    case RgbMode::WARM_WHITE:  return "warm";
    case RgbMode::ALERT_BLINK: return "alert";
    default:                   return "auto";
  }
}

RgbMode rgbModeFromString(const char *str) {
  if (!str) return RgbMode::AUTO_STATUS;
  if (strcasecmp(str, "off") == 0)   return RgbMode::OFF;
  if (strcasecmp(str, "green") == 0) return RgbMode::GREEN;
  if (strcasecmp(str, "blue") == 0)  return RgbMode::BLUE;
  if (strcasecmp(str, "warm") == 0)  return RgbMode::WARM_WHITE;
  if (strcasecmp(str, "alert") == 0) return RgbMode::ALERT_BLINK;
  return RgbMode::AUTO_STATUS;
}
