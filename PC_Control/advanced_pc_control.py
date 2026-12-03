"""ColdMatrix PC gateway for the ESP32/STM32 environment controller."""

from __future__ import annotations

import ipaddress
import json
import math
import os
import queue
import re
import socket
import threading
import time
import urllib.error
import urllib.request
import webbrowser
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from urllib.parse import parse_qs, urlparse


BASE_DIR = Path(__file__).resolve().parent
WEB_DIR = BASE_DIR / "web"
THRESHOLDS_PATH = BASE_DIR / "thresholds_config.json"
AI_CONFIG_PATH = BASE_DIR / "ai_config.json"
GATEWAY_CONFIG_PATH = BASE_DIR / "gateway_config.json"

HOST = "0.0.0.0"
HTTP_PORT = 8765
ESP_TCP_PORT = 8288
DEEPSEEK_URL = "https://api.deepseek.com/chat/completions"
DEEPSEEK_MODEL = "deepseek-v4-flash"

DEVICES = [
    {"id": 1, "pin": "PF1", "name": "照明/执行1", "description": "STM32 GPIOF PIN1"},
    {"id": 2, "pin": "PF2", "name": "制冷/执行2", "description": "STM32 GPIOF PIN2"},
    {"id": 3, "pin": "PF3", "name": "制热/执行3", "description": "STM32 GPIOF PIN3"},
    {"id": 4, "pin": "PF4", "name": "通风/执行4", "description": "STM32 GPIOF PIN4"},
    {"id": 5, "pin": "PA11", "name": "压缩/执行5", "description": "STM32 GPIOA PIN11"},
    {"id": 6, "pin": "PA12", "name": "加湿/执行6", "description": "STM32 GPIOA PIN12"},
]

DEFAULT_THRESHOLDS = {
    "temperature": {"label": "温度", "unit": "C", "enabled": True, "min": 18.0, "max": 30.0, "action": 3},
    "humidity": {"label": "湿度", "unit": "%RH", "enabled": True, "min": 40.0, "max": 75.0, "action": 6},
    "eco2": {"label": "CO2", "unit": "ppm", "enabled": True, "min": 0.0, "max": 1000.0, "action": 4},
    "tvoc": {"label": "TVOC", "unit": "ppb", "enabled": True, "min": 0.0, "max": 220.0, "action": 4},
    "pressure": {"label": "气压", "unit": "hPa", "enabled": False, "min": 970.0, "max": 1040.0, "action": 1},
    "lux": {"label": "光照", "unit": "Lux", "enabled": False, "min": 80.0, "max": 1200.0, "action": 1},
    "wind": {"label": "风速", "unit": "m/s", "enabled": False, "min": 0.0, "max": 1.2, "action": 4},
}

DEFAULT_AI_CONFIG = {
    "requestMode": "manual",
    "controlMode": "human",
    "aiTransport": "auto",
    "intervalSec": 300,
    "autoRun": False,
    "lastAutoRun": 0,
}

DEFAULT_GATEWAY_CONFIG = {
    "espIp": "",
    "tcpPort": ESP_TCP_PORT,
    "httpPort": 80,
    "autoConnect": True,
}

CITY_POINTS = [
    ("北京", 39.9042, 116.4074), ("上海", 31.2304, 121.4737),
    ("广州", 23.1291, 113.2644), ("深圳", 22.5431, 114.0579),
    ("杭州", 30.2741, 120.1551), ("南京", 32.0603, 118.7969),
    ("武汉", 30.5928, 114.3055), ("成都", 30.5728, 104.0668),
    ("重庆", 29.5630, 106.5516), ("西安", 34.3416, 108.9398),
    ("天津", 39.3434, 117.3616), ("青岛", 36.0671, 120.3826),
    ("郑州", 34.7466, 113.6254), ("长沙", 28.2282, 112.9388),
    ("苏州", 31.2989, 120.5853), ("宁波", 29.8683, 121.5440),
    ("厦门", 24.4798, 118.0894), ("哈尔滨", 45.8038, 126.5349),
    ("沈阳", 41.8057, 123.4315), ("长春", 43.8171, 125.3235),
    ("济南", 36.6512, 117.1201), ("合肥", 31.8206, 117.2272),
    ("南昌", 28.6820, 115.8579), ("福州", 26.0745, 119.2965),
    ("昆明", 25.0389, 102.7183), ("贵阳", 26.6470, 106.6302),
    ("南宁", 22.8170, 108.3669), ("海口", 20.0442, 110.1999),
    ("兰州", 36.0611, 103.8343), ("乌鲁木齐", 43.8256, 87.6168),
    ("拉萨", 29.6520, 91.1721), ("呼和浩特", 40.8426, 111.7492),
    ("银川", 38.4872, 106.2309), ("太原", 37.8706, 112.5489),
]


def now_text() -> str:
    return time.strftime("%H:%M:%S")


def load_json(path: Path, fallback):
    try:
        return json.loads(path.read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError, TypeError):
        return json.loads(json.dumps(fallback, ensure_ascii=False))


def write_json(path: Path, data) -> None:
    path.write_text(json.dumps(data, ensure_ascii=False, indent=2), encoding="utf-8")


