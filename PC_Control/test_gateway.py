import json
import socket
import tempfile
import threading
import time
import unittest
import urllib.error
import urllib.request
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path

import advanced_pc_control as gateway


class MockEsp:
    def __init__(self):
        self.running = True
        self.commands = []
        self.tcp = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
        self.tcp.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        self.tcp.bind(("127.0.0.1", 0))
        self.tcp.listen(2)
        self.tcp_port = self.tcp.getsockname()[1]
        self.http = ThreadingHTTPServer(("127.0.0.1", 0), self.http_handler())
        self.http_port = self.http.server_address[1]
        threading.Thread(target=self.accept_loop, daemon=True).start()
        threading.Thread(target=self.http.serve_forever, daemon=True).start()

    def http_handler(self):
        outer = self

        class Handler(BaseHTTPRequestHandler):
            def log_message(self, _format, *args):
                return

            def send_json(self, value, status=200):
                payload = json.dumps(value).encode()
                self.send_response(status)
                self.send_header("Content-Type", "application/json")
                self.send_header("Content-Length", str(len(payload)))
                self.end_headers()
                self.wfile.write(payload)

            def do_GET(self):
                if self.path == "/api/data":
                    self.send_json({"temperature": 24.5, "humidity": 62,
                                    "latitude": 30.2741, "longitude": 120.1551})
                else:
                    self.send_error(404)

            def do_POST(self):
                length = int(self.headers.get("Content-Length", "0"))
                body = json.loads(self.rfile.read(length) or b"{}")
                if self.path == "/api/deepseek/config":
                    self.send_json({"ok": True, "configured": bool(body.get("apiKey"))})
                elif self.path == "/api/deepseek":
                    if body.get("question") == "fail":
                        self.send_json({"ok": False, "reply": "mock failure"}, 502)
                    else:
                        self.send_json({"ok": True, "reply": "analysis ok DEVICE1=ON"})
                else:
                    self.send_error(404)

        return Handler

    def accept_loop(self):
        while self.running:
            try:
                client, _ = self.tcp.accept()
            except OSError:
                return
            threading.Thread(target=self.client_loop, args=(client,), daemon=True).start()

    def client_loop(self, client):
        buffer = b""
        try:
            while self.running:
                data = client.recv(256)
                if not data:
                    return
                buffer += data
                while b"\n" in buffer:
                    raw, buffer = buffer.split(b"\n", 1)
                    line = raw.decode().strip()
                    self.commands.append(line)
                    if line.startswith("CMD:DEVICE,"):
                        _, device, state = line.split(",")
                        response = f"DEVICE:{device}:{'ON' if state == '1' else 'OFF'}\n".encode()
                        client.sendall(response[:5])
                        time.sleep(0.01)
                        client.sendall(response[5:])
                    elif line.startswith("CFG:THRESH,"):
                        key = line.split(",")[1]
                        client.sendall(f"THRESH:{key}:OK\n".encode())
        finally:
            client.close()

    def close(self):
        self.running = False
        self.http.shutdown()
        self.http.server_close()
        self.tcp.close()


class GatewayIntegrationTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.temp = tempfile.TemporaryDirectory()
        root = Path(cls.temp.name)
        gateway.GATEWAY_CONFIG_PATH = root / "gateway.json"
        gateway.THRESHOLDS_PATH = root / "thresholds.json"
        gateway.AI_CONFIG_PATH = root / "ai.json"
        cls.mock = MockEsp()
        cls.link = gateway.Esp32Link()
        gateway.link = cls.link
        cls.server = ThreadingHTTPServer(("127.0.0.1", 0), gateway.Handler)
        cls.server.daemon_threads = True
        cls.base_url = f"http://127.0.0.1:{cls.server.server_address[1]}"
        threading.Thread(target=cls.server.serve_forever, daemon=True).start()

    @classmethod
    def tearDownClass(cls):
        cls.link.running = False
        cls.link.disconnect(permanent=False, silent=True)
        cls.server.shutdown()
        cls.server.server_close()
        cls.mock.close()
        cls.temp.cleanup()

    def post(self, path, body, expected_status=200):
        request = urllib.request.Request(
            self.base_url + path,
            data=json.dumps(body).encode(),
            headers={"Content-Type": "application/json"},
            method="POST",
        )
        try:
            with urllib.request.urlopen(request, timeout=15) as response:
                status = response.status
                value = json.loads(response.read())
        except urllib.error.HTTPError as error:
            status = error.code
            value = json.loads(error.read())
        self.assertEqual(expected_status, status, value)
        return value

    def test_end_to_end_control_thresholds_and_ai(self):
        connected = self.post("/api/connect", {
            "ip": "127.0.0.1", "tcpPort": self.mock.tcp_port, "httpPort": self.mock.http_port,
        })
        self.assertTrue(connected["connected"])
        deadline = time.time() + 10
        while time.time() < deadline:
            if sum(command.startswith("CFG:THRESH,") for command in self.mock.commands) >= 7:
                break
            time.sleep(0.05)

        controlled = self.post("/api/device", {"id": 1, "state": True})
        self.assertTrue(controlled["ok"])
        self.assertEqual(1, controlled["devices"]["1"])

        thresholds = self.post("/api/thresholds", {"thresholds": gateway.load_thresholds()})
        self.assertEqual(7, thresholds["sent"])
        self.assertEqual([], thresholds["failed"])

        self.post("/api/ai/config", {
            "requestMode": "manual", "controlMode": "ai_request", "aiTransport": "esp32",
        })
        ai = self.post("/api/ai/analyze", {"question": "check", "source": "voice"})
        self.assertEqual("analysis ok DEVICE1=ON", ai["reply"])
        self.assertEqual("assistant", ai["entry"]["role"])
        self.assertEqual(1, len(ai["pendingCommands"]))

        failed = self.post("/api/ai/analyze", {"question": "fail", "source": "voice"}, 502)
        self.assertEqual("error", failed["entry"]["role"])
        self.assertIn("mock failure", failed["entry"]["text"])

        state = json.loads(urllib.request.urlopen(self.base_url + "/api/state").read())
        self.assertTrue(any(item["role"] == "assistant" for item in state["aiHistory"]))
        self.assertTrue(any(item["role"] == "error" for item in state["aiHistory"]))


if __name__ == "__main__":
    unittest.main()
