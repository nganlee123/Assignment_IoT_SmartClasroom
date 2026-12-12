"""SmartClass N06 server. Python 3.10+, standard library only."""
from __future__ import annotations

import argparse
import copy
import getpass
import json
import math
import os
from pathlib import Path
import re
import sys
import threading
import time
import warnings
from concurrent.futures import ThreadPoolExecutor
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from urllib.error import HTTPError, URLError
from urllib.parse import urlencode, urlsplit
from urllib.request import Request, build_opener, HTTPRedirectHandler

ROOT = Path(__file__).resolve().parent
KEYS = ["temperature", "humidity", "light_pct", "distance", "temp_level",
        "hum_level", "light_level", "room", "env", "ai", "node_online"]
CONFIG_KEYS = ["t_cold", "t_caution", "t_warning", "t_danger", "h_dry",
               "h_humid", "h_danger", "light_low_pct", "light_high_pct",
               "light_dark_adc", "light_bright_adc", "dist_base_cm",
               "dist_margin_cm", "dist_fixed_cm", "idle_min",
               "alerts_enabled", "auto_mode"]
STATE_KEYS = ["temp_level", "hum_level", "light_level", "room", "env", "ai", "node_online"]
FRESH_MS = 45_000
DAY = 86_400_000


def number(value):
    if isinstance(value, bool) or not isinstance(value, (str, int, float)):
        return None
    try:
        result = float(value)
        return result if math.isfinite(result) else None
    except (ValueError, OverflowError):
        return None


def boolean(value):
    if value is True or value in (1, "1", "true"):
        return True
    if value is False or value in (0, "0", "false"):
        return False
    return None


def latest(data, key):
    rows = data.get(key, [])
    return max((p for p in rows if isinstance(p, dict) and number(p.get("ts")) is not None),
               key=lambda p: float(p["ts"]), default=None) if isinstance(rows, list) else None


def current(data, now=None):
    now = time.time() * 1000 if now is None else now
    node = latest(data, "node_online")
    ts = number(node.get("ts")) if node else None
    fresh = ts is not None and ts <= now + 5000 and now - ts <= FRESH_MS
    online = boolean(node.get("value")) if fresh else None
    values = {}
    for key in KEYS:
        point = latest(data, key)
        same_frame = point is not None and ts is not None and abs(float(point["ts"]) - ts) <= 1000
        values[key] = point.get("value") if fresh and same_frame and (online is True or key == "node_online") else None
    return {"ts": ts, "fresh": fresh, "node_online": online, "values": values}


def attr_map(rows):
    if not isinstance(rows, list):
        raise ValueError("API attributes trả về sai định dạng.")
    return {r["key"]: {"value": r.get("value"), "ts": number(r.get("lastUpdateTs"))}
            for r in rows if isinstance(r, dict) and r.get("key") in CONFIG_KEYS}


def equivalent(a, b):
    x, y = number(a), number(b)
    if x is not None and y is not None:
        return x == y
    ba, bb = boolean(a), boolean(b)
    if ba is not None and bb is not None:
        return ba == bb
    return type(a) is type(b) and a == b


def config_rows(client, shared):
    rows = []
    for key in CONFIG_KEYS:
        effective, desired = client.get(key), shared.get(key)
        state = ("unknown" if effective is None else "reported" if desired is None else
                 "synced" if equivalent(effective["value"], desired["value"]) else "pending")
        rows.append({"key": key, "effective": effective, "desired": desired, "state": state})
    return rows


def points(data):
    frames = {}
    for key in KEYS:
        for point in data.get(key, []):
            ts = number(point.get("ts")) if isinstance(point, dict) else None
            if ts is not None:
                frames.setdefault(ts, {"ts": ts})[key] = point.get("value")
    return sorted(frames.values(), key=lambda frame: frame["ts"])