def primary_lan_ips() -> list[str]:
    candidates = []
    probe = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    try:
        probe.connect(("223.5.5.5", 53))
        candidates.append(probe.getsockname()[0])
    except OSError:
        pass
    finally:
        probe.close()
    try:
        for item in socket.getaddrinfo(socket.gethostname(), None, socket.AF_INET):
            candidates.append(item[4][0])
    except OSError:
        pass
    result = []
    for value in candidates:
        try:
            address = ipaddress.ip_address(value)
        except ValueError:
            continue
        if address.is_loopback or address.is_link_local or not address.is_private:
            continue
        if value not in result:
            result.append(value)
    return result


def nearest_city(lat: float | None, lon: float | None) -> dict:
    if lat is None or lon is None or abs(lat) < 0.0001 or abs(lon) < 0.0001:
        return {"name": "未定位", "distanceKm": None}

    def distance(lat1, lon1, lat2, lon2):
        radius = 6371.0
        p1, p2 = math.radians(lat1), math.radians(lat2)
        dp = math.radians(lat2 - lat1)
        dl = math.radians(lon2 - lon1)
        a = math.sin(dp / 2) ** 2 + math.cos(p1) * math.cos(p2) * math.sin(dl / 2) ** 2
        return radius * 2 * math.atan2(math.sqrt(a), math.sqrt(1 - a))

    name, km = min(
        ((name, distance(lat, lon, city_lat, city_lon)) for name, city_lat, city_lon in CITY_POINTS),
        key=lambda item: item[1],
    )
    return {"name": name, "distanceKm": round(km, 1)}


def normalize_sensor_values(values: dict) -> dict:
    aliases = {
        "T": "temperature", "TEMP": "temperature", "TEMPERATURE": "temperature",
        "H": "humidity", "HUMI": "humidity", "HUMIDITY": "humidity",
        "CO2": "eco2", "ECO2": "eco2", "VOC": "tvoc", "TVOC": "tvoc",
        "PRESS": "pressure", "PRESSURE": "pressure", "LUX": "lux",
        "WIND": "wind", "LAT": "latitude", "LON": "longitude", "LNG": "longitude",
        "TIME": "timestamp",
    }
    result = {}
    numeric = {"temperature", "humidity", "pressure", "eco2", "tvoc", "lux", "wind", "latitude", "longitude"}
    for key, value in values.items():
        normalized = aliases.get(str(key).upper(), str(key).lower())
        try:
            result[normalized] = float(value) if normalized in numeric else value
        except (TypeError, ValueError):
            result[normalized] = value
    return result


def load_thresholds() -> dict:
    saved = load_json(THRESHOLDS_PATH, DEFAULT_THRESHOLDS)
    result = {}
    for key, default in DEFAULT_THRESHOLDS.items():
        item = saved.get(key, {})
        result[key] = {
            **default,
            "enabled": bool(item.get("enabled", default["enabled"])),
            "min": float(item.get("min", default["min"])),
            "max": float(item.get("max", default["max"])),
            "action": max(1, min(6, int(item.get("action", default["action"])))),
        }
    return result


def save_thresholds(items: dict) -> dict:
    current = load_thresholds()
    for key, default in DEFAULT_THRESHOLDS.items():
        incoming = items.get(key, {})
        low = float(incoming.get("min", current[key]["min"]))
        high = float(incoming.get("max", current[key]["max"]))
        if not math.isfinite(low) or not math.isfinite(high) or low >= high:
            raise ValueError(f"{default['label']}阈值下限必须小于上限")
        current[key].update(
            enabled=bool(incoming.get("enabled", current[key]["enabled"])),
            min=low,
            max=high,
            action=max(1, min(6, int(incoming.get("action", current[key]["action"])))),
        )
    write_json(THRESHOLDS_PATH, current)
    return current


def load_ai_config() -> dict:
    cfg = {**DEFAULT_AI_CONFIG, **load_json(AI_CONFIG_PATH, DEFAULT_AI_CONFIG)}
    if cfg["requestMode"] not in {"voice", "manual", "auto"}:
        cfg["requestMode"] = "manual"
    if cfg["controlMode"] not in {"human", "ai_auto", "ai_request"}:
        cfg["controlMode"] = "human"
    if cfg["aiTransport"] not in {"auto", "pc", "esp32"}:
        cfg["aiTransport"] = "auto"
    cfg["intervalSec"] = max(15, min(86400, int(cfg.get("intervalSec", 300))))
    cfg["autoRun"] = bool(cfg.get("autoRun", False))
    return cfg


def save_ai_config(data: dict) -> dict:
    cfg = load_ai_config()
    cfg.update({key: data[key] for key in ("requestMode", "controlMode", "aiTransport") if key in data})
    if cfg["requestMode"] not in {"voice", "manual", "auto"}:
        cfg["requestMode"] = "manual"
    if cfg["controlMode"] not in {"human", "ai_auto", "ai_request"}:
        cfg["controlMode"] = "human"
    if cfg["aiTransport"] not in {"auto", "pc", "esp32"}:
        cfg["aiTransport"] = "auto"
    if "intervalSec" in data:
        cfg["intervalSec"] = max(15, min(86400, int(data["intervalSec"])))
    if "autoRun" in data:
        cfg["autoRun"] = bool(data["autoRun"])
    write_json(AI_CONFIG_PATH, cfg)
    return cfg


