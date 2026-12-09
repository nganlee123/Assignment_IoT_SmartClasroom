import paho.mqtt.client as mqttclient
import time
import json
import threading

print("Hello Core IOT - Sequential Alarm Tester")

BROKER_ADDRESS = "app.coreiot.io"
PORT = 1883
# Access Token của thiết bị có tên chính xác là: ASIGNMENT_IOT_CLASSROOM
ACCESS_TOKEN = "S5v5m4YuzCrOy4GHbwye"

# Thời gian dừng giữa mỗi bước (giây) để kịp quan sát tab Alarms trên CoreIoT
STEP_DELAY = 6

connected_event = threading.Event()


def subscribed(client, userdata, mid, granted_qos):
    print("Subscribed RPC topic...")


def recv_message(client, userdata, message):
    print("  [RPC Nhận được]:", message.payload.decode("utf-8"))
    try:
        jsonobj = json.loads(message.payload)
        if jsonobj.get("method") == "setLed":
            print("  -> Server yêu cầu điều khiển LED:", jsonobj.get("params"))
    except Exception as e:
        print("  -> Lỗi parse JSON RPC:", e)


def connected(client, userdata, flags, rc):
    if rc == 0:
        print("Connected successfully!!")
        client.subscribe("v1/devices/me/rpc/request/+")
        connected_event.set()
    else:
        print("Connection failed, rc =", rc)


client = mqttclient.Client()
client.username_pw_set(ACCESS_TOKEN)
client.on_connect = connected
client.on_subscribe = subscribed
client.on_message = recv_message

client.connect(BROKER_ADDRESS, PORT)
client.loop_start()

# Đợi kết nối MQTT hoàn tất trước khi gửi bước đầu tiên
if not connected_event.wait(timeout=10):
    print("Không thể kết nối tới Broker sau 10 giây. Kiểm tra lại mạng hoặc ACCESS_TOKEN.")
    exit(1)

# Bộ thông số chuẩn nằm hoàn toàn trong vùng an toàn
BASE_NORMAL = {
    "alerts_enabled": True,
    "node_online": True,
    "temperature": 26.0,      # An toàn: 22 <= T <= 30
    "temp_level": "normal",
    "humidity": 55.0,         # An toàn: 35 <= H < 70
    "hum_level": "normal",
    "light_pct": 60,          # An toàn: 20 <= L <= 90
    "room": "active",
    "ai": "Normal",
    "auto_mode": False,       # False để cho phép RPC setLed khi test TEMP_HIGH
    "long": 106.65789107082472,
    "lat": 10.772175109674038
}

# Danh sách 12 bước chạy tuần tự (1 bước chuẩn + 11 Alarm)
SCENARIOS = [
    ("0. NORMAL (Đưa về mức an toàn)", {}),
    ("1. TEMP_LOW (Nhiệt độ thấp < 22°C)", {"temperature": 19.5}),
    ("2. TEMP_HIGH (Nhiệt độ cao > 30°C + kích hoạt RPC LED1)", {"temperature": 32.5, "auto_mode": False}),
    ("3. TEMP_DANGER (Nhiệt độ nguy hiểm)", {"temperature": 36.0, "temp_level": "danger"}),
    ("4. HUM_LOW (Độ ẩm thấp < 35%)", {"humidity": 28.0}),
    ("5. HUM_HIGH (Độ ẩm cao >= 70%)", {"humidity": 75.0}),
    ("6. HUM_DANGER (Độ ẩm nguy hiểm)", {"humidity": 85.0, "hum_level": "danger"}),
    ("7. LOW_LIGHT (Thiếu sáng < 20%)", {"light_pct": 12}),
    ("8. HIGH_LIGHT (Ánh sáng chói > 90%)", {"light_pct": 95}),
    ("9. ROOM_IDLE_LONG (Phòng vắng lâu)", {"room": "idle_long"}),
    ("10. AI_ABNORMAL (AI phát hiện bất thường)", {"ai": "Abnormal"}),
    ("11. NODE_OFFLINE (Mất kết nối Sensor Node)", {"node_online": False}),
]

try:
    total_steps = len(SCENARIOS)
    for idx, (label, overrides) in enumerate(SCENARIOS):
        payload = BASE_NORMAL.copy()
        payload.update(overrides)

        print(f"\n[{idx}/{total_steps - 1}] Đang test: {label}")
        print(f"  -> Dữ liệu ghi đè: {overrides if overrides else 'Không (Mức chuẩn)'}")

        client.publish("v1/devices/me/telemetry", json.dumps(payload), 1)
        time.sleep(STEP_DELAY)

    # Gửi thêm 1 gói NORMAL cuối cùng để đóng nốt NODE_OFFLINE và đưa hệ thống về trạng thái sạch
    print("\n[Hoàn tất] Gửi gói NORMAL cuối cùng để đóng toàn bộ Alarm...")
    client.publish("v1/devices/me/telemetry", json.dumps(BASE_NORMAL), 1)
    time.sleep(2)

except KeyboardInterrupt:
    print("\nĐã dừng kiểm thử thủ công.")
finally:
    client.loop_stop()
    client.disconnect()
    print("Đã ngắt kết nối MQTT.")