def detect(data, identity, db):
    device_key = identity["host"] + "|" + identity["deviceId"]
    cursor = db["devices"].get(device_key, {"lastTs": 0, "states": {}})
    known = {e["id"] for e in db["events"]}
    for frame in points(data):
        if frame["ts"] <= cursor["lastTs"]:
            continue
        if cursor["lastTs"] and frame["ts"] - cursor["lastTs"] > FRESH_MS:
            cursor["states"] = {}
        online = boolean(frame.get("node_online"))
        for key in STATE_KEYS:
            if key not in frame or (key != "node_online" and online is not True):
                continue
            if key == "node_online" and online is None:
                continue
            value = ("online" if online else "offline") if key == "node_online" and online is not None else frame[key]
            if value is None:
                continue
            before = cursor["states"].get(key)
            if before != value:
                event_id = device_key + "|" + str(int(frame["ts"])) + "|" + key
                if event_id not in known:
                    db["events"].append({
                        "id": event_id, "host": identity["host"], "deviceId": identity["deviceId"],
                        "gateway": identity["name"], "ts": frame["ts"], "type": key,
                        "from": before, "to": value, "origin": "dashboard-detect",
                        "values": {k: number(frame.get(k)) if online is True else None
                                   for k in ("temperature", "humidity", "light_pct", "distance")}
                    })
                    known.add(event_id)
            cursor["states"][key] = value
        if online is not True:
            cursor["states"] = {k: v for k, v in cursor["states"].items() if k == "node_online"}
        cursor["lastTs"] = frame["ts"]
    db["devices"][device_key] = cursor
    db["events"] = sorted(db["events"], key=lambda e: e["ts"], reverse=True)[:10_000]


class NoRedirect(HTTPRedirectHandler):
    def redirect_request(self, req, fp, code, msg, headers, newurl):
        return None  # Never forward credentials to a redirected host.


def http_json(url, method="GET", headers=None, data=None):
    encoded = None if data is None else json.dumps(data, allow_nan=False).encode("utf-8")
    request = Request(url, data=encoded, headers=headers or {}, method=method)
    try:
        with build_opener(NoRedirect).open(request, timeout=12) as response:
            return response.status, json.load(response)
    except HTTPError as error:
        # Read only a bounded JSON error, not an HTML page or a full response dump.
        try:
            payload = json.loads(error.read(16384).decode("utf-8"))
            detail = {key: payload[key] for key in ("message", "error", "error_description", "errorCode")
                      if key in payload and isinstance(payload[key], (str, int))} if isinstance(payload, dict) else None
        except (ValueError, UnicodeError, OSError):
            detail = None
        finally:
            error.close()
        return error.code, detail
    except (URLError, TimeoutError, OSError):
        raise ValueError("Không kết nối được CoreIOT. Kiểm tra Internet, URL và chứng chỉ HTTPS.") from None
    except (ValueError, UnicodeError):
        raise ValueError("CoreIOT không trả JSON hợp lệ. Kiểm tra URL server/API.") from None


def validate_connection(data):
    if not isinstance(data, dict):
        raise ValueError("Thông tin kết nối phải là JSON object.")
    host = urlsplit(str(data.get("host", "")))
    if (host.scheme != "https" or not host.hostname or host.username or host.password or
            host.path not in ("", "/") or host.query or host.fragment):
        raise ValueError("CoreIOT URL phải là HTTPS, ví dụ https://app.coreiot.io.")
    device_id = str(data.get("deviceId", "")).lower()
    if not re.fullmatch(r"[0-9a-f]{8}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{12}", device_id):
        raise ValueError("Device ID phải là UUID của thiết bị trên CoreIOT.")
    return {"host": "https://" + host.netloc.lower(), "deviceId": device_id}


def upstream_error(status, result, method, route, connection, request_data=None):
    """Report the failing API without leaking JWT/password echoed by an upstream."""
    message = ""
    if isinstance(result, dict):
        message = next((result[k] for k in ("message", "error_description", "error")
                        if isinstance(result.get(k), str) and result[k].strip()), "")
    secrets_to_hide = [connection.get("token"), connection.get("refreshToken")]
    if isinstance(request_data, dict):
        secrets_to_hide.extend(request_data.get(key) for key in ("password", "token", "refreshToken"))
    for secret in secrets_to_hide:
        if isinstance(secret, str) and secret:
            message = message.replace(secret, "[đã ẩn]")
    message = re.sub(r"(?i)bearer\s+[^\s,;\"']+", "Bearer [đã ẩn]", message)
    message = re.sub(r"[A-Za-z0-9_-]{8,}\.[A-Za-z0-9_-]{8,}\.[A-Za-z0-9_-]{8,}", "[JWT đã ẩn]", message)
    message = " ".join(re.sub(r"[\x00-\x1f\x7f]", " ", message).split())[:500]
    endpoint = urlsplit(route).path  # Query parameters are not needed for startup diagnostics.
    detail = message or "CoreIOT không cung cấp mô tả lỗi JSON."
    return f"CoreIOT trả HTTP {status} tại {method} {endpoint}. Chi tiết: {detail}"