class Esp32Link:
    def __init__(self):
        gateway = {**DEFAULT_GATEWAY_CONFIG, **load_json(GATEWAY_CONFIG_PATH, DEFAULT_GATEWAY_CONFIG)}
        self.sock: socket.socket | None = None
        self.connected = False
        self.http_reachable = False
        self.ip = str(gateway.get("espIp", "")).strip()
        self.tcp_port = int(gateway.get("tcpPort", ESP_TCP_PORT))
        self.http_port = int(gateway.get("httpPort", 80))
        self.auto_connect = bool(gateway.get("autoConnect", True))
        self.lock = threading.RLock()
        self.send_lock = threading.Lock()
        self.connect_lock = threading.Lock()
        self.threshold_sync_lock = threading.Lock()
        self.ack_condition = threading.Condition(self.lock)
        self.subscribers: list[queue.Queue] = []
        self.logs = []
        self.ai_logs = []
        self.ai_history = []
        self.pending_ai_commands = []
        self.sensors = {}
        self.devices = {str(item["id"]): 0 for item in DEVICES}
        self.device_ack_versions = {str(item["id"]): 0 for item in DEVICES}
        self.threshold_ack_versions = {key: 0 for key in DEFAULT_THRESHOLDS}
        self.threshold_ack_status = {key: False for key in DEFAULT_THRESHOLDS}
        self.last_update = ""
        self.city = {"name": "未定位", "distanceKm": None}
        self.ai_state = {"status": 0, "riskLevel": 0, "lastAnalysisTime": 0}
        self.ai_api_key = os.environ.get("DEEPSEEK_API_KEY", "").strip()
        if not self.ai_api_key.startswith("sk-"):
            self.ai_api_key = ""
        self.message_counter = 0
        self.running = True

    def start(self) -> None:
        threading.Thread(target=self.reconnect_loop, daemon=True).start()

    def save_gateway_config(self) -> None:
        write_json(GATEWAY_CONFIG_PATH, {
            "espIp": self.ip,
            "tcpPort": self.tcp_port,
            "httpPort": self.http_port,
            "autoConnect": self.auto_connect,
        })

    def snapshot(self) -> dict:
        with self.lock:
            return {
                "connected": self.connected,
                "tcpConnected": self.connected,
                "httpReachable": self.http_reachable,
                "ip": self.ip,
                "tcpPort": self.tcp_port,
                "httpPort": self.http_port,
                "autoConnect": self.auto_connect,
                "sensors": dict(self.sensors),
                "devices": dict(self.devices),
                "lastUpdate": self.last_update,
                "city": dict(self.city),
                "logs": list(self.logs[-180:]),
                "aiLogs": list(self.ai_logs[-180:]),
                "aiHistory": list(self.ai_history[-80:]),
                "pendingAiCommands": list(self.pending_ai_commands),
                "aiState": dict(self.ai_state),
                "thresholds": load_thresholds(),
                "aiConfig": load_ai_config(),
                "aiKeyConfigured": bool(self.ai_api_key),
                "deviceMeta": DEVICES,
                "mobileUrls": [f"http://{ip}:{HTTP_PORT}/" for ip in primary_lan_ips()],
                "serverTime": time.time(),
            }

    def publish(self, event: dict) -> None:
        with self.lock:
            subscribers = list(self.subscribers)
        for events in subscribers:
            try:
                events.put_nowait(event)
            except queue.Full:
                pass

    def subscribe(self):
        events = queue.Queue(maxsize=128)
        with self.lock:
            self.subscribers.append(events)
        return events

    def unsubscribe(self, events) -> None:
        with self.lock:
            if events in self.subscribers:
                self.subscribers.remove(events)

    def add_log(self, text: str) -> None:
        item = {"time": now_text(), "text": text}
        with self.lock:
            self.logs.append(item)
            self.logs = self.logs[-300:]
        self.publish({"type": "log", "item": item})

    def add_ai_log(self, text: str, level: str = "info") -> None:
        item = {"time": now_text(), "level": level, "text": text}
        with self.lock:
            self.ai_logs.append(item)
            self.ai_logs = self.ai_logs[-300:]
        self.publish({"type": "ai_log", "item": item})

    def connect(self, ip: str | None = None, tcp_port: int | None = None,
                http_port: int | None = None, silent: bool = False):
        with self.connect_lock:
            if ip is not None:
                self.ip = str(ip).strip()
            if tcp_port is not None:
                self.tcp_port = int(tcp_port)
            if http_port is not None:
                self.http_port = int(http_port)
            if not self.ip:
                return False, "ESP32 IP 未配置"
            with self.lock:
                if self.connected and self.sock:
                    return True, "already connected"
            self._close_socket(silent=True)
            try:
                sock = socket.create_connection((self.ip, self.tcp_port), timeout=4)
                sock.settimeout(1)
            except OSError as exc:
                if not silent:
                    self.add_log(f"ESP32 TCP 连接失败 {self.ip}:{self.tcp_port}: {exc}")
                return False, str(exc)
            with self.lock:
                self.sock = sock
                self.connected = True
                self.auto_connect = True
            self.save_gateway_config()
            self.add_log(f"ESP32 TCP 已连接 {self.ip}:{self.tcp_port}")
            threading.Thread(target=self.receive_loop, args=(sock,), daemon=True).start()
            threading.Thread(target=self.sync_thresholds, daemon=True).start()
            return True, "connected"

    def _close_socket(self, silent: bool = False) -> None:
        with self.lock:
            sock, was_connected = self.sock, self.connected
            self.sock, self.connected = None, False
        if sock:
            try:
                sock.shutdown(socket.SHUT_RDWR)
            except OSError:
                pass
            try:
                sock.close()
            except OSError:
                pass
        if was_connected and not silent:
            self.add_log("ESP32 TCP 已断开")

    def disconnect(self, permanent: bool = True, silent: bool = False) -> None:
        if permanent:
            self.auto_connect = False
            self.save_gateway_config()
        self._close_socket(silent=silent)

    def reconnect_loop(self) -> None:
        while self.running:
            if self.auto_connect and self.ip and not self.connected:
                self.connect(silent=True)
            time.sleep(3)

    def ensure_connected(self) -> tuple[bool, str]:
        with self.lock:
            if self.connected and self.sock:
                return True, "connected"
        return self.connect(silent=False)

    def send_line(self, line: str, auto_connect: bool = True):
        if auto_connect:
            ok, message = self.ensure_connected()
            if not ok:
                return False, f"ESP32 TCP 未连接: {message}"
        with self.lock:
            sock = self.sock
        if not sock:
            return False, "ESP32 TCP 未连接，请先填写IP并连接"
        try:
            with self.send_lock:
                sock.sendall((line.rstrip("\n") + "\n").encode("utf-8"))
        except OSError as exc:
            self._close_socket(silent=True)
            self.add_log(f"TCP 发送失败: {exc}")
            return False, str(exc)
        self.add_log(f"TX {line}")
        return True, "sent"

    def receive_loop(self, sock: socket.socket) -> None:
        buffer = ""
        while self.running:
            with self.lock:
                if self.sock is not sock or not self.connected:
                    break
            try:
                data = sock.recv(2048)
            except socket.timeout:
                continue
            except OSError:
                break
            if not data:
                break
            buffer += data.decode("utf-8", errors="replace")
            while "\n" in buffer:
                line, buffer = buffer.split("\n", 1)
                self.handle_line(line.strip())
            if len(buffer) > 8192:
                buffer = ""
                self.add_log("ESP32 TCP 收到超长未分行数据，已丢弃")
        with self.lock:
            if self.sock is sock:
                self.sock = None
                was_connected = self.connected
                self.connected = False
            else:
                was_connected = False
        try:
            sock.close()
        except OSError:
            pass
        if was_connected:
            self.add_log("ESP32 TCP 意外断开，后台将自动重连")

    def handle_line(self, line: str) -> None:
        if not line:
            return
        self.add_log(f"RX {line[:500]}")
        if line.startswith(("ENV:", "ENV,")):
            values = {}
            for part in line[4:].replace(";", ",").split(","):
                if "=" in part:
                    key, value = part.split("=", 1)
                    values[key.strip()] = value.strip()
            if values:
                self.update_sensors(normalize_sensor_values(values))
            return
        if line.startswith("AI_TEXT:"):
            payload = line[8:]
            timestamp, text = payload.split(";", 1) if ";" in payload else ("0", payload)
            when = int(timestamp) if timestamp.isdigit() and int(timestamp) > 0 else int(time.time())
            self.record_ai_message("assistant", text.replace("|", "\n").strip(), "ESP32语音", when)
            return
        if line.startswith("AI_ERROR:"):
            self.record_ai_message("error", line[9:].strip(), "ESP32", int(time.time()))
            return
        if line.startswith("AI:STATUS"):
            values = {}
            for part in line[3:].split(";"):
                if "=" in part:
                    key, value = part.split("=", 1)
                    values[key.strip().upper()] = value.strip()
            with self.lock:
                self.ai_state["status"] = int(values.get("STATUS", self.ai_state["status"]))
                self.ai_state["riskLevel"] = int(values.get("RISK", self.ai_state["riskLevel"]))
                self.ai_state["lastAnalysisTime"] = int(values.get("LAST", int(time.time())))
                state = dict(self.ai_state)
            self.publish({"type": "ai_state", "state": state})
            return
        if line.startswith("DEVICE:"):
            parts = line.split(":")
            if len(parts) >= 3 and parts[1] in self.devices:
                device_id = parts[1]
                on = parts[2].upper() in {"1", "ON", "TRUE"}
                with self.ack_condition:
                    self.devices[device_id] = 1 if on else 0
                    self.device_ack_versions[device_id] += 1
                    devices = dict(self.devices)
                    self.ack_condition.notify_all()
                self.publish({"type": "devices", "devices": devices})
            return
        if line.startswith("THRESH:"):
            parts = line.split(":")
            if len(parts) >= 3 and parts[1] in self.threshold_ack_versions:
                key = parts[1]
                with self.ack_condition:
                    self.threshold_ack_status[key] = parts[2].upper() == "OK"
                    self.threshold_ack_versions[key] += 1
                    self.ack_condition.notify_all()
            return
        if line.startswith("ERROR:"):
            self.add_log(f"ESP32 拒绝命令: {line[6:]}")

    def update_sensors(self, values: dict) -> None:
        with self.lock:
            self.sensors.update(values)
            try:
                self.city = nearest_city(float(self.sensors.get("latitude")), float(self.sensors.get("longitude")))
            except (TypeError, ValueError):
                self.city = {"name": "未定位", "distanceKm": None}
            self.last_update = time.strftime("%Y-%m-%d %H:%M:%S")
            sensors, city, updated = dict(self.sensors), dict(self.city), self.last_update
        self.publish({"type": "sensors", "sensors": sensors, "city": city, "lastUpdate": updated})

    def control_device(self, device_id: int, on: bool, timeout: float = 3.5):
        key = str(device_id)
        with self.ack_condition:
            before = self.device_ack_versions[key]
        ok, message = self.send_line(f"CMD:DEVICE,{device_id},{1 if on else 0}")
        if not ok:
            return False, message
        deadline = time.monotonic() + timeout
        with self.ack_condition:
            while time.monotonic() < deadline:
                if self.device_ack_versions[key] > before and self.devices[key] == (1 if on else 0):
                    return True, "STM32 已确认"
                self.ack_condition.wait(max(0.01, deadline - time.monotonic()))
        return False, "命令已到 ESP32，但 STM32 未在超时内确认；请检查串口接线和两端新固件"

    def send_threshold(self, key: str, item: dict, timeout: float = 2.5):
        with self.ack_condition:
            before = self.threshold_ack_versions[key]
        ok, message = self.send_line(
            f"CFG:THRESH,{key},{int(item['enabled'])},{item['min']},{item['max']},{item['action']}"
        )
        if not ok:
            return False, message
        deadline = time.monotonic() + timeout
        with self.ack_condition:
            while time.monotonic() < deadline:
                if self.threshold_ack_versions[key] > before:
                    return self.threshold_ack_status[key], "STM32 已确认" if self.threshold_ack_status[key] else "STM32 拒绝阈值"
                self.ack_condition.wait(max(0.01, deadline - time.monotonic()))
        return False, "STM32 未确认阈值"

    def sync_thresholds(self) -> dict:
        with self.threshold_sync_lock:
            if not self.connected:
                return {"sent": 0, "total": len(DEFAULT_THRESHOLDS), "failed": list(DEFAULT_THRESHOLDS)}
            thresholds = load_thresholds()
            sent = 0
            failed = []
            for key, item in thresholds.items():
                ok, _ = self.send_threshold(key, item)
                if ok:
                    sent += 1
                else:
                    failed.append(key)
        self.add_log(f"阈值同步完成 {sent}/{len(thresholds)}，失败: {failed or '无'}")
        return {"sent": sent, "total": len(thresholds), "failed": failed}

    def record_ai_message(self, role: str, text: str, source: str, timestamp: int | None = None) -> dict:
        timestamp = timestamp or int(time.time())
        text = str(text or "").strip()
        risk = 0
        if any(word in text for word in ("危险", "严重", "超标", "立即", "报警")):
            risk = 2
        elif any(word in text for word in ("注意", "警告", "偏高", "偏低", "异常")):
            risk = 1
        with self.lock:
            if role in {"assistant", "error"}:
                for existing in self.ai_history[:4]:
                    if existing["role"] == role and existing["text"] == text and abs(existing["timestamp"] - timestamp) <= 5:
                        return existing
            self.message_counter += 1
            entry = {
                "id": f"{timestamp}-{self.message_counter}", "timestamp": timestamp,
                "source": source, "role": role, "text": text, "riskLevel": risk,
            }
            self.ai_history.insert(0, entry)
            self.ai_history = self.ai_history[:100]
            if role in {"assistant", "error"}:
                self.ai_state = {"status": 3 if role == "error" else 0,
                                 "riskLevel": risk, "lastAnalysisTime": timestamp}
        level = "error" if role == "error" else ("request" if role == "user" else "reply")
        self.add_ai_log(f"{source} {'请求' if role == 'user' else '回复'}: {text[:180]}", level)
        self.publish({"type": "ai_history", "entry": entry, "state": dict(self.ai_state)})
        return entry


