# IoT Smart Home & Eco Garden (ESP32-S3 YoloUNO · PC AI Gateway · CoreIOT)

An end-to-end IoT Smart Home and Adaptive Eco-Garden system built on **OhStem Yolo UNO (ESP32-S3)**, a **Python PC AI Gateway**, and the **CoreIOT** cloud platform.

## Repository Branch Structure

| Branch | Owner / Scope | Contents |
| :--- | :--- | :--- |
| **`HY_Hardware`** | Hardware & Embedded Firmware | PlatformIO project (`src/`, `include/`, `boards/`, `platformio.ini`, `lib/`, `test/`) |
| **`HUY_Gateway`** | PC AI Gateway & LLM Assistant | Python MQTT bridge, AI anomaly detector, and Vietnamese LLM CLI (`gateway/`) |
| **`HƯNG_CoreIoT`** | CoreIOT Cloud & Alerts | CoreIOT dashboard and automated RuleChain exports (`CoreIOT/`) |

---

## Implemented Technology Elements

- **T07**: Self-implemented on-device Local Web Server on ESP32-S3 for LAN/SoftAP monitoring and control.
- **T08**: PC IoT Gateway (`gateway/mqtt_bridge.py`) bridging local MQTT (Mosquitto) and CoreIOT Cloud two-way.
- **T09**: AI anomaly & early-fire detection (`gateway/ai_detector.py`) analyzing DHT20 & PIR time-series data (`Fire_Warning`, `High_Temp_Alert`, `Normal` with `AI_confidence`).
- **T11**: CoreIOT Dashboard (`CoreIOT/dashboard.json`) with real-time charts, value cards, AI monitor, and remote switches.
- **T12**: CoreIOT RuleChain (`CoreIOT/rulechain.json`) automating Fan (`> 31°C`) and Water Pump (`< 30%`) triggers with edge-triggered shutoff (`< 31°C` and `>= 50%`) that preserves manual Dashboard control.
- **T13**: Multi-type System Alarms (`Warning temperature`, `Warning soil moisture`, `Warning motion detected`, `Warning fire`) and Discord Embed webhook notifications.
- **T14**: Wireless Over-The-Air (OTA) firmware updates via Local Web OTA, `ArduinoOTA`, and CoreIOT OTA.
- **N01**: Vietnamese natural-language Virtual Assistant (`gateway/llm_assistant.py` & `gateway/llm_cli.py`) powered by Gemini (`gemini-3.5-flash-lite`) with offline fallback.

*(Note: Custom PlatformIO C++/FreeRTOS firmware is implemented on YoloUNO instead of Tasmota for native DHT20 I2C support, custom Web UI, and multi-mode OTA.)*

---

## Hardware Pinout (OhStem Yolo UNO ESP32-S3)

| Component | Grove Port | ESP32-S3 Pin | Notes |
| :--- | :--- | :--- | :--- |
| **DHT20 Temp & Humidity** | Red `I2C1`–`I2C4` | `SDA = GPIO 11`, `SCL = GPIO 12` | I2C address `0x38` |
| **Soil Moisture Sensor** | Yellow `A1-A0` | `A0 = GPIO 1` (`ADC1_CH0`) | Calibrated in `include/config.h` |
| **2-Channel USB Switch (Pump)** | White `D4-D3` | `D4 = GPIO 7` (`USB_OUTPUT2`) | Mini USB water pump |
| **Mini Fan (Grove 4-pin)** | White `D8-D7` | `D7 = GPIO 10` | `ENABLE_EXTERNAL_RGB = 0` |
| **PIR Motion Sensor** | White `D6-D5` | `D5 = GPIO 8` | `INPUT_PULLDOWN` enabled |
| **Onboard Indicators** | Onboard | `GPIO 45` (NeoPixel), `GPIO 48` (`D13`) | Status & alert colors |

---

## Setup & Usage Instructions

### 1. ESP32-S3 Firmware (`HY_Hardware`)