def load_config(filename):
    """Read connection settings only; never accept credentials in this file."""
    filename = Path(filename)
    try:
        data = json.loads(filename.read_text(encoding="utf-8-sig"))
    except FileNotFoundError:
        raise ValueError("Chưa có file cấu hình. Sao chép dashboard/config.example.json thành dashboard/config.json và điền thông tin.") from None
    except (OSError, ValueError, UnicodeError):
        raise ValueError("Không đọc được file cấu hình JSON. Kiểm tra đường dẫn và cú pháp file.") from None
    if not isinstance(data, dict) or set(data) - {"host", "deviceId", "username"}:
        raise ValueError("File cấu hình chỉ chứa host, deviceId, username; không lưu mật khẩu hoặc token.")
    if not all(isinstance(data.get(key), str) and data[key].strip() for key in ("host", "deviceId", "username")):
        raise ValueError("Điền host, deviceId (UUID thiết bị) và username (tài khoản CoreIOT) trong file cấu hình trước khi chạy.")
    config = {key: data[key].strip() for key in ("host", "deviceId", "username")}
    config.update(validate_connection(config))
    return config


def normalize_jwt(value):
    value = value.strip()
    if len(value) >= 2 and value[0] == value[-1] and value[0] in ("'", '"'):
        value = value[1:-1].strip()
    value = re.sub(r"^(?:X-Authorization|Authorization)\s*:\s*", "", value, flags=re.I)
    value = re.sub(r"^Bearer\s+", "", value, flags=re.I).strip()
    if not value:
        raise ValueError("JWT không được để trống.")
    if not re.fullmatch(r"[A-Za-z0-9_-]+\.[A-Za-z0-9_-]+\.[A-Za-z0-9_-]+", value):
        raise ValueError("JWT sai định dạng: cần ba phần ngăn bởi dấu chấm. Chỉ dán JWT người dùng, không dán JSON/cURL hoặc device access token.")
    return value


def connect_from_terminal(monitor, config, prompt=None, emit=print):
    emit("Dang dang nhap CoreIOT. Mat khau chi nhap tai terminal, khong luu vao file.")
    with warnings.catch_warnings():
        # Refuse getpass's echoing fallback if no secure terminal is available.
        warnings.simplefilter("error", getpass.GetPassWarning)
        try:
            password = (prompt or getpass.getpass)("Mat khau CoreIOT (an ky tu): ")
        except (EOFError, getpass.GetPassWarning):
            raise ValueError("Hãy chạy Python trong terminal tương tác để nhập mật khẩu ẩn ký tự.") from None
    if not password:
        raise ValueError("Mật khẩu không được để trống.")
    try:
        snapshot = monitor.connect({"host": config["host"], "deviceId": config["deviceId"], "username": config["username"], "password": password})
    finally:
        password = None
    emit("Da xac thuc CoreIOT; dashboard se tu dong cap nhat du lieu.")
    return snapshot