link = Esp32Link()


def esp_http_url(path: str) -> str:
    if not link.ip:
        raise ValueError("ESP32 IP 未配置")
    port = "" if link.http_port == 80 else f":{link.http_port}"
    return f"http://{link.ip}{port}{path}"


def esp32_http(path: str, method: str = "GET", body=None, timeout: int = 8):
    data = json.dumps(body, ensure_ascii=False).encode("utf-8") if body is not None else None
    request = urllib.request.Request(esp_http_url(path), data=data, method=method)
    request.add_header("Content-Type", "application/json; charset=utf-8")
    try:
        with urllib.request.urlopen(request, timeout=timeout) as response:
            text = response.read().decode("utf-8", errors="replace")
            link.http_reachable = True
            return text, response.status
    except urllib.error.HTTPError as exc:
        link.http_reachable = True
        return exc.read().decode("utf-8", errors="replace"), exc.code
    except OSError:
        link.http_reachable = False
        raise


def pc_deepseek(question: str) -> str:
    if not link.ai_api_key:
        raise RuntimeError("PC 直连密钥未配置，请先输入新密钥")
    with link.lock:
        sensors = dict(link.sensors)
    context = json.dumps(sensors, ensure_ascii=False) if sensors else "暂无传感器数据"
    system = (
        "你是智能环境监测与设备控制助手。当前传感器数据：" + context +
        "。请用简洁中文回答。如需控制设备，只能使用 DEVICE1=ON/OFF 到 DEVICE6=ON/OFF 格式。"
    )
    payload = json.dumps({
        "model": DEEPSEEK_MODEL,
        "messages": [{"role": "system", "content": system}, {"role": "user", "content": question}],
        "stream": False,
        "max_tokens": 512,
    }, ensure_ascii=False).encode("utf-8")
    request = urllib.request.Request(DEEPSEEK_URL, data=payload, method="POST")
    request.add_header("Authorization", f"Bearer {link.ai_api_key}")
    request.add_header("Content-Type", "application/json; charset=utf-8")
    try:
        with urllib.request.urlopen(request, timeout=45) as response:
            raw = response.read().decode("utf-8")
    except urllib.error.HTTPError as exc:
        raw = exc.read().decode("utf-8", errors="replace")
        try:
            detail = json.loads(raw).get("error", {}).get("message", raw)
        except json.JSONDecodeError:
            detail = raw
        raise RuntimeError(f"DeepSeek HTTP {exc.code}: {detail[:240]}") from exc
    except OSError as exc:
        raise RuntimeError(f"PC 无法连接 DeepSeek: {exc}") from exc
    try:
        return json.loads(raw)["choices"][0]["message"]["content"]
    except (json.JSONDecodeError, KeyError, IndexError, TypeError) as exc:
        raise RuntimeError("DeepSeek 返回格式异常") from exc