1. Install **VS Code** with the **PlatformIO IDE** extension.
2. Copy `include/secrets.example.h` to `include/secrets.h` (ignored by Git) and fill in:
   - `WIFI_SSID` and `WIFI_PASSWORD` (**2.4 GHz** network).
   - `DEFAULT_CONNECTION_MODE`: `0` for PC Gateway, `1` for CoreIOT Direct.
   - `GATEWAY_MQTT_HOST`: LAN IPv4 address of the PC running Mosquitto (when using mode `0`).
   - `COREIOT_ACCESS_TOKEN`: Device access token from CoreIOT (when using mode `1`).
3. Build and flash over USB using the `yolo_uno` environment:
   ```powershell
   pio run -e yolo_uno -t upload
   pio device monitor -e yolo_uno
   ```
4. **Local Web UI & Wireless OTA (T07 & T14)**:
   - Open `http://<ESP32_IP>` (or `http://yolo-uno-garden.local`) in a browser on the same LAN.
   - If Wi-Fi is unavailable, the board starts fallback SoftAP `YoloUNO_SmartGarden` (password `12345678`, URL `http://192.168.4.1`).
   - To perform Web OTA: bump `FW_VERSION` in `include/config.h`, run `pio run -e yolo_uno` (Build only) to generate `.pio/build/yolo_uno/firmware.bin`, disconnect USB from PC (use external `VIN` or USB power adapter), and upload `firmware.bin` via the Web UI using `OTA_PASSWORD` (`smartgarden123` by default).

---

### 2. PC AI Gateway & LLM Assistant (`HUY_Gateway`)

1. **Install and configure Eclipse Mosquitto** on the PC:
   - Add to `mosquitto.conf`:
     ```conf
     listener 1883
     allow_anonymous true
     ```
   - Restart the `Mosquitto Broker` service and allow TCP port `1883` in Windows Firewall.
2. **Install Python dependencies**:
   ```powershell
   pip install -r gateway/requirements.txt
   ```
3. **Configure environment variables**:
   - Copy `gateway/.env.example` to `gateway/.env` (ignored by Git).
   - Fill in `COREIOT_ACCESS_TOKEN` and (optionally) `GEMINI_API_KEY` (`GEMINI_MODEL=gemini-3.5-flash-lite`).
4. **Run the MQTT Bridge & AI Detector**:
   - With real hardware:
     ```powershell
     python gateway/mqtt_bridge.py
     ```
   - Without hardware (mock mode oscillating around 29°C and 50% soil moisture):
     ```powershell
     python gateway/mqtt_bridge.py --mock
     ```
5. **Run the Vietnamese LLM Assistant CLI** (in a second terminal):
   ```powershell
   python gateway/llm_cli.py
   ```
   Supports both device control (e.g., *"Bật quạt và tưới cây"*) and live sensor queries (e.g., *"Nhiệt độ hiện tại là bao nhiêu?"*).

---

### 3. CoreIOT Cloud (`HƯNG_CoreIoT`)

1. Create a device on CoreIOT (`app.coreiot.io`) and copy its Access Token.
2. Import `CoreIOT/dashboard.json` under **Dashboards** and bind the entity alias to your device.
3. Import `CoreIOT/rulechain.json` under **Rule Chains**, open the **`Send Discord`** node, replace `YOUR_WEBHOOK_ID/YOUR_WEBHOOK_TOKEN` with your Discord Webhook URL, save, and assign the RuleChain to your Device Profile.

---

## JSON Data Contract

- **YoloUNO → PC Gateway** (`smartgarden/YoloUNO_S3_Node/telemetry`):
  ```json
  {
    "device_id": "YoloUNO_S3_Node",
    "temperature": 29.0,
    "humidity": 55.0,
    "soil_moisture": 50.0,
    "pir_motion": false,
    "fan_status": "OFF",
    "pump_status": "OFF"
  }
  ```
- **PC Gateway → CoreIOT** (`v1/devices/me/telemetry`): adds `"AI_event"` (`"Normal"` / `"High_Temp_Alert"` / `"Fire_Warning"`) and `"AI_confidence"`.
- **Commands / RPC → YoloUNO** (`smartgarden/YoloUNO_S3_Node/cmd`):
  - RPC style: `{"method": "setFan", "params": true}`, `{"method": "setPump", "params": true}`
  - Direct JSON (used by LLM CLI): `{"fan": true, "pump": false}`