class Monitor:
    def __init__(self, directory=None, transport=None, now=None):
        self.directory = Path(directory) if directory is not None else ROOT / ".data"
        self.transport = transport or http_json
        self.now = now or (lambda: int(time.time() * 1000))
        self.db = {"events": [], "devices": {}}
        self.connection = self.view = self.error = None
        self.lock = threading.RLock()
        self.operation_lock = threading.RLock()
        self.refresh_lock = threading.Lock()
        self.version = 0

    def load(self):
        try:
            db = json.loads((self.directory / "events.json").read_text(encoding="utf-8"))
            if not isinstance(db, dict) or not isinstance(db.get("events"), list) or not isinstance(db.get("devices"), dict):
                raise ValueError("invalid")
            self.db = db
        except FileNotFoundError:
            pass
        except (ValueError, OSError, UnicodeError):
            raise ValueError("Không đọc được .data/events.json. Hãy giữ bản sao và kiểm tra file trước khi chạy.") from None

    def persist(self, db):
        self.directory.mkdir(parents=True, exist_ok=True)
        temporary = self.directory / "events.tmp"
        with temporary.open("w", encoding="utf-8") as output:
            json.dump(db, output, ensure_ascii=False, allow_nan=False)
            output.flush()
            os.fsync(output.fileno())
        os.replace(temporary, self.directory / "events.json")

    def remote(self, connection, route, method="GET", data=None, can_refresh=True):
        token = connection.get("token")
        headers = {"Content-Type": "application/json"}
        if token:
            headers["X-Authorization"] = "Bearer " + token
        status, result = self.transport(connection["host"] + route, method=method, headers=headers, data=data)
        if status == 401:
            if can_refresh and connection.get("refreshToken"):
                with self.refresh_lock:
                    if connection.get("token") == token:
                        auth = self.remote({"host": connection["host"]}, "/api/auth/token", "POST",
                                           {"refreshToken": connection["refreshToken"]}, False)
                        if not isinstance(auth, dict) or not auth.get("token"):
                            raise ValueError("Không làm mới được phiên CoreIOT.")
                        connection["token"] = auth["token"]
                        connection["refreshToken"] = auth.get("refreshToken", connection["refreshToken"])
                return self.remote(connection, route, method, data, False)
            if route == "/api/auth/login":
                raise ValueError("Tài khoản hoặc mật khẩu CoreIOT không hợp lệ. Kiểm tra username trong file cấu hình và chạy lại Python.")
            raise ValueError("Phiên CoreIOT/JWT hết hạn hoặc không hợp lệ. Khởi động lại Python và nhập mật khẩu tại terminal.")
        if status == 403:
            raise ValueError("Tài khoản không có quyền đọc thiết bị này.")
        if not 200 <= status < 300:
            raise ValueError(upstream_error(status, result, method, route, connection, data))
        return result

    def connect(self, data):
        with self.operation_lock:
            connection = validate_connection(data)
            connection["token"] = re.sub(r"^Bearer\s+", "", str(data.get("token", "")), flags=re.I).strip()
            if not connection["token"]:
                if not data.get("username") or not data.get("password"):
                    raise ValueError("Nhập tài khoản/mật khẩu CoreIOT hoặc JWT người dùng.")
                auth = self.remote(connection, "/api/auth/login", "POST",
                                   {"username": data["username"], "password": data["password"]})
                if not isinstance(auth, dict) or not auth.get("token"):
                    raise ValueError("API đăng nhập không trả token.")
                connection.update(token=auth["token"], refreshToken=auth.get("refreshToken"))
            device = self.remote(connection, "/api/device/" + connection["deviceId"])
            if not isinstance(device, dict) or device.get("id", {}).get("id") != connection["deviceId"]:
                raise ValueError("Thông tin thiết bị không khớp Device ID.")
            connection["name"] = device.get("label") or device.get("name") or connection["deviceId"]
            with self.lock:
                self.version += 1
                self.connection, self.view, self.error = connection, None, None
            self.sync()
            return self.snapshot()

    def history(self, connection, start, end):
        def read_key(key):
            rows, from_ts = [], int(start)
            for _ in range(24):
                query = urlencode({"keys": key, "startTs": from_ts, "endTs": int(end),
                                   "limit": 1000, "agg": "NONE", "orderBy": "ASC"})
                data = self.remote(connection, "/api/plugins/telemetry/DEVICE/" +
                                   connection["deviceId"] + "/values/timeseries?" + query)
                if not isinstance(data, dict):
                    raise ValueError("API lịch sử trả về sai định dạng.")
                batch = data.get(key, [])
                if not isinstance(batch, list) or any(not isinstance(p, dict) or number(p.get("ts")) is None for p in batch):
                    raise ValueError("Mẫu lịch sử không hợp lệ.")
                rows.extend(batch)
                if len(batch) < 1000:
                    return rows
                next_ts = int(max(float(p["ts"]) for p in batch)) + 1
                if next_ts <= from_ts:
                    raise ValueError("API lịch sử không hỗ trợ phân trang ASC.")
                from_ts = next_ts
                if from_ts > end:
                    return rows
            raise ValueError("Lịch sử vượt giới hạn 24.000 mẫu/khóa; chưa đánh dấu đồng bộ hoàn tất.")
        with ThreadPoolExecutor(max_workers=6) as pool:
            return dict(zip(KEYS, pool.map(read_key, KEYS)))

    def sync(self):
        with self.operation_lock:
            with self.lock:
                if self.connection is None:
                    return
                connection, version, now = self.connection, self.version, self.now()
                previous = copy.deepcopy(self.view)
            base = "/api/plugins/telemetry/DEVICE/" + connection["deviceId"]
            try:
                with ThreadPoolExecutor(max_workers=3) as pool:
                    live_future = pool.submit(self.remote, connection, base + "/values/timeseries?keys=" + ",".join(KEYS))
                    client_future = pool.submit(self.remote, connection, base + "/values/attributes/CLIENT_SCOPE?keys=" + ",".join(CONFIG_KEYS))
                    shared_future = pool.submit(self.remote, connection, base + "/values/attributes/SHARED_SCOPE?keys=" + ",".join(CONFIG_KEYS))
                    live = live_future.result()
                    try:
                        rows = config_rows(attr_map(client_future.result()), attr_map(shared_future.result()))
                    except Exception:
                        rows = None
                if not isinstance(live, dict) or any(k in live and not isinstance(live[k], list) for k in KEYS):
                    raise ValueError("Telemetry trả về sai định dạng.")
                view = {"latest": live, "history": previous.get("history", {}) if previous else {},
                        "configuration": rows, "configError": None if rows is not None else
                        "Chưa đọc được cấu hình board/shared attributes. Không suy đoán cấu hình đã áp dụng.",
                        "syncAt": now, "historyError": None}
                with self.lock:
                    if version != self.version:
                        return
                    self.view, self.error = view, None
                    cursor = self.db["devices"].get(connection["host"] + "|" + connection["deviceId"], {})
                    candidate = copy.deepcopy(self.db)
                try:
                    start = max(now - DAY, (cursor.get("lastTs") or now - 3_600_000) - FRESH_MS)
                    history = self.history(connection, start, now)
                    detect(history, connection, candidate)
                    combined = {}
                    for key in KEYS:
                        by_ts = {float(p["ts"]): p for p in view["history"].get(key, []) + history.get(key, [])}
                        combined[key] = [by_ts[ts] for ts in sorted(by_ts)][-360:]
                    with self.lock:
                        if version != self.version:
                            return
                        try:
                            self.persist(candidate)
                        except OSError:
                            raise ValueError("Không lưu được nhật ký trên máy chạy dashboard.") from None
                        self.db, self.view["history"] = candidate, combined
                except Exception as error:
                    with self.lock:
                        if version == self.version and self.view is not None:
                            self.view["historyError"] = str(error)
            except Exception as error:
                with self.lock:
                    if version == self.version:
                        self.error = str(error)

    def snapshot(self):
        with self.lock:
            if self.connection is None:
                return {"connected": False}
            connection = self.connection
            result = copy.deepcopy(self.view or {})
            result.update(connected=True, identity={k: connection[k] for k in ("host", "deviceId", "name")},
                          current=current(result["latest"], self.now()) if "latest" in result else None,
                          error=self.error,
                          events=[e for e in self.db["events"] if e["deviceId"] == connection["deviceId"]
                                  and e["host"] == connection["host"]][:1000],
                          detection="Chuyển trạng thái quan sát được trong telemetry CoreIOT. Không phải toàn bộ nhật ký /events của board.")
            return copy.deepcopy(result)

    def disconnect(self):
        with self.lock:
            self.version += 1
            self.connection = self.view = self.error = None