def esp_deepseek(question: str) -> str:
    text, status = esp32_http("/api/deepseek", "POST", {"question": question}, timeout=50)
    try:
        payload = json.loads(text)
    except json.JSONDecodeError as exc:
        raise RuntimeError("ESP32 返回了无效 JSON，请更新并重刷 ESP32 固件") from exc
    reply = str(payload.get("reply") or payload.get("error") or "DeepSeek 请求失败")
    if status != 200 or not payload.get("ok", False):
        raise RuntimeError(reply)
    return reply


def parse_ai_commands(text: str) -> list[dict]:
    commands = []
    upper = text.upper()
    for device in DEVICES:
        tokens = [f"DEVICE{device['id']}", f"D{device['id']}", device["pin"].upper()]
        state = None
        for token in tokens:
            match = re.search(rf"{re.escape(token)}\s*[:=]\s*(ON|OFF|1|0)\b", upper)
            if match:
                state = 1 if match.group(1) in {"ON", "1"} else 0
                break
            if re.search(rf"(?:打开|开启)\s*{re.escape(token)}", text, re.IGNORECASE):
                state = 1
                break
            if re.search(rf"(?:关闭|停止)\s*{re.escape(token)}", text, re.IGNORECASE):
                state = 0
                break
        if state is not None:
            commands.append({"device": device["id"], "state": state, "pin": device["pin"]})
    return commands


