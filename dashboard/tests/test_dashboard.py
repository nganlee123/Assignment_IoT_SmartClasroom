"""Run: python -m unittest discover -s dashboard/tests -p "test_*.py" -v."""
import copy
import importlib.util
import io
import json
from pathlib import Path
import sys
import tempfile
import threading
import unittest
from unittest.mock import patch
from concurrent.futures import ThreadPoolExecutor
from urllib.error import HTTPError
from urllib.parse import parse_qs, urlsplit
from urllib.request import Request, urlopen

ROOT = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location("smartclass_server", ROOT / "server.py")
server = importlib.util.module_from_spec(spec)
spec.loader.exec_module(server)
DEVICE = "12345678-1234-1234-1234-123456789abc"
HOST = "https://app.coreiot.io"
NOW = 1700000000000
IDENTITY = {"host": HOST, "deviceId": DEVICE, "name": "Phòng A101"}
VALUES = {"temperature": 31, "humidity": 65, "light_pct": 40, "distance": 123,
          "temp_level": "warning", "hum_level": "ok", "light_level": "ok",
          "room": "active", "env": "attention", "ai": "no-model", "node_online": True}


def series(values=None, ts=NOW):
    return {k: [{"ts": ts, "value": str(v).lower() if isinstance(v, bool) else str(v)}]
            for k, v in (VALUES if values is None else values).items()}


class FakeCloud:
    def __init__(self, config_fail=False, history_fail=False, latest_fail=False):
        self.config_fail = config_fail
        self.history_fail = history_fail
        self.latest_fail = latest_fail
        self.calls = []

    def __call__(self, url, method="GET", headers=None, data=None):
        self.calls.append((url, method, headers, data))
        parsed = urlsplit(url)
        query = parse_qs(parsed.query)
        if parsed.path == "/api/auth/login":
            return 200, {"token": "private-jwt", "refreshToken": "private-refresh"}
        if parsed.path == "/api/device/" + DEVICE:
            return 200, {"id": {"id": DEVICE}, "name": "gw01", "label": "Phòng A101"}
        if "/values/attributes/" in parsed.path:
            if self.config_fail:
                return 403, None
            return 200, [{"key": "t_warning", "value": 30 if "CLIENT_SCOPE" in parsed.path else 32,
                          "lastUpdateTs": NOW}]
        if "/values/timeseries" in parsed.path:
            if "startTs" in query:
                if self.history_fail:
                    return 500, None
                key = query["keys"][0]
                return 200, {key: series(ts=NOW-10000)[key] + series()[key]}
            return (401, None) if self.latest_fail else (200, series())
        raise AssertionError("Unexpected upstream URL " + url)


class DashboardTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory(prefix="smartclass-python-")
        self.addCleanup(self.temp.cleanup)

    def monitor(self, cloud=None):
        return server.Monitor(self.temp.name, transport=cloud or FakeCloud(), now=lambda: NOW)

    def test_freshness_and_missing_sensor(self):
        data = series()
        self.assertEqual(server.current(data, NOW)["values"]["temperature"], "31")
        data["light_pct"][0]["ts"] -= 10000
        self.assertIsNone(server.current(data, NOW)["values"]["light_pct"])
        self.assertIsNone(server.current(data, NOW + 45001)["values"]["temperature"])
        data["node_online"][0]["value"] = "false"
        self.assertFalse(server.current(data, NOW)["node_online"])
        self.assertIsNone(server.current(data, NOW)["values"]["temperature"])
        data["node_online"][0]["ts"] = NOW + 6000
        self.assertFalse(server.current(data, NOW)["fresh"])

    def test_invalid_numbers_do_not_become_zero(self):
        for value in (None, "", " ", True, {}, [], "nan", "Infinity", float("nan")):
            self.assertIsNone(server.number(value))
        self.assertEqual(server.number(-1), -1)
        self.assertEqual(server.number(0), 0)

    def test_configuration_acknowledgement(self):
        rows = server.config_rows({"t_warning": {"value": 30, "ts": 1}, "auto_mode": {"value": True, "ts": 1}},
                                  {"t_warning": {"value": 32, "ts": 2}, "auto_mode": {"value": "true", "ts": 2},
                                   "t_danger": {"value": 35, "ts": 2}})
        by_key = {r["key"]: r for r in rows}
        self.assertEqual(by_key["t_warning"]["state"], "pending")
        self.assertEqual(by_key["t_danger"]["state"], "unknown")
        self.assertEqual(by_key["auto_mode"]["state"], "synced")

    def test_detection_and_recovery_deduplicate(self):
        db = {"events": [], "devices": {}}
        data = series(ts=NOW-10000)
        second = series({**VALUES, "temp_level": "normal"})
        for key in second:
            data[key].extend(second[key])
        server.detect(data, IDENTITY, db)
        changed = next(e for e in db["events"] if e["type"] == "temp_level" and e["from"] == "warning")
        self.assertEqual(changed["to"], "normal")
        self.assertEqual(changed["ts"], NOW)
        self.assertEqual(changed["deviceId"], DEVICE)
        count = len(db["events"])
        server.detect(data, IDENTITY, db)
        self.assertEqual(len(db["events"]), count)
        self.assertTrue(any(e["from"] is None for e in db["events"]))

    def test_offline_has_no_stale_values_and_gap_resets_baseline(self):
        db = {"events": [], "devices": {}}
        server.detect(series(ts=NOW-10000), IDENTITY, db)
        server.detect(series({"node_online": False, "env": "unknown"}), IDENTITY, db)
        event = next(e for e in db["events"] if e["type"] == "node_online" and e["to"] == "offline")
        self.assertEqual(event["from"], "online")
        self.assertTrue(all(v is None for v in event["values"].values()))
        server.detect(series({**VALUES, "temp_level": "normal"}, NOW+60000), IDENTITY, db)
        self.assertTrue(any(e["ts"] == NOW+60000 and e["type"] == "temp_level" and e["from"] is None for e in db["events"]))

    def test_device_and_host_namespaces(self):
        db = {"events": [], "devices": {}}
        server.detect(series(), IDENTITY, db)
        count = len(db["events"])
        server.detect(series(), {**IDENTITY, "deviceId": DEVICE.replace("12345678", "87654321")}, db)
        server.detect(series(), {**IDENTITY, "host": "https://other.example"}, db)
        self.assertEqual(len(db["events"]), count*3)

    def test_persistence_reload_and_no_secrets(self):
        monitor = self.monitor()
        view = monitor.connect({"host": HOST, "deviceId": DEVICE, "username": "user@example.com", "password": "private-password"})
        self.assertEqual(view["identity"]["name"], "Phòng A101")
        self.assertTrue(view["current"]["fresh"])
        raw = (Path(self.temp.name) / "events.json").read_text(encoding="utf-8")
        self.assertNotIn("private-", raw)
        self.assertNotIn("private-", json.dumps(view))
        second = self.monitor()
        second.load()
        second.connect({"host": HOST, "deviceId": DEVICE, "token": "another-token"})
        self.assertEqual(len(second.snapshot()["events"]), len(view["events"]))

    def test_history_and_config_failures_do_not_hide_live_data(self):
        monitor = self.monitor(FakeCloud(history_fail=True, config_fail=True))
        view = monitor.connect({"host": HOST, "deviceId": DEVICE, "token": "jwt"})
        self.assertEqual(view["current"]["values"]["temperature"], "31")
        self.assertTrue(view["historyError"])
        self.assertTrue(view["configError"])
        self.assertIsNone(view["configuration"])
        self.assertEqual(monitor.db["devices"], {})

    def test_latest_error_is_visible(self):
        monitor = self.monitor(FakeCloud(latest_fail=True))
        view = monitor.connect({"host": HOST, "deviceId": DEVICE, "token": "jwt"})
        self.assertIn("JWT", view["error"])
        self.assertIsNone(view["current"])

    def test_disk_failure_does_not_advance_cursor(self):
        monitor = self.monitor()
        persist = monitor.persist
        def fail(db):
            raise OSError("disk full")
        monitor.persist = fail
        view = monitor.connect({"host": HOST, "deviceId": DEVICE, "token": "jwt"})
        self.assertIn("Không lưu được", view["historyError"])
        self.assertEqual(monitor.db["events"], [])
        monitor.persist = persist
        monitor.sync()
        count = len(monitor.db["events"])
        self.assertGreater(count, 0)
        monitor.sync()
        self.assertEqual(len(monitor.db["events"]), count)

    def test_per_key_history_pagination(self):
        calls = []
        def transport(url, **kwargs):
            query = parse_qs(urlsplit(url).query)
            calls.append(query)
            key, start = query["keys"][0], int(query["startTs"][0])
            if key != "temperature":
                return 200, {}
            rows = [{"ts": ts, "value": "25"} for ts in range(1000)] if start == 0 else [{"ts": 1000, "value": "26"}]
            return 200, {"temperature": rows}
        monitor = self.monitor(transport)
        data = monitor.history({**IDENTITY, "token": "jwt"}, 0, 2000)
        self.assertEqual(len(data["temperature"]), 1001)
        self.assertTrue(all(c["agg"] == ["NONE"] and c["orderBy"] == ["ASC"] for c in calls))
        self.assertTrue(any(c["startTs"] == ["1000"] for c in calls))

    def test_refresh_and_parallel_requests(self):
        refreshed = []
        def transport(url, headers=None, **kwargs):
            if url.endswith("/api/auth/token"):
                refreshed.append(True)
                return 200, {"token": "new", "refreshToken": "refresh-new"}
            return (200, {"ok": True}) if headers.get("X-Authorization") == "Bearer new" else (401, None)
        monitor = self.monitor(transport)
        connection = {"host": HOST, "token": "old", "refreshToken": "refresh-old"}
        with ThreadPoolExecutor(max_workers=2) as pool:
            list(pool.map(lambda route: monitor.remote(connection, route), ["/a", "/b"]))
        self.assertEqual(len(refreshed), 1)
        self.assertEqual(connection["token"], "new")

    def test_corrupt_history_is_not_overwritten(self):
        file = Path(self.temp.name) / "events.json"
        file.write_text("broken", encoding="utf-8")
        with self.assertRaisesRegex(ValueError, "Không đọc được"):
            self.monitor().load()
        self.assertEqual(file.read_text(encoding="utf-8"), "broken")

    def test_connection_validation(self):
        for host in ("http://app.coreiot.io", "https://user:pass@app.coreiot.io", "https://app.coreiot.io/path"):
            with self.assertRaises(ValueError):
                server.validate_connection({"host": host, "deviceId": DEVICE})
        with self.assertRaises(ValueError):
            server.validate_connection({"host": HOST, "deviceId": "not-an-id"})
        self.assertEqual(server.validate_connection({"host": HOST, "deviceId": DEVICE})["host"], HOST)

    def test_config_file_and_validation(self):
        config_path = Path(self.temp.name) / "config.json"
        config_path.write_text(json.dumps({**IDENTITY, "username": "u@example.com"}), encoding="utf-8")
        with self.assertRaises(ValueError):
            server.load_config(config_path)  # Extra "name" key must not be accepted.
        config = {"host": HOST, "deviceId": DEVICE, "username": "u@example.com"}
        config_path.write_text(json.dumps(config), encoding="utf-8-sig")
        self.assertEqual(server.load_config(config_path), config)
        config_path.write_text(json.dumps({"host": HOST, "deviceId": DEVICE}), encoding="utf-8")
        with self.assertRaisesRegex(ValueError, "username"):
            server.load_config(config_path)
        config_path.write_text(json.dumps({**config, "password": "do-not-store"}), encoding="utf-8")
        with self.assertRaisesRegex(ValueError, "không lưu mật khẩu"):
            server.load_config(config_path)
        config_path.write_text(json.dumps({**config, "deviceId": ""}), encoding="utf-8")
        with self.assertRaisesRegex(ValueError, "Điền host"):
            server.load_config(config_path)
        config_path.write_text("{bad json", encoding="utf-8")
        with self.assertRaisesRegex(ValueError, "JSON"):
            server.load_config(config_path)
        with self.assertRaisesRegex(ValueError, "Chưa có file"):
            server.load_config(config_path.with_name("missing.json"))

    def test_terminal_login_and_secret_is_not_sent_to_browser_or_disk(self):
        monitor = self.monitor()
        messages, prompts = [], []
        def prompt(text):
            prompts.append(text)
            return "private-terminal-password"
        config = {"host": HOST, "deviceId": DEVICE, "username": "u@example.com"}
        snapshot = server.connect_from_terminal(monitor, config, prompt=prompt, emit=messages.append)
        self.assertEqual(len(prompts), 1)
        self.assertTrue(snapshot["connected"])
        raw = json.dumps(snapshot) + "\n".join(messages)
        raw += (Path(self.temp.name) / "events.json").read_text(encoding="utf-8")
        self.assertNotIn("private-", raw)
        self.assertNotIn("password", config)
        self.assertNotIn("token", config)
        self.assertNotIn("password", monitor.connection)
        self.assertIn("refreshToken", monitor.connection)
        self.assertEqual(monitor.connection["token"], "private-jwt")
        self.assertTrue(any(url.endswith('/api/auth/login') for url, *_ in monitor.transport.calls))

    def test_terminal_empty_password_echo_fallback_and_auth_failure(self):
        config = {"host": HOST, "deviceId": DEVICE, "username": "u@example.com"}
        with self.assertRaisesRegex(ValueError, "không được để trống"):
            server.connect_from_terminal(self.monitor(), config, prompt=lambda _: "", emit=lambda _: None)
        def echoing_prompt(_):
            server.warnings.warn("Would echo", server.getpass.GetPassWarning)
        with self.assertRaisesRegex(ValueError, "terminal tương tác"):
            server.connect_from_terminal(self.monitor(), config, prompt=echoing_prompt, emit=lambda _: None)
        monitor = self.monitor(lambda *args, **kwargs: (401, None))
        with self.assertRaisesRegex(ValueError, "mật khẩu"):
            server.connect_from_terminal(monitor, config, prompt=lambda _: "header.payload.signature", emit=lambda _: None)
        self.assertIsNone(monitor.connection)

    def test_jwt_copy_formats_and_invalid_inputs(self):
        token = "header.payload.signature"
        for copied in (token, "Bearer " + token, '"' + token + '"', "X-Authorization: Bearer " + token):
            self.assertEqual(server.normalize_jwt(copied), token)
        for copied in ("device-token", '{"token":"' + token + '"}', "header.payload.signature extra"):
            with self.assertRaisesRegex(ValueError, "sai định dạng"):
                server.normalize_jwt(copied)

    def test_upstream_400_identifies_endpoint_and_redacts_secrets(self):
        secret = "private-header.private-payload.private-signature"
        monitor = self.monitor(lambda *args, **kwargs: (400, {"message": "Invalid parameter. Token: " + secret}))
        with self.assertRaises(ValueError) as failure:
            monitor.remote({"host": HOST, "token": secret}, "/api/device/" + DEVICE)
        message = str(failure.exception)
        self.assertIn("GET /api/device/", message)
        self.assertIn("Invalid parameter", message)
        self.assertNotIn(secret, message)

    def test_http_error_json_is_preserved_without_dumping_token_fields(self):
        payload = json.dumps({"message": "Invalid device id", "token": "must-not-return", "errorCode": 31}).encode()
        error = HTTPError(HOST + "/api/device/x", 400, "Bad Request", {}, io.BytesIO(payload))
        with patch.object(server, "build_opener") as opener:
            opener.return_value.open.side_effect = error
            status, detail = server.http_json(HOST + "/api/device/x")
        self.assertEqual(status, 400)
        self.assertEqual(detail["message"], "Invalid device id")
        self.assertNotIn("token", detail)
        error = HTTPError(HOST + "/api/device/x", 400, "Bad Request", {}, io.BytesIO(b"<html>private</html>"))
        with patch.object(server, "build_opener") as opener:
            opener.return_value.open.side_effect = error
            self.assertEqual(server.http_json(HOST + "/api/device/x"), (400, None))

    def test_expired_session_requires_terminal_login(self):
        calls = []
        def expired(url, **kwargs):
            calls.append(url)
            return 401, None
        monitor = self.monitor(expired)
        with self.assertRaisesRegex(ValueError, "nhập mật khẩu"):
            monitor.remote({"host": HOST, "token": "expired-jwt"}, "/api/device/" + DEVICE)
        self.assertEqual(len(calls), 1)

    def test_real_python_http_routes_and_frontend_contract(self):
        monitor = self.monitor()
        monitor.connect({"host": HOST, "deviceId": DEVICE, "username": "u@example.com", "password": "secret-password"})
        app = server.DashboardServer(("127.0.0.1", 0), monitor)
        thread = threading.Thread(target=app.serve_forever, daemon=True)
        thread.start()
        self.addCleanup(app.server_close)
        self.addCleanup(app.shutdown)
        base = f"http://127.0.0.1:{app.server_port}"
        def request(route, body=None, headers=None):
            encoded = json.dumps(body).encode() if body is not None else None
            return urlopen(Request(base+route, data=encoded, headers={"Content-Type": "application/json", **(headers or {})}), timeout=15)
        with request("/") as response:
            html = response.read().decode()
            self.assertIn('id="gateway-name"', html)
            self.assertIn('id="csv"', html)
            for removed in ('id="connect-form"', 'id="password"', 'id="username"', 'id="token"', 'id="disconnect"'):
                self.assertNotIn(removed, html)
        with request("/app.js") as response:
            source = response.read().decode()
            self.assertIn("python dashboard/server.py", source)
            self.assertNotIn("localStorage", source)
            self.assertNotIn("/api/connect", source)
            self.assertNotIn("/api/disconnect", source)
            import re
            for element in re.findall(r"\$\('([^']+)'\)", source):
                self.assertIn(f'id="{element}"', html)
        with self.assertRaises(HTTPError) as denied:
            request("/api/snapshot", headers={"Origin": "https://evil.example"})
        self.assertEqual(denied.exception.code, 403)
        with request("/api/snapshot") as response:
            raw = response.read().decode()
            self.assertNotIn("private-", raw)
            self.assertNotIn("secret-password", raw)
            self.assertTrue(json.loads(raw)["connected"])
            self.assertIsNone(response.headers.get("Set-Cookie"))
        for route in ("/.data/events.json", "/server.py", "/README.md", "/config.json", "/config.example.json"):
            with self.assertRaises(HTTPError) as denied:
                request(route)
            self.assertEqual(denied.exception.code, 404)
        for route in ("/api/connect", "/api/disconnect"):
            with self.assertRaises(HTTPError) as denied:
                request(route, {"password": "not-used"})
            self.assertEqual(denied.exception.code, 405)
            self.assertTrue(monitor.snapshot()["connected"])
        for route in ("/api/connect", "/api/disconnect"):
            with self.assertRaises(HTTPError) as denied:
                request(route)
            self.assertEqual(denied.exception.code, 404)


if __name__ == "__main__":
    unittest.main()

