"""Vietnamese Natural-Language LLM Assistant (N01) for SmartGarden PC Gateway."""

import json
import os
import re
from typing import Any, Dict, Optional

import requests


SYSTEM_PROMPT = (
    "Bạn là trợ lý điều khiển & giám sát nhà thông minh SmartGarden. "
    "Dựa vào câu lệnh tiếng Việt của người dùng và dữ liệu cảm biến hiện tại (nếu có), "
    "hãy trả về DUY NHẤT một JSON hợp lệ (không markdown) với cấu trúc: "
    "{\"fan\": true|false|null, \"pump\": true|false|null, \"reply\": \"câu trả lời tiếng Việt ngắn gọn, rõ ràng\"}. "
    "Quy tắc:\n"
    "- Nếu người dùng muốn điều khiển (VD: 'bật quạt', 'tưới cây', 'tắt hết'): đặt fan/pump thành true hoặc false.\n"
    "- Nếu người dùng chỉ hỏi thông số (VD: 'nhiệt độ bao nhiêu', 'độ ẩm đất thế nào', 'trạng thái hệ thống'): "
    "đặt fan: null, pump: null và trả lời chính xác số liệu từ Dữ liệu cảm biến hiện tại."
)


def _format_sensor_reply(s: str, st: Dict[str, Any]) -> Optional[str]:
    """Answer sensor or device status questions offline from latest_state."""
    is_question = any(k in s for k in [
        "bao nhiêu", "thế nào", "như nào", "sao rồi", "hiện tại", "kiểm tra",
        "xem", "nhiệt độ", "độ ẩm", "chuyển động", "pir", "trạng thái", "thông số", "tình hình", "ai"
    ])
    if not is_question:
        return None
    if not st:
        return "Chưa nhận được dữ liệu cảm biến nào từ mqtt_bridge."

    temp = st.get("temperature", "N/A")
    hum = st.get("humidity", "N/A")
    soil = st.get("soil_moisture", "N/A")
    pir = "Có chuyển động" if st.get("pir_motion") else "Không có"
    fan = st.get("fan_status", "N/A")
    pump = st.get("pump_status", "N/A")
    ai_ev = st.get("AI_event", "Normal")

    if "nhiệt độ" in s and "độ ẩm" not in s and "trạng thái" not in s and "thông số" not in s:
        return f"Nhiệt độ hiện tại là {temp}°C (Quạt đang {fan})."
    if "độ ẩm đất" in s or "đất" in s:
        return f"Độ ẩm đất hiện tại là {soil}% (Máy bơm đang {pump})."
    if "độ ẩm" in s:
        return f"Độ ẩm không khí: {hum}% | Độ ẩm đất: {soil}%."
    if "chuyển động" in s or "pir" in s:
        return f"Cảm biến PIR: {pir}."

    return (
        f"Nhiệt độ: {temp}°C | Độ ẩm: {hum}% | Đất: {soil}% | "
        f"PIR: {pir} | Quạt: {fan} | Bơm: {pump} | AI: {ai_ev}"
    )


def _fallback_vietnamese_parser(text: str, latest_state: Optional[Dict[str, Any]] = None) -> Dict[str, Any]:
    """Offline keyword fallback when GEMINI_API_KEY is not configured or unreachable."""
    s = text.lower()
    fan: Optional[bool] = None
    pump: Optional[bool] = None

    if "tắt hết" in s or "tắt tất cả" in s:
        fan, pump = False, False
    elif "bật hết" in s or "bật tất cả" in s:
        fan, pump = True, True
    else:
        if any(k in s for k in ["tắt quạt", "ngừng quạt", "dừng quạt"]):
            fan = False
        elif any(k in s for k in ["bật quạt", "mở quạt", "nóng"]):
            fan = True

        if any(k in s for k in ["tắt bơm", "tắt máy bơm", "ngừng bơm", "dừng bơm", "ngừng tưới", "tắt nước"]):
            pump = False
        elif any(k in s for k in ["bật bơm", "bật máy bơm", "mở bơm", "mở máy bơm", "tưới cây", "tưới nước", "đất khô", "hơi khô"]):
            pump = True

    actions = []
    if fan is True:
        actions.append("Bật quạt")
    elif fan is False:
        actions.append("Tắt quạt")
    if pump is True:
        actions.append("Bật máy bơm")
    elif pump is False:
        actions.append("Tắt máy bơm")

    if actions:
        reply = ", ".join(actions)
    else:
        sensor_reply = _format_sensor_reply(s, latest_state or {})
        reply = sensor_reply if sensor_reply else "Chưa nhận diện được lệnh bật/tắt hoặc câu hỏi thông số."

    return {"fan": fan, "pump": pump, "reply": reply, "source": "offline-fallback"}


def parse_vietnamese_command(text: str, latest_state: Optional[Dict[str, Any]] = None) -> Dict[str, Any]:
    """Parse natural Vietnamese text into fan/pump actions or sensor answers via Gemini or fallback."""
    api_key = os.getenv("GEMINI_API_KEY", "").strip()
    model = os.getenv("GEMINI_MODEL", "gemini-3.5-flash-lite").strip() or "gemini-3.5-flash-lite"

    if not api_key:
        return _fallback_vietnamese_parser(text, latest_state)

    state_str = json.dumps(latest_state, ensure_ascii=False) if latest_state else "Chưa có dữ liệu"
    prompt = f"{SYSTEM_PROMPT}\n\nDữ liệu cảm biến hiện tại: {state_str}\nNgười dùng: {text}"

    url = f"https://generativelanguage.googleapis.com/v1beta/models/{model}:generateContent?key={api_key}"
    payload = {
        "contents": [{"parts": [{"text": prompt}]}],
        "generationConfig": {"temperature": 0.1},
    }

    try:
        resp = requests.post(url, json=payload, timeout=25)
        resp.raise_for_status()
        data = resp.json()
        raw_text = data["candidates"][0]["content"]["parts"][0]["text"].strip()
        match = re.search(r"\{.*\}", raw_text, re.DOTALL)
        if match:
            parsed = json.loads(match.group(0))
            return {
                "fan": parsed.get("fan"),
                "pump": parsed.get("pump"),
                "reply": parsed.get("reply", "Đã thực thi lệnh."),
                "source": f"gemini:{model}",
            }
    except Exception as exc:
        fb = _fallback_vietnamese_parser(text, latest_state)
        err_msg = re.sub(r"key=[^&\s]+", "key=***", str(exc))
        fb["reply"] += f" (fallback: {err_msg})"
        return fb

    return _fallback_vietnamese_parser(text, latest_state)