def apply_ai_commands(text: str, mode: str) -> list[dict]:
    commands = parse_ai_commands(text)
    if mode == "ai_auto":
        for command in commands:
            ok, message = link.control_device(command["device"], bool(command["state"]))
            link.add_ai_log(
                f"AI 自动控制 {command['pin']} -> {'ON' if command['state'] else 'OFF'}: {message}",
                "control" if ok else "error",
            )
    elif mode == "ai_request" and commands:
        with link.lock:
            link.pending_ai_commands = commands
        link.add_ai_log("AI 控制建议已进入人工确认队列", "control")
        link.publish({"type": "pending_commands", "commands": commands})
    return commands


def json_response(handler, data, status=200):
    payload = json.dumps(data, ensure_ascii=False).encode("utf-8")
    handler.send_response(status)
    handler.send_header("Content-Type", "application/json; charset=utf-8")
    handler.send_header("Cache-Control", "no-store")
    handler.send_header("Access-Control-Allow-Origin", "*")
    handler.send_header("Content-Length", str(len(payload)))
    handler.end_headers()
    handler.wfile.write(payload)


def parse_body(handler) -> dict:
    length = int(handler.headers.get("Content-Length", "0"))
    if length < 0 or length > 1024 * 1024:
        raise ValueError("请求体长度无效")
    payload = handler.rfile.read(length)
    if len(payload) != length:
        raise ValueError("请求体不完整")
    data = json.loads(payload.decode("utf-8") or "{}")
    if not isinstance(data, dict):
        raise ValueError("请求体必须为 JSON 对象")
    return data


