"""PC AI Gateway MQTT Bridge (T08, T09, N01) for SmartGarden YoloUNO S3."""

import argparse
import json
import os
import random
import threading
import time
from pathlib import Path
from typing import Any, Dict

import paho.mqtt.client as mqtt
from dotenv import load_dotenv

from ai_detector import FireAndAnomalyDetector
from llm_assistant import parse_vietnamese_command

# Load .env from huy-gateway/.env if present
load_dotenv(Path(__file__).resolve().parent / ".env", override=True)

LOCAL_MQTT_HOST = os.getenv("LOCAL_MQTT_HOST", "127.0.0.1")
LOCAL_MQTT_PORT = int(os.getenv("LOCAL_MQTT_PORT", "1883"))
DEVICE_ID = os.getenv("DEVICE_ID", "YoloUNO_S3_Node")

COREIOT_HOST = os.getenv("COREIOT_HOST", "app.coreiot.io")
COREIOT_PORT = int(os.getenv("COREIOT_PORT", "1883"))
COREIOT_ACCESS_TOKEN = os.getenv("COREIOT_ACCESS_TOKEN", "").strip()

TOPIC_TELEMETRY = f"smartgarden/{DEVICE_ID}/telemetry"
TOPIC_STATE = f"smartgarden/{DEVICE_ID}/state"
TOPIC_CMD = f"smartgarden/{DEVICE_ID}/cmd"

detector = FireAndAnomalyDetector(window_size=10)


def make_mqtt_client(client_id: str) -> mqtt.Client:
    """Create paho-mqtt Client compatible with both v1.x and v2.x."""
    if hasattr(mqtt, "CallbackAPIVersion"):
        return mqtt.Client(mqtt.CallbackAPIVersion.VERSION2, client_id=client_id)
    return mqtt.Client(client_id=client_id)


def forward_to_coreiot(
    core_client: mqtt.Client,
    raw_payload: Dict[str, Any],
    local_client: mqtt.Client = None,
    local_connected: bool = False,
) -> None:
    """Run AI anomaly analysis and publish enriched JSON telemetry to CoreIOT."""
    ai_result = detector.analyze(raw_payload)
    enriched = {
        "device_id": raw_payload.get("device_id", DEVICE_ID),
        "temperature": raw_payload.get("temperature", 0.0),
        "humidity": raw_payload.get("humidity", 0.0),
        "soil_moisture": raw_payload.get("soil_moisture", 0.0),
        "pir_motion": bool(raw_payload.get("pir_motion", False)),
        "fan_status": raw_payload.get("fan_status", "OFF"),
        "pump_status": raw_payload.get("pump_status", "OFF"),
        "AI_event": ai_result["AI_event"],
        "AI_confidence": ai_result["AI_confidence"],
    }
    msg_str = json.dumps(enriched, ensure_ascii=False)
    print(f"[AI -> CoreIOT] {msg_str}")
    core_client.publish("v1/devices/me/telemetry", msg_str, qos=1)
    if local_client is not None and local_connected:
        local_client.publish(TOPIC_STATE, msg_str, qos=0, retain=True)


def llm_cli_loop(local_client: mqtt.Client) -> None:
    """Interactive Vietnamese command loop for LLM Assistant (N01)."""
    print("\n[LLM Assistant] Sẵn sàng! Gõ lệnh tiếng Việt bất kỳ lúc nào (VD: 'Trời nóng bật quạt'):\n")
    while True:
        try:
            text = input()
        except EOFError:
            break
        text = text.strip()
        if not text:
            continue

        result = parse_vietnamese_command(text)
        print(f"[LLM ({result['source']})] -> {result['reply']}")

        cmd: Dict[str, Any] = {}
        if result["fan"] is not None:
            cmd["fan"] = bool(result["fan"])
        if result["pump"] is not None:
            cmd["pump"] = bool(result["pump"])

        if cmd:
            payload = json.dumps(cmd)
            local_client.publish(TOPIC_CMD, payload, qos=1)
            print(f"[LLM -> YoloUNO] Published {TOPIC_CMD}: {payload}")


mock_state = {"fan": False, "pump": False}


def apply_cmd_to_mock(payload_str: str) -> None:
    """Update simulated fan/pump state from either CoreIOT RPC or LLM CLI JSON."""
    try:
        data = json.loads(payload_str)
    except json.JSONDecodeError:
        return
    method = data.get("method")
    if method == "setFan":
        mock_state["fan"] = bool(data.get("params"))
    elif method == "setPump":
        mock_state["pump"] = bool(data.get("params"))
    if "fan" in data:
        mock_state["fan"] = bool(data["fan"])
    if "pump" in data:
        mock_state["pump"] = bool(data["pump"])
    print(f"[Mock YoloUNO RX] {payload_str} -> fan={mock_state['fan']}, pump={mock_state['pump']}")


