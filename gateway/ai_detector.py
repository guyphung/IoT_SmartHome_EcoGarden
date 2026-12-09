"""AI Anomaly & Early Fire Detector (T09) for SmartGarden PC Gateway."""

from collections import deque
import time
from typing import Any, Dict, Tuple


class FireAndAnomalyDetector:
    """Analyzes a sliding window of DHT20 & PIR readings to detect early fire or anomalies."""

    def __init__(self, window_size: int = 10) -> None:
        self._history: deque[Tuple[float, float, float, float, bool]] = deque(maxlen=window_size)

    def analyze(self, telemetry: Dict[str, Any]) -> Dict[str, Any]:
        """Return {"AI_event": ..., "AI_confidence": ...} for the latest telemetry sample."""
        now = time.time()
        temp = float(telemetry.get("temperature", 0.0) or 0.0)
        hum = float(telemetry.get("humidity", 0.0) or 0.0)
        soil = float(telemetry.get("soil_moisture", 0.0) or 0.0)
        pir = bool(telemetry.get("pir_motion", False))

        self._history.append((now, temp, hum, soil, pir))

        if len(self._history) >= 2:
            t0, temp0, hum0, _, _ = self._history[0]
            dt = max(now - t0, 1.0)
            temp_rise = temp - temp0
            hum_drop = hum0 - hum
            rate_per_min = (temp_rise / dt) * 60.0

            # Early fire signature: rapid temperature spike or extreme heat + humidity drop
            if temp >= 38.0 or (temp_rise >= 2.0 and dt <= 30.0) or (temp > 33.0 and hum_drop >= 5.0):
                conf = min(0.99, 0.85 + max(temp_rise, 0.0) * 0.03 + max(rate_per_min, 0.0) * 0.005)
                return {"AI_event": "Fire_Warning", "AI_confidence": round(conf, 2)}

        if temp > 31.0:
            conf = min(0.95, 0.80 + (temp - 31.0) * 0.03)
            return {"AI_event": "High_Temp_Alert", "AI_confidence": round(conf, 2)}

        return {"AI_event": "Normal", "AI_confidence": 0.96}