class Handler(BaseHTTPRequestHandler):
    def log_message(self, _format, *args):
        return

    def do_OPTIONS(self):
        self.send_response(204)
        self.send_header("Access-Control-Allow-Origin", "*")
        self.send_header("Access-Control-Allow-Headers", "Content-Type")
        self.send_header("Access-Control-Allow-Methods", "GET,POST,OPTIONS")
        self.end_headers()

    def serve_file(self, path: Path, content_type: str):
        try:
            payload = path.read_bytes()
        except OSError:
            self.send_error(404)
            return
        self.send_response(200)
        self.send_header("Content-Type", content_type)
        self.send_header("Cache-Control", "no-store")
        self.send_header("Content-Length", str(len(payload)))
        self.end_headers()
        self.wfile.write(payload)

    def do_GET(self):
        path = urlparse(self.path).path
        static = {
            "/": ("index.html", "text/html; charset=utf-8"),
            "/index.html": ("index.html", "text/html; charset=utf-8"),
            "/manifest.webmanifest": ("manifest.webmanifest", "application/manifest+json"),
            "/sw.js": ("sw.js", "application/javascript"),
            "/icon.svg": ("icon.svg", "image/svg+xml"),
        }
        if path in static:
            name, mime = static[path]
            self.serve_file(WEB_DIR / name, mime)
            return
        if path == "/api/state":
            json_response(self, link.snapshot())
            return
        if path == "/api/events":
            events = link.subscribe()
            self.send_response(200)
            self.send_header("Content-Type", "text/event-stream; charset=utf-8")
            self.send_header("Cache-Control", "no-cache")
            self.send_header("Connection", "keep-alive")
            self.end_headers()
            try:
                while True:
                    try:
                        event = events.get(timeout=15)
                    except queue.Empty:
                        event = {"type": "ping", "time": time.time()}
                    self.wfile.write(("data: " + json.dumps(event, ensure_ascii=False) + "\n\n").encode("utf-8"))
                    self.wfile.flush()
            except OSError:
                pass
            finally:
                link.unsubscribe(events)
            return
        if path == "/api/esp32/proxy":
            esp_path = parse_qs(urlparse(self.path).query).get("path", ["/"])[0]
            try:
                text, status = esp32_http(esp_path)
                self.send_response(status)
                self.send_header("Content-Type", "application/json; charset=utf-8")
                self.send_header("Content-Length", str(len(text.encode("utf-8"))))
                self.end_headers()
                self.wfile.write(text.encode("utf-8"))
            except Exception as exc:
                json_response(self, {"ok": False, "error": str(exc)}, 502)
            return
        self.send_error(404)

    def do_POST(self):
        path = urlparse(self.path).path
        try:
            data = parse_body(self)
        except (ValueError, json.JSONDecodeError):
            json_response(self, {"ok": False, "error": "JSON 请求格式错误"}, 400)
            return
        try:
            if path == "/api/connect":
                ip = str(data.get("ip", "")).strip()
                if not ip:
                    json_response(self, {"ok": False, "error": "请输入 ESP32 IP"}, 400)
                    return
                ok, message = link.connect(ip, int(data.get("tcpPort", ESP_TCP_PORT)), int(data.get("httpPort", 80)))
                if ok:
                    try:
                        esp32_http("/api/data", timeout=3)
                    except OSError as exc:
                        link.add_log(f"ESP32 TCP 已连接，但 HTTP 端口不可达: {exc}")
                json_response(self, {"ok": ok, "message": message, **link.snapshot()}, 200 if ok else 502)
                return
            if path == "/api/disconnect":
                link.disconnect()
                json_response(self, {"ok": True})
                return
            if path == "/api/refresh":
                text, status = esp32_http("/api/data")
                payload = json.loads(text)
                link.update_sensors(normalize_sensor_values(payload))
                json_response(self, {"ok": status == 200, "data": link.snapshot()["sensors"], "city": link.city}, status)
                return
            if path == "/api/device":
                device_id = int(data.get("id", 0))
                if device_id < 1 or device_id > 6:
                    json_response(self, {"ok": False, "error": "设备编号必须为 1-6"}, 400)
                    return
                state = bool(data.get("state"))
                ok, message = link.control_device(device_id, state)
                json_response(self, {"ok": ok, "message": message, "devices": link.snapshot()["devices"]}, 200 if ok else 502)
                return
            if path == "/api/thresholds":
                thresholds = save_thresholds(data.get("thresholds", {}))
                result = link.sync_thresholds()
                ok = result["sent"] == result["total"]
                json_response(self, {"ok": ok, "thresholds": thresholds, **result,
                                     "error": None if ok else "阈值已保存，但部分项目未获 STM32 确认"}, 200 if ok else 502)
                return
            if path == "/api/ai/config":
                cfg = save_ai_config(data)
                link.add_ai_log(
                    f"AI 模式更新: 请求={cfg['requestMode']} 控制={cfg['controlMode']} 通道={cfg['aiTransport']} 间隔={cfg['intervalSec']}s"
                )
                json_response(self, {"ok": True, "config": cfg})
                return
            if path == "/api/ai/key":
                api_key = str(data.get("apiKey", "")).strip()
                if not api_key.startswith("sk-") or len(api_key) < 16:
                    json_response(self, {"ok": False, "error": "请输入新生成的有效 DeepSeek 密钥"}, 400)
                    return
                link.ai_api_key = api_key
                esp_configured = False
                warning = ""
                if bool(data.get("syncEsp", True)):
                    try:
                        text, status = esp32_http("/api/deepseek/config", "POST", {"apiKey": api_key}, timeout=8)
                        payload = json.loads(text)
                        esp_configured = status == 200 and bool(payload.get("configured"))
                        if not esp_configured:
                            warning = payload.get("error", "ESP32 未接受密钥")
                    except Exception as exc:
                        warning = f"PC 密钥已生效，但 ESP32 同步失败: {exc}"
                link.add_ai_log(f"DeepSeek 新密钥已在 PC 内存中生效；ESP32同步={'成功' if esp_configured else '未完成'}")
                json_response(self, {"ok": True, "pcConfigured": True,
                                     "espConfigured": esp_configured, "warning": warning})
                return
            if path == "/api/ai/analyze":
                cfg = load_ai_config()
                question = str(data.get("question", "")).strip() or (
                    "请分析当前环境数据，指出异常指标，并在需要控制设备时用 "
                    "DEVICE1=ON/OFF 到 DEVICE6=ON/OFF 的格式给出建议。"
                )
                source = str(data.get("source", cfg["requestMode"]))
                user_entry = link.record_ai_message("user", question, source)
                with link.lock:
                    link.ai_state.update({"status": 1, "riskLevel": 0, "lastAnalysisTime": int(time.time())})
                link.publish({"type": "ai_state", "state": dict(link.ai_state)})
                transport = cfg["aiTransport"]
                used = "pc" if transport == "pc" or (transport == "auto" and link.ai_api_key) else "esp32"
                try:
                    reply = pc_deepseek(question) if used == "pc" else esp_deepseek(question)
                except Exception as exc:
                    message = f"AI 请求失败: {exc}"
                    entry = link.record_ai_message("error", message, f"{used.upper()}/DeepSeek")
                    json_response(self, {"ok": False, "error": message, "reply": message,
                                         "entry": entry, "userEntry": user_entry, "transport": used}, 502)
                    return
                entry = link.record_ai_message("assistant", reply, f"{used.upper()}/DeepSeek")
                commands = apply_ai_commands(reply, cfg["controlMode"])
                json_response(self, {"ok": True, "reply": reply, "entry": entry,
                                     "userEntry": user_entry, "commands": commands,
                                     "pendingCommands": link.pending_ai_commands, "transport": used})
                return
            if path == "/api/ai/confirm":
                commands = data.get("commands") or link.pending_ai_commands
                done, failed = [], []
                for item in commands:
                    device_id = int(item.get("device", 0))
                    state = bool(item.get("state"))
                    if device_id < 1 or device_id > 6:
                        failed.append({"device": device_id, "error": "invalid id"})
                        continue
                    ok, message = link.control_device(device_id, state)
                    (done if ok else failed).append({"device": device_id, "state": int(state), "message": message})
                with link.lock:
                    link.pending_ai_commands = []
                link.publish({"type": "pending_commands", "commands": []})
                link.add_ai_log(f"人工确认 AI 控制: 成功={done} 失败={failed}", "control")
                json_response(self, {"ok": not failed, "done": done, "failed": failed}, 200 if not failed else 502)
                return
            if path == "/api/ai/reject":
                with link.lock:
                    link.pending_ai_commands = []
                link.publish({"type": "pending_commands", "commands": []})
                link.add_ai_log("人工拒绝 AI 控制建议", "control")
                json_response(self, {"ok": True})
                return
            if path == "/api/send":
                ok, message = link.send_line(str(data.get("payload", "")).strip())
                json_response(self, {"ok": ok, "message": message}, 200 if ok else 502)
                return
            if path == "/api/esp32/proxy":
                esp_path = str(data.get("path", "/"))
                text, status = esp32_http(esp_path, "POST", data.get("body"), timeout=50 if esp_path == "/api/deepseek" else 8)
                self.send_response(status)
                self.send_header("Content-Type", "application/json; charset=utf-8")
                self.send_header("Content-Length", str(len(text.encode("utf-8"))))
                self.end_headers()
                self.wfile.write(text.encode("utf-8"))
                return
        except Exception as exc:
            link.add_log(f"API {path} 异常: {exc}")
            json_response(self, {"ok": False, "error": str(exc)}, 500)
            return
        self.send_error(404)


def main():
    server = ThreadingHTTPServer((HOST, HTTP_PORT), Handler)
    server.daemon_threads = True
    link.start()
    urls = [f"http://{ip}:{HTTP_PORT}/" for ip in primary_lan_ips()]
    print(f"ColdMatrix PC control: http://127.0.0.1:{HTTP_PORT}/")
    if urls:
        print("Mobile access (same LAN): " + "  ".join(urls))
    else:
        print("Mobile access: no usable LAN IPv4 address detected")
    print("If the phone cannot open the page, run allow_mobile_access.bat once as administrator.")
    if os.environ.get("COLDMATRIX_NO_BROWSER") != "1":
        threading.Timer(0.8, lambda: webbrowser.open(f"http://127.0.0.1:{HTTP_PORT}/")).start()
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        pass
    finally:
        link.running = False
        link.disconnect(permanent=False, silent=True)
        server.server_close()


if __name__ == "__main__":
    main()