def mock_loop(core_client: mqtt.Client, local_client: mqtt.Client, is_local_connected) -> None:
    """Optional mock telemetry generator oscillating steadily around 29C and 50% soil moisture."""
    while True:
        sample = {
            "device_id": DEVICE_ID,
            "temperature": round(random.uniform(28.7, 29.3), 1),
            "humidity": round(random.uniform(62.0, 65.0), 1),
            "soil_moisture": round(random.uniform(49.0, 51.0), 1),
            "pir_motion": False,
            "fan_status": "ON" if mock_state["fan"] else "OFF",
            "pump_status": "ON" if mock_state["pump"] else "OFF",
        }
        forward_to_coreiot(core_client, sample, local_client, is_local_connected())
        time.sleep(3)


def main() -> None:
    parser = argparse.ArgumentParser(description="SmartGarden PC AI Gateway Bridge")
    parser.add_argument("--mock", action="store_true", help="Gửi dữ liệu giả (Mock Data) lên CoreIOT để test")
    parser.add_argument("--cli", action="store_true", help="Bật thêm nhập lệnh LLM ngay trong terminal này")
    args = parser.parse_args()

    if not COREIOT_ACCESS_TOKEN or COREIOT_ACCESS_TOKEN == "YOUR_COREIOT_ACCESS_TOKEN":
        print("[ERROR] Vui lòng tạo file gateway/.env và điền COREIOT_ACCESS_TOKEN!")
        return

    local_client = make_mqtt_client("SmartGarden_PC_Local")
    core_client = make_mqtt_client("SmartGarden_PC_CoreIOT")

    # 1. CoreIOT callbacks (receive RPC from Cloud -> forward to YoloUNO)
    def on_core_connect(client, userdata, flags, rc, properties=None):
        print(f"[CoreIOT] Connected (rc={rc}), subscribing v1/devices/me/rpc/request/+")
        client.subscribe("v1/devices/me/rpc/request/+")

    def on_core_message(client, userdata, msg):
        payload = msg.payload.decode("utf-8", errors="ignore")
        print(f"[CoreIOT RPC -> YoloUNO] {msg.topic}: {payload}")
        if args.mock:
            apply_cmd_to_mock(payload)
        else:
            local_client.publish(TOPIC_CMD, payload, qos=1)
        if msg.topic.startswith("v1/devices/me/rpc/request/"):
            req_id = msg.topic.split("/")[-1]
            client.publish(f"v1/devices/me/rpc/response/{req_id}", '{"ok":true}', qos=1)

    core_client.on_connect = on_core_connect
    core_client.on_message = on_core_message
    core_client.username_pw_set(COREIOT_ACCESS_TOKEN)

    # 2. Local Mosquitto callbacks
    def on_local_connect(client, userdata, flags, rc, properties=None):
        if args.mock:
            print(f"[Local MQTT (Mock)] Connected, subscribing {TOPIC_CMD}")
            client.subscribe(TOPIC_CMD)
        else:
            print(f"[Local MQTT] Connected ({LOCAL_MQTT_HOST}:{LOCAL_MQTT_PORT}), subscribing {TOPIC_TELEMETRY}")
            client.subscribe(TOPIC_TELEMETRY)

    def on_local_message(client, userdata, msg):
        raw_str = msg.payload.decode("utf-8", errors="ignore")
        if args.mock and msg.topic == TOPIC_CMD:
            apply_cmd_to_mock(raw_str)
            return
        print(f"\n[YoloUNO -> PC] {raw_str}")
        try:
            data = json.loads(raw_str)
            forward_to_coreiot(core_client, data, local_client, True)
        except json.JSONDecodeError as exc:
            print(f"[WARN] JSON không hợp lệ: {exc}")

    local_client.on_connect = on_local_connect
    local_client.on_message = on_local_message

    core_client.connect(COREIOT_HOST, COREIOT_PORT, keepalive=60)
    core_client.loop_start()

    local_connected = False
    try:
        local_client.connect(LOCAL_MQTT_HOST, LOCAL_MQTT_PORT, keepalive=60)
        local_client.loop_start()
        local_connected = True
    except Exception as exc:
        if not args.mock:
            raise
        print(f"[WARN] Chưa kết nối Mosquitto ({exc}) — --mock vẫn chạy tiếp nhưng chưa nhận lệnh từ llm_cli.")

    if args.cli:
        threading.Thread(target=llm_cli_loop, args=(local_client,), daemon=True).start()

    try:
        if args.mock:
            mock_loop(core_client, local_client, lambda: local_connected)
        else:
            while True:
                time.sleep(1)
    except KeyboardInterrupt:
        print("\nĐang dừng PC Gateway...")
    finally:
        core_client.loop_stop()
        if local_connected:
            local_client.loop_stop()


if __name__ == "__main__":
    main()
