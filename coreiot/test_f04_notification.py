"""Exercise TEMP_HIGH and its notification with synthetic CoreIOT telemetry."""

import argparse
import getpass
import json
import math
import os
import sys
from datetime import datetime
from urllib.error import HTTPError, URLError
from urllib.parse import quote, urlencode, urlsplit
from urllib.request import Request, urlopen


DEFAULT_URL = "https://app.coreiot.io"
DEFAULT_THRESHOLD = 30.0
TEMPERATURE_STEP = 0.5


def request_json(url, label, payload=None):
    body = json.dumps(payload, allow_nan=False).encode("utf-8") if payload is not None else None
    request = Request(url, data=body, headers={"Content-Type": "application/json"})
    try:
        with urlopen(request, timeout=10) as response:
            data = response.read()
    except HTTPError as error:
        # The HTTP endpoint URL contains the device token, so report only the status code.
        raise RuntimeError(f"{label}: CoreIOT trả HTTP {error.code}.") from None
    except (URLError, TimeoutError):
        raise RuntimeError(f"{label}: không kết nối được CoreIOT hoặc đã hết thời gian chờ.") from None
    try:
        return json.loads(data) if data else None
    except (ValueError, UnicodeError):
        raise RuntimeError(f"{label}: phản hồi không phải JSON.") from None


def read_threshold(endpoint):
    query = urlencode({"clientKeys": "t_warning"})
    data = request_json(f"{endpoint}/attributes?{query}", "Đọc t_warning")
    if not isinstance(data, dict) or not isinstance(data.get("client", {}), dict):
        raise RuntimeError("CoreIOT trả cấu trúc Client attributes không hợp lệ.")
    value = data.get("client", {}).get("t_warning")
    if value is None:
        print("Chưa có t_warning trong Client attributes. Dùng mặc định F04 là 30 °C.")
        return DEFAULT_THRESHOLD
    try:
        threshold = float(value)
    except (TypeError, ValueError):
        raise RuntimeError("Client attribute t_warning phải là số.") from None
    if not math.isfinite(threshold):
        raise RuntimeError("Client attribute t_warning phải là số hữu hạn.")
    return threshold


def telemetry(temperature):
    return {
        "temperature": temperature,
        "node_online": True,
        "alerts_enabled": True,
        "auto_mode": True,
    }


def publish(endpoint, temperature):
    request_json(f"{endpoint}/telemetry", "Gửi telemetry", telemetry(temperature))
    timestamp = datetime.now().astimezone().isoformat(timespec="seconds")
    print(f"[{timestamp}] Đã gửi nhiệt độ {temperature:g} °C.")


def confirm(prompt):
    return input(f"{prompt} [y/N] ").strip().lower() in {"y", "yes"}


def run_scenario(endpoint, threshold):
    cool = threshold - TEMPERATURE_STEP
    hot = threshold + TEMPERATURE_STEP
    print(f"Ngưỡng TEMP_HIGH: trên {threshold:g} °C. Dự kiến: {cool:g} → {hot:g} → {cool:g} °C.")
    print("Dùng Access Token của Device khớp tên trong node Lọc dữ liệu Gateway.")
    print("Kịch bản ghi số đo thử vào Device và có thể gửi thông báo thật.")
    print("Để Gateway thật không ghi đè số đo thử, tạm dừng telemetry của bo trong lúc test.")
    if not confirm("Bắt đầu test?"):
        return 1

    publish(endpoint, cool)
    if not confirm("Trong Alarms, TEMP_HIGH đã đóng hoặc chưa có alarm đang mở?"):
        print("Dừng trước khi tạo alarm. Kiểm tra nhánh Clear alarm và tên Device.")
        return 1

    try:
        publish(endpoint, hot)
        saw_alarm = confirm("Trong Alarms của Device, đã thấy một TEMP_HIGH mới?")
        saw_notification = confirm("Đã nhận thông báo mới trong Notifications → Inbox hoặc email?")
        if saw_notification:
            print("Ghi lại thời gian tạo alarm và thời gian nhận thông báo để tính độ trễ T13.")
    finally:
        print("Gửi mẫu dưới ngưỡng để đóng TEMP_HIGH…")
        publish(endpoint, cool)

    saw_clear = confirm("TEMP_HIGH của lần thử đã chuyển sang Cleared?")
    print(f"T12 — Rule Chain: {'ĐẠT' if saw_alarm and saw_clear else 'CHƯA XÁC NHẬN'}")
    print(f"T13 — Notification: {'ĐẠT' if saw_alarm and saw_notification else 'CHƯA XÁC NHẬN'}")
    return 0 if saw_alarm and saw_notification and saw_clear else 1


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--base-url", default=DEFAULT_URL, help="Địa chỉ máy chủ CoreIOT")
    parser.add_argument("--threshold", type=float, help="Ngưỡng TEMP_HIGH đang dùng, tính theo °C")
    parser.add_argument("--dry-run", action="store_true", help="In dữ liệu mẫu, không gọi CoreIOT")
    args = parser.parse_args()
    if args.threshold is not None and not math.isfinite(args.threshold):
        parser.error("--threshold phải là số hữu hạn")
    if args.dry_run:
        threshold = DEFAULT_THRESHOLD if args.threshold is None else args.threshold
        for value in (threshold - TEMPERATURE_STEP, threshold + TEMPERATURE_STEP, threshold - TEMPERATURE_STEP):
            print(json.dumps(telemetry(value), allow_nan=False))
        return 0

    base_url = args.base_url.rstrip("/")
    parsed = urlsplit(base_url)
    if parsed.scheme not in {"http", "https"} or not parsed.hostname or parsed.query or parsed.fragment:
        parser.error("--base-url phải là địa chỉ máy chủ CoreIOT, ví dụ https://app.coreiot.io")
    try:
        token = os.environ.get("COREIOT_DEVICE_TOKEN") or getpass.getpass("Access Token của Device CoreIOT: ")
        if not token.strip():
            raise RuntimeError("Bạn chưa nhập Access Token của Device.")
        endpoint = f"{base_url}/api/v1/{quote(token.strip(), safe='')}"
        threshold = args.threshold if args.threshold is not None else read_threshold(endpoint)
        return run_scenario(endpoint, threshold)
    except RuntimeError as error:
        print(f"Lỗi: {error}", file=sys.stderr)
        return 1
    except (KeyboardInterrupt, EOFError):
        print("\nĐã dừng kiểm thử.", file=sys.stderr)
        return 130


if __name__ == "__main__":
    sys.stdout.reconfigure(encoding="utf-8")
    sys.stderr.reconfigure(encoding="utf-8")
    sys.exit(main())
