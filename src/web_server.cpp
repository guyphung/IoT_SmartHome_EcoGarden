#include "web_server.h"

#include <ArduinoJson.h>
#include <ArduinoOTA.h>
#include <Update.h>
#include <WebServer.h>
#include <WiFi.h>

#include "app_state.h"
#include "config.h"
#include "hardware_control.h"
#include "mqtt_manager.h"

static WebServer s_server(HTTP_SERVER_PORT);
static bool s_otaAuthorized = false;
static bool s_otaUploadOk   = false;
static size_t s_otaWritten  = 0;

static const char INDEX_HTML[] PROGMEM = R"rawliteral(<!DOCTYPE html>
<html lang="vi">
<head>
<meta charset="UTF-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>YoloUNO Smart Garden</title>
<style>
  :root{--bg:#0f172a;--card:#1e293b;--border:#334155;--text:#f8fafc;--muted:#94a3b8;--accent:#38bdf8;--green:#22c55e;--red:#ef4444;--amber:#f59e0b}
  *{box-sizing:border-box;margin:0;padding:0;font-family:system-ui,-apple-system,Segoe UI,Roboto,sans-serif}
  body{background:var(--bg);color:var(--text);padding:16px;max-width:920px;margin:auto}
  header{background:linear-gradient(135deg,#0c4a6e,#1d4ed8);padding:18px 20px;border-radius:14px;margin-bottom:16px;display:flex;justify-content:space-between;align-items:center;flex-wrap:wrap;gap:10px}
  h1{font-size:1.25rem;font-weight:700}
  .sub{font-size:.82rem;color:#bae6fd;margin-top:3px}
  .badges{display:flex;gap:8px;flex-wrap:wrap}
  .badge{font-size:.75rem;padding:4px 10px;border-radius:999px;background:rgba(255,255,255,.16);font-weight:600}
  .badge.ok{background:rgba(34,197,94,.25);color:#86efac}
  .badge.warn{background:rgba(239,68,68,.28);color:#fca5a5}
  .grid{display:grid;grid-template-columns:repeat(auto-fit,minmax(190px,1fr));gap:12px;margin-bottom:14px}
  .card{background:var(--card);border:1px solid var(--border);border-radius:12px;padding:15px}
  .label{font-size:.8rem;color:var(--muted);margin-bottom:6px;display:flex;justify-content:space-between}
  .val{font-size:1.9rem;font-weight:700;letter-spacing:-.5px}
  .meta{font-size:.76rem;color:var(--muted);margin-top:6px}
  .hot{color:var(--red)} .dry{color:var(--amber)} .safe{color:var(--green)}
  .section-title{font-size:.95rem;font-weight:700;margin-bottom:12px;color:#e2e8f0}
  .ctrl-row{display:flex;justify-content:space-between;align-items:center;padding:10px 0;border-bottom:1px solid var(--border)}
  .ctrl-row:last-child{border-bottom:none}
  .btn{border:none;border-radius:8px;padding:8px 16px;font-weight:600;font-size:.85rem;cursor:pointer;transition:.15s}
  .btn-on{background:var(--green);color:#052e16}
  .btn-off{background:#334155;color:#e2e8f0}
  .btn-primary{background:var(--accent);color:#082f49}
  .btn-sm{padding:6px 11px;font-size:.78rem}
  .btn-row{display:flex;gap:8px;flex-wrap:wrap;margin-top:8px}
  .rgb-btn.active{outline:2px solid var(--accent);background:#0ea5e9;color:#082f49}
  .alert-bar{display:none;background:rgba(239,68,68,.2);border:1px solid var(--red);color:#fecaca;padding:10px 14px;border-radius:10px;margin-bottom:14px;font-size:.86rem;font-weight:600}
  input[type=file],input[type=password]{width:100%;background:#0f172a;border:1px solid var(--border);color:var(--text);padding:8px 10px;border-radius:8px;margin-bottom:8px;font-size:.85rem}
  .prog-wrap{width:100%;height:12px;background:#0f172a;border-radius:999px;overflow:hidden;margin:8px 0;display:none}
  .prog-bar{height:100%;width:0%;background:linear-gradient(90deg,#38bdf8,#22c55e);transition:width .15s}
  .two-col{display:grid;grid-template-columns:repeat(auto-fit,minmax(300px,1fr));gap:12px;margin-bottom:14px}
  footer{text-align:center;font-size:.75rem;color:var(--muted);margin-top:10px}
</style>
</head>
<body>
<header>
  <div>
    <h1>Smart Home &amp; Adaptive Garden</h1>
    <div class="sub">ESP32-S3 YoloUNO &bull; Local Web Server (T07) &amp; Wireless OTA (T14)</div>
  </div>
  <div class="badges">
    <span class="badge" id="bFw">FW v--</span>
    <span class="badge" id="bMode">Mode: --</span>
    <span class="badge" id="bMqtt">MQTT: --</span>
  </div>
</header>

<div id="alertBar" class="alert-bar"></div>

<div class="grid">
  <div class="card">
    <div class="label"><span>Nhiệt độ (DHT20)</span><span id="dhtStat">--</span></div>
    <div class="val" id="vTemp">-- &deg;C</div>
    <div class="meta">Ngưỡng bật quạt: &gt; 31.0 &deg;C</div>
  </div>
  <div class="card">
    <div class="label"><span>Độ ẩm không khí</span><span>I2C 0x38</span></div>
    <div class="val" id="vHum">-- %</div>
    <div class="meta">Cảm biến OhStem DHT20</div>
  </div>
  <div class="card">
    <div class="label"><span>Độ ẩm đất</span><span id="vAdc">ADC: --</span></div>
    <div class="val" id="vSoil">-- %</div>
    <div class="meta">Ngưỡng tưới cây: &lt; 30.0 %</div>
  </div>
  <div class="card">
    <div class="label"><span>Chuyển động PIR</span><span>GPIO 8</span></div>
    <div class="val" id="vPir">--</div>
    <div class="meta">Cảnh báo đột nhập / tiết kiệm điện</div>
  </div>
</div>

<div class="two-col">
  <div class="card">
    <div class="section-title">Điều khiển thiết bị cục bộ (LAN)</div>
    <div class="ctrl-row">
      <div><strong>Quạt mini (Kênh 1)</strong><div class="meta">Grove D3 / GPIO 6</div></div>
      <button id="btnFan" class="btn btn-off" onclick="toggleDevice('fan')">OFF</button>
    </div>
    <div class="ctrl-row">
      <div><strong>Máy bơm mini USB (Kênh 2)</strong><div class="meta">Grove D4 / GPIO 7</div></div>
      <button id="btnPump" class="btn btn-off" onclick="toggleDevice('pump')">OFF</button>
    </div>
    <div class="ctrl-row">
      <div><strong>Tự động cục bộ (Offline Failsafe)</strong><div class="meta">Tắt khi dùng RuleChain CoreIOT</div></div>
      <button id="btnAuto" class="btn btn-off" onclick="toggleDevice('local_auto')">OFF</button>
    </div>
    <div style="margin-top:12px">
      <div class="label"><span>Chế độ 4 LED RGB (Grove D7 / GPIO 10)</span></div>
      <div class="btn-row">
        <button class="btn btn-off btn-sm rgb-btn" data-mode="auto" onclick="setRgb('auto')">Auto</button>
        <button class="btn btn-off btn-sm rgb-btn" data-mode="green" onclick="setRgb('green')">Xanh lá</button>
        <button class="btn btn-off btn-sm rgb-btn" data-mode="blue" onclick="setRgb('blue')">Xanh dương</button>
        <button class="btn btn-off btn-sm rgb-btn" data-mode="warm" onclick="setRgb('warm')">Trắng ấm</button>
        <button class="btn btn-off btn-sm rgb-btn" data-mode="alert" onclick="setRgb('alert')">Cảnh báo</button>
        <button class="btn btn-off btn-sm rgb-btn" data-mode="off" onclick="setRgb('off')">Tắt</button>
      </div>
    </div>
  </div>

  <div class="card">
    <div class="section-title">Kết nối MQTT &amp; Cập nhật OTA (T14)</div>
    <div class="ctrl-row">
      <div><strong>Chế độ MQTT</strong><div class="meta" id="mInfo">IP: -- | RSSI: --</div></div>
      <button id="btnConnMode" class="btn btn-primary btn-sm" onclick="switchConnMode()">Đổi chế độ</button>
    </div>
    <div style="margin-top:12px">
      <div class="label"><span>Nạp Firmware không dây (.bin)</span><span id="otaStat">Sẵn sàng</span></div>
      <input type="file" id="otaFile" accept=".bin">
      <input type="password" id="otaPass" placeholder="Mật khẩu OTA (mặc định: smartgarden123)" value="smartgarden123">
      <button class="btn btn-primary" style="width:100%" onclick="uploadOta()">Upload Firmware OTA</button>
      <div class="prog-wrap" id="progWrap"><div class="prog-bar" id="progBar"></div></div>
    </div>
  </div>
</div>

<footer>Device ID: YoloUNO_S3_Node &bull; Nhóm Hy · Huy · Hưng &bull; HCMUT IoT 261</footer>

<script>
let st = {fan:false, pump:false, local_auto:false, connection_mode:0};

async function fetchStatus(){
  try{
    const r = await fetch('/api/status');
    const d = await r.json();
    st.fan = (d.fan_status === 'ON');
    st.pump = (d.pump_status === 'ON');
    st.local_auto = !!d.local_auto;
    st.connection_mode = d.connection_mode;

    document.getElementById('bFw').textContent = 'FW v' + d.fw_version;
    document.getElementById('bMode').textContent = d.connection_mode === 1 ? 'CoreIOT Direct' : 'PC Gateway';
    const bMqtt = document.getElementById('bMqtt');
    bMqtt.textContent = 'MQTT: ' + d.mqtt_status;
    bMqtt.className = 'badge ' + (d.mqtt_connected ? 'ok' : 'warn');

    document.getElementById('dhtStat').textContent = d.dht20_ok ? 'OK' : 'Chưa cắm!';
    const vTemp = document.getElementById('vTemp');
    vTemp.textContent = d.dht20_ok ? d.temperature.toFixed(1) + ' °C' : '-- °C';
    vTemp.className = 'val ' + (d.overheat_alert ? 'hot' : '');

    document.getElementById('vHum').textContent = d.dht20_ok ? d.humidity.toFixed(1) + ' %' : '-- %';

    const vSoil = document.getElementById('vSoil');
    vSoil.textContent = d.soil_moisture.toFixed(1) + ' %';
    vSoil.className = 'val ' + (d.dry_soil_alert ? 'dry' : 'safe');
    document.getElementById('vAdc').textContent = 'ADC: ' + d.soil_raw_adc;

    const vPir = document.getElementById('vPir');
    vPir.textContent = d.pir_motion ? 'CÓ NGƯỜI!' : 'An toàn';
    vPir.className = 'val ' + (d.pir_motion ? 'hot' : 'safe');

    setBtn('btnFan', st.fan);
    setBtn('btnPump', st.pump);
    setBtn('btnAuto', st.local_auto);

    document.querySelectorAll('.rgb-btn').forEach(b => {
      b.classList.toggle('active', b.dataset.mode === d.rgb_mode);
    });

    document.getElementById('mInfo').textContent = 'IP: ' + d.ip + ' | RSSI: ' + d.rssi + ' dBm';
    document.getElementById('btnConnMode').textContent =
      d.connection_mode === 1 ? 'Chuyển sang PC Gateway' : 'Test thẳng CoreIOT';

    const alerts = [];
    if(d.overheat_alert) alerts.push('QUÁ NHIỆT (>31°C)');
    if(d.dry_soil_alert) alerts.push('ĐẤT KHÔ (<30%)');
    if(d.pir_motion) alerts.push('PHÁT HIỆN CHUYỂN ĐỘNG PIR');
    const bar = document.getElementById('alertBar');
    if(alerts.length){
      bar.style.display = 'block';
      bar.textContent = 'CẢNH BÁO: ' + alerts.join('  |  ');
    } else {
      bar.style.display = 'none';
    }
  }catch(e){}
}

function setBtn(id, on){
  const el = document.getElementById(id);
  el.textContent = on ? 'ON' : 'OFF';
  el.className = 'btn ' + (on ? 'btn-on' : 'btn-off');
}

async function sendControl(payload){
  await fetch('/api/control', {
    method:'POST',
    headers:{'Content-Type':'application/json'},
    body: JSON.stringify(payload)
  });
  fetchStatus();
}

function toggleDevice(key){
  const p = {};
  p[key] = !st[key];
  sendControl(p);
}

function setRgb(mode){
  sendControl({rgb_mode: mode});
}

function switchConnMode(){
  const next = st.connection_mode === 1 ? 0 : 1;
  sendControl({connection_mode: next});
}

let otaBusy = false;

function uploadOta(){
  const fileInput = document.getElementById('otaFile');
  const pass = document.getElementById('otaPass').value;
  if(!fileInput.files.length){ alert('Vui lòng chọn file firmware.bin!'); return; }
  otaBusy = true;
  const form = new FormData();
  form.append('firmware', fileInput.files[0]);
  const xhr = new XMLHttpRequest();
  const wrap = document.getElementById('progWrap');
  const bar = document.getElementById('progBar');
  const stat = document.getElementById('otaStat');
  wrap.style.display = 'block';
  bar.style.width = '0%';
  stat.textContent = 'Đang nạp 0%...';

  xhr.upload.onprogress = e => {
    if(e.lengthComputable){
      const pct = Math.round((e.loaded / e.total) * 100);
      bar.style.width = pct + '%';
      stat.textContent = 'Đang nạp ' + pct + '%...';
    }
  };
  xhr.onload = () => {
    if(xhr.status === 200){
      bar.style.width = '100%';
      stat.textContent = 'Thành công! Đang khởi động lại...';
      setTimeout(() => location.reload(), 6000);
    } else {
      otaBusy = false;
      stat.textContent = 'Lỗi OTA: ' + xhr.responseText;
    }
  };
  xhr.onerror = () => {
    otaBusy = false;
    stat.textContent = 'Mất kết nối trong quá trình OTA';
  };
  xhr.open('POST', '/api/ota?pass=' + encodeURIComponent(pass));
  xhr.send(form);
}

fetchStatus();
setInterval(() => { if (!otaBusy) fetchStatus(); }, 2000);
</script>
</body>
</html>
)rawliteral";

static void handleRoot() {
  s_server.send_P(200, "text/html", INDEX_HTML);
}

static void handleApiStatus() {
  SystemState st = stateSnapshot();
  JsonDocument doc;

  doc["device_id"]       = DEVICE_ID;
  doc["fw_title"]        = FW_TITLE;
  doc["fw_version"]      = FW_VERSION;
  doc["dht20_ok"]        = st.dht20Ok;
  doc["temperature"]     = st.temperature;
  doc["humidity"]        = st.humidity;
  doc["soil_moisture"]   = st.soilMoisture;
  doc["soil_raw_adc"]    = st.soilRawAdc;
  doc["pir_motion"]      = st.pirMotion;
  doc["fan_status"]      = st.fanOn ? "ON" : "OFF";
  doc["pump_status"]     = st.pumpOn ? "ON" : "OFF";
  doc["local_auto"]      = st.localAutoMode;
  doc["rgb_mode"]        = rgbModeToString(st.rgbMode);
  doc["overheat_alert"]  = st.overheatAlert;
  doc["dry_soil_alert"]  = st.drySoilAlert;
  doc["connection_mode"] = st.connectionMode;
  doc["wifi_connected"]  = st.wifiConnected;
  doc["ap_mode"]         = st.apModeActive;
  doc["mqtt_connected"]  = st.mqttConnected;
  doc["mqtt_status"]     = st.mqttStatus;
  doc["ip"]              = st.ipAddress;
  doc["rssi"]            = st.wifiRssi;
  doc["uptime_sec"]      = millis() / 1000UL;

  String out;
  serializeJson(doc, out);
  s_server.send(200, "application/json", out);
}

static void handleApiControl() {
  if (!s_server.hasArg("plain")) {
    s_server.send(400, "application/json", "{\"error\":\"Missing JSON body\"}");
    return;
  }

  JsonDocument doc;
  DeserializationError err = deserializeJson(doc, s_server.arg("plain"));
  if (err) {
    s_server.send(400, "application/json", "{\"error\":\"Invalid JSON\"}");
    return;
  }

  if (doc["fan"].is<bool>()) {
    hardwareSetFan(doc["fan"].as<bool>());
  }
  if (doc["pump"].is<bool>()) {
    hardwareSetPump(doc["pump"].as<bool>());
  }
  if (doc["local_auto"].is<bool>()) {
    hardwareSetLocalAuto(doc["local_auto"].as<bool>());
  }
  if (doc["rgb_mode"].is<const char *>()) {
    hardwareSetRgbMode(rgbModeFromString(doc["rgb_mode"].as<const char *>()));
  }
  if (doc["connection_mode"].is<int>()) {
    int mode = doc["connection_mode"].as<int>();
    if (mode == MODE_PC_GATEWAY || mode == MODE_COREIOT_DIRECT) {
      mqttSetConnectionMode(static_cast<uint8_t>(mode));
    }
  }

  handleApiStatus();
}

static void handleOtaUploadData() {
  HTTPUpload &upload = s_server.upload();

  if (upload.status == UPLOAD_FILE_START) {
    s_otaAuthorized = true;
    s_otaUploadOk   = false;
    s_otaWritten    = 0;

    if (strlen(OTA_PASSWORD) > 0) {
      String provided = s_server.arg("pass");
      if (provided != OTA_PASSWORD) {
        s_otaAuthorized = false;
        Serial.println("[WebOTA] Rejected: wrong OTA password");
        return;
      }
    }

    Serial.printf("[WebOTA] Start upload: %s\n", upload.filename.c_str());
    if (stateLock()) {
      g_state.otaInProgress = true;
      g_state.otaProgress   = 0;
      snprintf(g_state.otaMessage, sizeof(g_state.otaMessage), "WebOTA Flashing");
      stateUnlock();
    }

    if (!Update.begin(UPDATE_SIZE_UNKNOWN)) {
      Update.printError(Serial);
      s_otaAuthorized = false;
    }
  } else if (upload.status == UPLOAD_FILE_WRITE) {
    if (!s_otaAuthorized) return;
    if (Update.write(upload.buf, upload.currentSize) != upload.currentSize) {
      Update.printError(Serial);
      s_otaAuthorized = false;
    } else {
      s_otaWritten += upload.currentSize;
    }
  } else if (upload.status == UPLOAD_FILE_END) {
    if (!s_otaAuthorized) return;
    if (Update.end(true)) {
      s_otaUploadOk = true;
      Serial.printf("[WebOTA] Success! Written %u bytes. Rebooting...\n",
                    static_cast<unsigned>(s_otaWritten));
    } else {
      Update.printError(Serial);
    }
  } else if (upload.status == UPLOAD_FILE_ABORTED) {
    Update.abort();
    if (stateLock()) {
      g_state.otaInProgress = false;
      snprintf(g_state.otaMessage, sizeof(g_state.otaMessage), "Aborted");
      stateUnlock();
    }
  }
}

static void handleOtaUploadComplete() {
  if (!s_otaAuthorized) {
    if (stateLock()) {
      g_state.otaInProgress = false;
      stateUnlock();
    }
    s_server.send(403, "text/plain", "Sai mat khau OTA hoac loi khoi tao Update!");
    return;
  }

  if (s_otaUploadOk) {
    s_server.sendHeader("Connection", "close");
    s_server.send(200, "text/plain", "OTA OK! Restarting...");
    vTaskDelay(pdMS_TO_TICKS(800));
    ESP.restart();
  } else {
    if (stateLock()) {
      g_state.otaInProgress = false;
      stateUnlock();
    }
    s_server.send(500, "text/plain", "OTA failed during flash write.");
  }
}

void webServerInit() {
  s_server.on("/", HTTP_GET, handleRoot);
  s_server.on("/api/status", HTTP_GET, handleApiStatus);
  s_server.on("/api/control", HTTP_POST, handleApiControl);
  s_server.on("/api/ota", HTTP_POST, handleOtaUploadComplete, handleOtaUploadData);
  s_server.onNotFound([]() {
    s_server.send(404, "application/json", "{\"error\":\"Not found\"}");
  });

  s_server.begin();
  Serial.printf("[Web] Local Web Server started on port %d\n", HTTP_SERVER_PORT);
}

void webServerLoop() {
  s_server.handleClient();
}

void arduinoOtaInit() {
  ArduinoOTA.setHostname(MDNS_HOSTNAME);
  if (strlen(OTA_PASSWORD) > 0) {
    ArduinoOTA.setPassword(OTA_PASSWORD);
  }

  ArduinoOTA.onStart([]() {
    Serial.println("[ArduinoOTA] Update started...");
    if (stateLock()) {
      g_state.otaInProgress = true;
      g_state.otaProgress   = 0;
      snprintf(g_state.otaMessage, sizeof(g_state.otaMessage), "ArduinoOTA");
      stateUnlock();
    }
  });

  ArduinoOTA.onProgress([](unsigned int progress, unsigned int total) {
    int pct = (total > 0) ? static_cast<int>((progress * 100U) / total) : 0;
    if (stateLock()) {
      g_state.otaProgress = pct;
      stateUnlock();
    }
  });

  ArduinoOTA.onEnd([]() {
    Serial.println("\n[ArduinoOTA] Update complete! Rebooting...");
  });

  ArduinoOTA.onError([](ota_error_t error) {
    Serial.printf("[ArduinoOTA] Error[%u]\n", static_cast<unsigned>(error));
    if (stateLock()) {
      g_state.otaInProgress = false;
      snprintf(g_state.otaMessage, sizeof(g_state.otaMessage), "OTA Error");
      stateUnlock();
    }
  });

  ArduinoOTA.begin();
  Serial.printf("[ArduinoOTA] Ready at %s.local\n", MDNS_HOSTNAME);
}

void arduinoOtaLoop() {
  ArduinoOTA.handle();
}
