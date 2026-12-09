"""Dedicated Terminal CLI for Vietnamese LLM Assistant (N01)."""

import json
import os
from pathlib import Path
from typing import Any, Dict

import paho.mqtt.client as mqtt
from dotenv import load_dotenv

from llm_assistant import parse_vietnamese_command

load_dotenv(Path(__file__).resolve().parent / ".env", override=True)

LOCAL_MQTT_HOST = os.getenv("LOCAL_MQTT_HOST", "127.0.0.1")
LOCAL_MQTT_PORT = int(os.getenv("LOCAL_MQTT_PORT", "1883"))
DEVICE_ID = os.getenv("DEVICE_ID", "YoloUNO_S3_Node")
TOPIC_CMD = f"smartgarden/{DEVICE_ID}/cmd"
TOPIC_STATE = f"smartgarden/{DEVICE_ID}/state"
TOPIC_TELEMETRY = f"smartgarden/{DEVICE_ID}/telemetry"

latest_state: Dict[str, Any] = {}


def make_mqtt_client(client_id: str) -> mqtt.Client:
    """Create paho-mqtt Client compatible with both v1.x and v2.x."""
    if hasattr(mqtt, "CallbackAPIVersion"):
        return mqtt.Client(mqtt.CallbackAPIVersion.VERSION2, client_id=client_id)
    return mqtt.Client(client_id=client_id)


def main() -> None:
    local_client = make_mqtt_client("SmartGarden_LLM_CLI")
    mqtt_ready = False

    def on_connect(client, userdata, flags, rc, properties=None):
        client.subscribe(TOPIC_STATE)
        client.subscribe(TOPIC_TELEMETRY)

    def on_message(client, userdata, msg):
        try:
            data = json.loads(msg.payload.decode("utf-8", errors="ignore"))
            if isinstance(data, dict):
                latest_state.update(data)
        except json.JSONDecodeError:
            pass

    local_client.on_connect = on_connect
    local_client.on_message = on_message

    try:
        local_client.connect(LOCAL_MQTT_HOST, LOCAL_MQTT_PORT, keepalive=60)
        local_client.loop_start()
        mqtt_ready = True
        print(f"[MQTT] Đã kết nối Mosquitto ({LOCAL_MQTT_HOST}:{LOCAL_MQTT_PORT}) -> {TOPIC_CMD}")
    except Exception:
        print("[MQTT] Chưa thấy Mosquitto — chạy chế độ test LLM (chỉ in lệnh JSON, chưa gửi xuống mạch).")

    print("=== Trợ lý ảo SmartGarden (N01) ===")
    print("Có thể ra lệnh ('bật quạt', 'tưới cây') hoặc hỏi thông số ('nhiệt độ hiện tại bao nhiêu').")
    print("Gõ 'exit' để thoát:\n")

    try:
        while True:
            text = input("Bạn > ").strip()
            if not text:
                continue
            if text.lower() in ("exit", "quit"):
                break

            result = parse_vietnamese_command(text, latest_state=latest_state)
            print(f"Bot ({result['source']}) > {result['reply']}")

            cmd: Dict[str, Any] = {}
            if result["fan"] is not None:
                cmd["fan"] = bool(result["fan"])
            if result["pump"] is not None:
                cmd["pump"] = bool(result["pump"])

            if cmd:
                payload = json.dumps(cmd)
                if mqtt_ready:
                    local_client.publish(TOPIC_CMD, payload, qos=1)
                    print(f"[Đã gửi -> {TOPIC_CMD}] {payload}\n")
                else:
                    print(f"[JSON lệnh] {payload}\n")
            else:
                print()
    except (KeyboardInterrupt, EOFError):
        pass
    finally:
        if mqtt_ready:
            local_client.loop_stop()


if __name__ == "__main__":
    main()