class DashboardServer(ThreadingHTTPServer):
    daemon_threads = True
    allow_reuse_address = True

    def __init__(self, address=("127.0.0.1", 8080), monitor=None):
        self.monitor = monitor or Monitor()
        self.monitor.load()
        self.stop_event = threading.Event()
        super().__init__(address, Handler)
        self.worker = threading.Thread(target=self._monitor_loop, daemon=True)
        self.worker.start()

    def _monitor_loop(self):
        while not self.stop_event.wait(5):
            self.monitor.sync()

    def server_close(self):
        self.stop_event.set()
        super().server_close()


class Handler(BaseHTTPRequestHandler):
    server_version = "SmartClassPython"
    protocol_version = "HTTP/1.1"

    def log_message(self, fmt, *args):
        pass  # Never log credentials, cookies or upstream response bodies.

    def _send(self, status, content, content_type="application/json; charset=utf-8"):
        data = json.dumps(content, ensure_ascii=False, allow_nan=False).encode("utf-8") if content_type.startswith("application/json") else content
        self.send_response(status)
        self.send_header("Content-Type", content_type)
        self.send_header("Content-Length", str(len(data)))
        self.send_header("Cache-Control", "no-store")
        self.send_header("X-Content-Type-Options", "nosniff")
        self.send_header("Content-Security-Policy", "default-src 'self'; style-src 'self' 'unsafe-inline'; script-src 'self'; connect-src 'self'; object-src 'none'; frame-ancestors 'none'; base-uri 'self'")
        self.end_headers()
        self.wfile.write(data)

    def _handle(self):
        port = self.server.server_port
        host = self.headers.get("Host", "")
        if host not in (f"127.0.0.1:{port}", f"localhost:{port}"):
            self.close_connection = True
            self._send(403, {"error": "Host không hợp lệ."})
            return
        if self.headers.get("Origin") not in (None, "http://" + host):
            self.close_connection = True
            self._send(403, {"error": "Origin không hợp lệ."})
            return
        try:
            route = urlsplit(self.path).path
            files = {"/": "index.html", "/index.html": "index.html", "/app.js": "app.js"}
            if self.command == "GET" and route in files:
                filename = files[route]
                self._send(200, (ROOT / filename).read_bytes(),
                           "text/javascript; charset=utf-8" if filename.endswith(".js") else "text/html; charset=utf-8")
                return
            if self.command == "GET" and route == "/api/snapshot":
                self._send(200, self.server.monitor.snapshot())
            else:
                self.close_connection = True
                self._send(404, {"error": "Không có đường dẫn này."})
        except (ValueError, OSError) as error:
            self.close_connection = True
            self._send(400, {"error": str(error)})
        except Exception:
            self.close_connection = True
            self._send(500, {"error": "Không xử lý được yêu cầu. Kiểm tra dữ liệu CoreIOT và server dashboard."})

    def do_GET(self):
        self._handle()

    def do_POST(self):
        self.close_connection = True
        self._send(405, {"error": "Dashboard chỉ đọc dữ liệu. Cấu hình và đăng nhập thực hiện trong terminal."})


def main():
    for stream in (sys.stdout, sys.stderr):
        if hasattr(stream, "reconfigure"):
            stream.reconfigure(encoding="utf-8", errors="replace")
    parser = argparse.ArgumentParser(description="SmartClass N06 — Python standard library")
    parser.add_argument("--port", type=int, default=int(os.environ.get("DASHBOARD_PORT", "8080")))
    parser.add_argument("--config", type=Path, default=ROOT / "config.json", help="JSON chứa host, deviceId, username; mật khẩu nhập tại terminal")
    args = parser.parse_args()
    try:
        config = load_config(args.config)
        with DashboardServer(("127.0.0.1", args.port)) as server:
            connect_from_terminal(server.monitor, config)
            print(f"SmartClass (Python): http://127.0.0.1:{server.server_port}", flush=True)
            print("Nhan Ctrl+C de dung server.", flush=True)
            try:
                server.serve_forever()
            except KeyboardInterrupt:
                pass
    except (OSError, ValueError) as error:
        parser.exit(1, f"Khong khoi dong duoc dashboard: {error}\n")
    except KeyboardInterrupt:
        parser.exit(0, "\nDa dung dashboard.\n")


if __name__ == "__main__":
    main()

