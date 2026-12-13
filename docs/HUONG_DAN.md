# Hướng dẫn chi tiết: đấu nối, nạp, chạy và kiểm tra Smart Classroom 2.0

Tài liệu này đi từ lúc mở hộp linh kiện đến lúc quay video demo. Làm lần lượt từng phần; mỗi phần có **cách kiểm tra** để biết đã đúng
rồi mới sang phần sau. Tổng quan thay đổi nằm ở `CHANGES.md`, danh sách minh chứng cần thu nằm ở `EVIDENCE.md`.

> **Lưu ý trung thực:** firmware đã được biên dịch thành công nhưng **chưa được chạy trên board thật** khi viết tài liệu này. Các
> kết quả mong đợi bên dưới (dòng log, màu LED) lấy từ mã nguồn; nếu thực tế khác, hãy ghi lại và sửa tài liệu.

---

## 0. Chuẩn bị

### Phần cứng
| Thiết bị | Số lượng | Vai trò |
|---|---|---|
| YoloUNO (ESP32-S3) | 2 | Board 1 = **Sensor Node**, board 2 = **Gateway** |
| Cảm biến nhiệt độ, độ ẩm **DHT20** (I2C) | 1 | nối vào Sensor Node |
| Module cảm biến **quang trở** (đầu ra analog) | 1 | nối vào Sensor Node |
| **Cảm biến siêu âm V3** của OhStem (Trig/Echo, 3.3 V) | 1 | nối vào Sensor Node |
| Cáp USB (2 sợi), dây nối/cáp Grove | | cấp nguồn và nạp |
| Laptop/PC (Windows) | 1 | nạp firmware, thu dữ liệu AI, dashboard riêng |

Gateway **không** nối cảm biến nào: nó chỉ nhận dữ liệu qua ESP-NOW, chạy web, AI và kết nối CoreIOT.

### Phần mềm trên PC
1. **VS Code + PlatformIO** (hoặc chỉ PlatformIO Core). Kiểm tra: `pio --version`.
2. **Python 3.10–3.12** cho phần AI: `pip install pyserial tensorflow pandas scikit-learn numpy`.
3. Driver USB nếu Windows không nhận cổng COM của board (xem phần 12).
4. Trình duyệt (Chrome/Edge).

### Lấy mã nguồn
```powershell
git clone <đường-dẫn-repo-của-nhóm>
cd Assignment_IoT_SmartClasroom
```

---

## 1. Sơ đồ đấu nối (Sensor Node)

Cả ba cảm biến chỉ nối vào **board 1 (Sensor Node)**. **Tắt nguồn (rút USB) khi đấu dây.**

```
                       ┌────────────────────────────┐
  DHT20 (I2C)          │                            │
   VCC ────────────────┤ 3V3                        │
   GND ────────────────┤ GND                        │
   SDA ────────────────┤ GPIO 11  (SDA)             │
   SCL ────────────────┤ GPIO 12  (SCL)             │
                       │                            │
  Quang trở (module)   │      YoloUNO #1            │
   VCC ────────────────┤ 3V3       SENSOR NODE      │
   GND ────────────────┤ GND                        │
   AO  ────────────────┤ LIGHT_PIN  (GPIO 1..10)    │
   DO  ── để trống     │                            │
                       │                            │
  Siêu âm V3 (OhStem)  │                            │
   VCC (3.3 V) ────────┤ 3V3                        │
   GND ────────────────┤ GND                        │
   ECHO ───────────────┤ ECHO_PIN   (GPIO tự do)    │
   TRIGGER ────────────┤ TRIG_PIN   (GPIO tự do)    │
                       └────────────────────────────┘
```

| Cảm biến | Chân module | Nối vào | Ghi chú |
|---|---|---|---|
| DHT20 | VCC, GND | 3V3, GND | |
| DHT20 | SDA, SCL | GPIO 11, GPIO 12 | Cố định theo LAB3 (`Wire.begin(11, 12)`). Thường là cổng **I2C** của Grove |
| Quang trở | VCC, GND | 3V3, GND | |
| Quang trở | **AO** | `LIGHT_PIN` | **Phải là GPIO 1–10** (ADC1). GPIO 11–20 (ADC2) không đọc được khi bật Wi-Fi/ESP-NOW; code sẽ báo lỗi biên dịch nếu chọn nhầm |
| Quang trở | DO | không nối | Ngõ ra ngưỡng số, firmware không dùng |
| Siêu âm V3 | VCC | **3.3 V** | Trang OhStem ghi điện áp hoạt động 3.3 V. Đừng cấp 5 V |
| Siêu âm V3 | GND | GND | |
| Siêu âm V3 | TRIGGER | `TRIG_PIN` | Ngõ ra của ESP32 |
| Siêu âm V3 | ECHO | `ECHO_PIN` | Ngõ vào; module 3.3 V nên **không cần** chia áp |

Điểm cần kiểm tra bằng mắt và đồng hồ:
- Đọc **chữ in trên module** (VCC/GND/SDA/SCL/AO/DO/TRIG/ECHO). Màu dây Grove không thống nhất giữa các bộ kit, đừng đoán theo màu.
- Nếu đi dây bằng cổng Grove, đo thử điện áp chân VCC của cổng đó khi cấp nguồn: siêu âm V3 cần **3.3 V**.
- Hướng cảm biến siêu âm vào vùng muốn theo dõi (cửa ra vào hoặc dãy ghế). Góc đo khoảng 30°, đặt cách tường/vật cản ít nhất 20–30 cm hai bên để
  giảm nhiễu. Khoảng đo dùng trong code: **3–200 cm**.
- Đặt module quang trở ở nơi có ánh sáng giống chỗ muốn đo, không để bị che bởi dây hay tay.

Board 2 (Gateway): chỉ cắm USB vào PC (hoặc nguồn 5 V). Không đấu thêm gì.

---

## 2. Xác định số chân GPIO và sửa `pins.h`

Firmware **không biết** bạn cắm cảm biến vào cổng Grove nào. Cách tìm GPIO của từng cổng:
1. Xem **sơ đồ chân (pinout) của YoloUNO** trong tài liệu của khóa học/OhStem, hoặc mã mẫu của lab (LAB3 đã dùng I2C = 11/12, NeoPixel = 45).
2. Nếu đã có file `pins_arduino.h` của board trong template khóa học, tìm tên cổng (ví dụ D3, D5, A0, A1…) và GPIO tương ứng.
3. Chọn: `LIGHT_PIN` trong **GPIO 1–10**; `TRIG_PIN`, `ECHO_PIN` là hai GPIO còn trống, không trùng 11, 12, 45 (I2C, NeoPixel) và 48, 41, 0 (LED, BOOT dùng ở gateway nhưng
   board 1 không dùng, vẫn nên tránh).

Có hai cách điền, chọn một:

**Cách A: sửa `sensor_node/include/pins.h`** (đổi ba dòng `-1`):
```c
#define LIGHT_PIN 4     // ví dụ
#define TRIG_PIN  6
#define ECHO_PIN  7
```
**Cách B: sửa `sensor_node/platformio.ini`**, bỏ dấu `;` ở ba dòng:
```ini
build_flags =
    -I $PROJECT_DIR/../common
    -DLIGHT_PIN=4
    -DTRIG_PIN=6
    -DECHO_PIN=7
```
(Các số 4, 6, 7 chỉ là ví dụ; dùng số theo pinout của bạn.)

Nếu chưa điền, firmware vẫn chạy nhưng báo cảm biến đó "không có" (cờ `FLAG_LIGHT`/`FLAG_DIST` tắt) và khi biên dịch sẽ có `#warning`.

---

## 3. Cấu hình gateway (`secrets.h`)

```powershell
copy gateway\include\secrets.h.example gateway\include\secrets.h
```
Mở `gateway/include/secrets.h` và sửa:

| Khóa | Ý nghĩa | Khuyến nghị |
|---|---|---|
| `COREIOT_TOKEN` | Access token của thiết bị trên CoreIOT (lấy ở phần 6) | **không** commit, không dán vào prompt AI |
| `COREIOT_HOST`, `COREIOT_PORT` | máy chủ MQTT | `app.coreiot.io`, `1883`; đối chiếu trang CoreIOT của lớp |
| `AP_SSID` | tên Wi-Fi do gateway phát | duy nhất trong phòng lab, ví dụ `ESP32-TEAM07` |
| `AP_PASS` | mật khẩu Wi-Fi của gateway, ≥ 8 ký tự | **đổi khỏi giá trị mẫu** |
| `WEB_USER`, `WEB_PASS` | đăng nhập Basic cho trang web và thao tác ghi | để trống `WEB_PASS` = không bảo vệ (tiện khi demo) |

Tùy chọn: đổi `ESPNOW_PAIR_KEY` ở `common/shared_types.h` thành một số riêng của nhóm (cả hai board dùng chung một bản file nên chỉ sửa một chỗ).

---

## 4. Nạp firmware

### 4.1. Tìm cổng COM
Cắm lần lượt từng board và chạy:
```powershell
pio device list
```
Ghi lại cổng của từng board (ví dụ gateway = `COM20`, node = `COM21`). Nên cắm một board, nạp xong rồi mới cắm board kia để khỏi nhầm.

### 4.2. Nạp gateway
```powershell
cd gateway
pio run -e yolouno_gateway -t upload --upload-port COM11
```
### 4.3. Nạp sensor node
```powershell
cd ..\sensor_node
pio run -e yolouno_sensor_node -t upload --upload-port COM12
```
Lần đầu PlatformIO sẽ tự tải platform, toolchain và thư viện nên mất vài phút và cần internet.

**Bắt buộc nạp cả hai board bằng USB lần đầu**: bảng partition (2 khe OTA) chỉ ghi được qua cáp, OTA không đổi được nó.

Nếu nạp báo không kết nối được: giữ nút **BOOT**, nhấn nhả **RST** (hoặc rút cắm USB) rồi thả BOOT, thử lại.
Nếu Serial Monitor trống dù đã nạp xong: board in log qua cổng USB gốc; bỏ dấu `;` ở hai dòng `-DARDUINO_USB_MODE=1` và `-DARDUINO_USB_CDC_ON_BOOT=1` trong `platformio.ini`
của board đó rồi nạp lại. (Board có thể dùng `board =` riêng của template khóa học thay cho `esp32-s3-devkitc-1`.)

### 4.4. Mở Serial Monitor
```powershell
pio device monitor -p COM11 -b 115200      # gateway
pio device monitor -p COM12 -b 115200      # node (mở ở cửa sổ terminal khác)
```
Thoát bằng `Ctrl+C`. Muốn lưu log để làm báo cáo:
```powershell
pio device monitor -p COM12 -b 115200 | Tee-Object -FilePath node.log
```
Chỉ **một chương trình** mở được một cổng COM tại một thời điểm (đóng monitor trước khi chạy `collect_serial.py`).

---

## 5. Chạy hệ thống và kiểm tra từng bước

### Bước 1: Gateway đứng một mình
1. Cấp nguồn gateway. Log có `[GW] FW smart-classroom-gw 1.0.0` và `AP IP address: 192.168.4.1`.
2. Dùng điện thoại/laptop bắt Wi-Fi `AP_SSID`, nhập `AP_PASS`.
3. Mở **http://192.168.4.1/** (máy sẽ báo "không có internet", cứ giữ kết nối). Thấy trang "Smart Classroom Gateway".
4. Bấm **⚙️ Cài đặt Wi-Fi**, nhập tên và mật khẩu router, bấm Kết nối. Trang hiển thị kết quả trong vài giây (Serial Monitor cũng in `Connecting to: ...`, `STA IP address: ...`):
   - **✅ Kết nối thành công**: trang hiện `STA IP address` và link `http://smartclassroom.local/`. Nối máy vào cùng mạng router rồi mở link đó (hoặc dùng IP). Wi-Fi do gateway phát **tắt sau khoảng 25 giây** (LAB4).
   - **❌ Kết nối thất bại**: trang hiện lý do (sai mật khẩu, không thấy mạng...), Wi-Fi của gateway vẫn bật, sửa lại rồi bấm Kết nối. Chờ tối đa 20 giây mỗi lần thử.
   - Wi-Fi được **lưu** khi thành công: cấp nguồn lại sẽ tự nối router, không phải nhập lại.
   - ESP32-S3 chỉ bắt được **2.4 GHz, WPA2 thường**. Không dùng được: mạng 5 GHz, WPA3-only, WPA2-Enterprise, mạng bắt đăng nhập qua trình duyệt (Wi-Fi trường thường rơi vào loại này). Dùng router 2.4 GHz riêng hoặc điểm phát Wi-Fi từ điện thoại (iPhone: bật "Tối đa hóa khả năng tương thích").
   - Tên và mật khẩu phân biệt hoa/thường; kiểm tra không thừa dấu cách.
5. Về lại chế độ AP: nhấn **BOOT** trên gateway. Giữ BOOT **3 giây** để quên luôn Wi-Fi đã lưu. Nhập sai mật khẩu: sau 20 giây tự về AP.

Kiểm tra đạt: mở được trang web ở cả hai chế độ AP và STA.

### Bước 2: Sensor node đứng một mình
Mở monitor của node. Khi chưa có gateway sẽ thấy `[PAIR] no gateway answered, retrying` (bình thường). Khi cảm biến đã nối đúng, log có dạng:
```
[TX] seq=12 T=26.40 H=58.2 L=2210 D=84.5 Dmin=61.3 (7/8 echoes) send=queued
```
- `L` đổi khi che/chiếu quang trở; `D`/`Dmin` đổi khi đưa tay trước cảm biến siêu âm. `D=-1.0` nghĩa là không có echo.
- `[SENSOR] DHT20 error` → kiểm tra SDA/SCL, nguồn 3V3.
- Màu LED NeoPixel của node: **xanh dương nhấp nháy** = đang tìm gateway; **xanh lá** = gửi thành công; **đỏ** = không có ACK; **vàng nhấp nháy** = lỗi DHT20;
  **tím** = đang nhận firmware.

### Bước 3: ESP-NOW (ghép cặp tự động)
**Không phải chép MAC.** Bật cả hai board (gateway trước càng tốt):
- Gateway: `[PAIR] node AA:BB:... fw=100 paired, channel 1`, sau đó `[RX] seq=... raw T=... | avg T=...` và `CSV,...`.
- Node: `[PAIR] gateway ... on channel 1`, rồi LED xanh lá.
- Mỗi 30 giây: gateway in `[STAT] node=online received= lost= loss= rssi=`; node in `[LAT] sent= ok= fail= loss= delivery_us avg= min= max=`.

Các thử nghiệm nên làm (cũng là minh chứng T06):
| Thử nghiệm | Làm gì | Kết quả mong đợi |
|---|---|---|
| Rút node | rút nguồn node 15 giây | gateway: `[NODE] OFFLINE`; web: Node OFFLINE, môi trường `unknown`; cắm lại: `[NODE] online` |
| Đổi kênh | chuyển gateway từ AP sang router (hoặc ngược lại) | node tự ghép lại sau vài giây (`[PAIR] ...`), dữ liệu tiếp tục |
| Mất gói | để chạy ≥ 10 phút ở các khoảng cách khác nhau | đọc `loss` trong `[STAT]` / `[LAT]` |

### Bước 4: Trang web trên gateway (T07)
Các khu vực của trang `/`:
- **Dữ liệu**: nhiệt độ, độ ẩm, ánh sáng (%), khoảng cách, phòng, môi trường, AI, CoreIOT, trạng thái node (online, RSSI, mất gói, phiên bản firmware). Cập nhật 3 giây một lần.
- **Điều khiển**: *Chế độ tự động* (bật: LED1 sáng khi môi trường cần chú ý/kém, LED2 sáng khi phòng có hoạt động; tắt: hai nút LED dùng tay); *Cảnh báo* bật/tắt.
- **Ngưỡng**: sửa rồi bấm **Lưu ngưỡng**. Giá trị sai (ví dụ "chú ý" ≥ "cảnh báo") bị từ chối và giữ nguyên bản cũ.
- **Cập nhật firmware** (phần 8).

### Bước 5: Hiệu chỉnh (làm một lần sau khi đã nối cảm biến)
Trong khu vực **Ngưỡng** của trang web:

Ba nút này **dạy hệ thống thế nào là tối, sáng, phòng trống** ở chỗ bạn đặt cảm biến. Mỗi nút lấy **trung bình 10 mẫu gần nhất (~20 giây)**, nên hãy tạo đúng điều kiện, đợi ~20 giây rồi mới bấm.
1. **Ánh sáng tối**: che kín quang trở, đợi ~20 giây, bấm **Đặt mức TỐI**. Số ADC lúc đó thành mốc 0 %.
2. **Ánh sáng sáng**: chiếu ánh sáng **mạnh hơn phòng bình thường** (đèn pin điện thoại, cửa sổ), đợi ~20 giây, bấm **Đặt mức SÁNG**. Số ADC lúc đó thành mốc 100 %.
   (Nếu bấm SÁNG đúng ánh sáng phòng thì phòng luôn 100 %, vượt ngưỡng "Chói trên" 90 % và báo chói liên tục.)
   Ánh sáng khi đó hiển thị 0–100 % bất kể module sáng thì ADC tăng hay giảm. **Phải đặt cả hai mức**: dòng cạnh hai mốc báo "đã hiệu chỉnh đủ hai mức" hoặc cảnh báo mới đặt một mức.
   Nếu đặt nhầm (che mà hiện 100 %, hoặc kẹt ở 0 %), bấm **↺ Đặt lại hiệu chỉnh ánh sáng** rồi làm lại đúng thứ tự: che → TỐI, chiếu sáng → SÁNG. Ô **ADC thô** ở thẻ ánh sáng giúp kiểm tra: nó phải đổi khi che/chiếu. Đây là thang **tương đối, không phải lux**; muốn có lux, đo song song bằng ứng dụng đo lux
   trên điện thoại và ghi bảng quy đổi vào báo cáo.
3. **Khoảng cách nền**: phòng trống, cảm biến siêu âm hướng vào vùng cần theo dõi, đợi ~20 giây, bấm **Đặt khoảng cách nền**. Từ đó "có người" khi khoảng cách nhỏ hơn
   *nền − biên* (biên mặc định 20 cm). Chưa hiệu chỉnh thì dùng ngưỡng cố định 100 cm.
4. Nếu độ ẩm trong phòng thường trên 70 %, nâng ngưỡng "Ẩm từ" lên cho phù hợp, nếu không môi trường sẽ luôn ở mức "chú ý".

Hiệu chỉnh được lưu vào bộ nhớ NVS của gateway (mất điện không mất).

---

## 6. Kết nối CoreIOT (T11, T12, T13)

Chi tiết đầy đủ ở `coreiot/README.md`. Tóm tắt các bước:
1. Đăng nhập CoreIOT, tạo **thiết bị** mới (Device), copy **Access token** vào `COREIOT_TOKEN` trong `secrets.h`, nạp lại gateway:
   ```powershell
   cd gateway
   pio run -e yolouno_gateway -t upload --upload-port COM11
   ```
2. Cho gateway nối router (phần 5, bước 1). Log: `[MQTT] connected` rồi `[MQTT] sent {...}` mỗi 10 giây. Trên CoreIOT, thiết bị chuyển sang **Active** và có telemetry.
3. **Dashboard (T11)**: tạo dashboard với 4 thẻ giá trị (`temperature`, `humidity`, `light_pct`, `distance`), 3 biểu đồ thời gian (nhiệt độ, độ ẩm, `light_pct`), các widget trạng thái
   (`room`, `env`, `ai`, `node_online`) và các widget điều khiển gọi RPC (`setAlerts`, `setAutoMode`, `setConfig`).
4. **Ngưỡng dùng chung**: đặt các *shared attributes* cùng tên với bảng trong `coreiot/README.md` (mục 4). Gateway sẽ lấy và áp dụng khi kết nối và mỗi khi bạn đổi.
5. **RuleChain (T12)**: tạo các luật theo bảng ở mục 5 của `coreiot/README.md` (nhớ thêm `msg.alerts_enabled !== false &&` vào đầu mỗi điều kiện), thêm node
   *originator attributes* để đọc ngưỡng.
6. **Notification (T13)**: gắn thông báo email/Telegram/SMS vào alarm; ghi lại thời gian từ lúc tạo điều kiện đến lúc nhận thông báo.
7. Xuất dashboard và RuleChain ra JSON, lưu vào thư mục `coreiot/` để đính kèm báo cáo.

Cách tạo điều kiện vượt ngưỡng để thử cảnh báo: dùng máy sấy tóc ở xa để tăng nhiệt độ (cảnh báo > 30 °C, nguy hiểm ≥ 35 °C); thổi hơi thở/hơi nước vào gần DHT20 để tăng độ ẩm; che quang trở cho "thiếu sáng";
rút node để thử `NODE_OFFLINE`.

---

## 7. AI: TinyML (T04, T05)

Gateway chạy được ngay cả khi chưa có model (AI hiện `no-model`). Để có model:

### 7.1. Thu dữ liệu
Gateway phải đang nhận dữ liệu từ node, đã hiệu chỉnh ánh sáng, và **đóng Serial Monitor**. Lớp (nhãn) **không có dấu cách**:
`Normal`, `Hot`, `LowLight`, `HighHumidity`.
```powershell
cd ai
python collect_serial.py COM11 Normal 200
python collect_serial.py COM11 Hot 200
python collect_serial.py COM11 LowLight 200
python collect_serial.py COM11 HighHumidity 200
```
| Lớp | Cách tạo điều kiện thật |
|---|---|
| Normal | phòng bình thường, không tác động |
| Hot | máy sấy tóc thổi từ xa vào vùng cảm biến nhiệt (đừng đặt sát để khỏi hỏng cảm biến) |
| LowLight | che quang trở |
| HighHumidity | hơi nước/hơi thở gần DHT20 |

Quy tắc để đánh giá có ý nghĩa:
- Mỗi lớp thu **ít nhất 3 phiên riêng biệt** (chạy lại lệnh sau một khoảng thời gian, tốt nhất là buổi khác). Dữ liệu là trung bình trượt 10 mẫu, nên 200 mẫu chỉ tương đương ~20 mẫu độc lập.
- Script tự bỏ **10 mẫu đầu** mỗi lần (còn lẫn trạng thái cũ); đổi bằng `--skip N`.
- Dữ liệu ghi vào `ai/data/sensor_data.csv` (cột `temp,hum,light,dist,label,session`). Đổi bộ lọc hay hiệu chỉnh ánh sáng thì phải thu lại.

### 7.2. Huấn luyện và nạp
**Quan trọng:** hằng `CSV` ở đầu `ai/train.py` hiện trỏ tới `data/sensor_data_synthetic.csv` (dữ liệu **mô phỏng** do `gen_synthetic.py` sinh ra, 5 lớp x 5 phiên x 200 dòng).
Dùng nó để thử pipeline khi chưa có cảm biến, nhưng **không đưa độ chính xác của nó vào báo cáo**. Khi đã thu dữ liệu thật, sửa dòng này thành `CSV = "data/sensor_data.csv"` rồi huấn luyện.
```powershell
python train.py
```
Muốn đánh giá thêm bằng cách giữ lại từng phiên (không cần TensorFlow, chỉ cần scikit-learn): `python cv_eval.py data\sensor_data.csv`.
`ai/report.txt` đang có trong repo là kết quả trên dữ liệu mô phỏng; chạy lại trên dữ liệu thật sẽ ghi đè.
Sinh ra `gateway/include/classroom_model.h`, `gateway/include/model_meta.h`, `ai/classroom_model.tflite` và `ai/report.txt` (cách chia tập, độ chính xác, ma trận nhầm lẫn, so với luật ngưỡng).
Sau đó nạp lại gateway; log có `[AI] ready, arena used = ... bytes` và `[AI] <nhãn> (p=...) in N us`. Nếu `AllocateTensors() failed` thì tăng `kTensorArenaSize` trong `gateway/src/tinyml.cpp`.

Cảm biến thiếu hoặc node offline thì AI tạm hiện `no-sensor` / `n/a` thay vì đoán.

---

## 8. OTA (T14)

Ba cách, từ dễ đến đầy đủ:

### 8.1. Gateway qua trang web (dễ nhất, không cần CoreIOT)
1. Build bản mới (đổi `FW_VERSION` trong `gateway/include/version.h` để phân biệt): `pio run -e yolouno_gateway`.
2. Trang web gateway → **Cập nhật firmware** → chọn `gateway/.pio/build/yolouno_gateway/firmware.bin` → **Nạp cho GATEWAY**. Gateway khởi động lại với bản mới.
3. Bản mới phải chạy 60 giây để được xác nhận. Nếu hỏng và khởi động lại 3 lần, gateway tự quay về bản cũ (`[OTA] ... rolling back`).

### 8.2. Node qua gateway (ESP-NOW)
1. Build bản mới cho node (đổi `FW_VERSION` trong `sensor_node/src/main.cpp`): `pio run -e yolouno_sensor_node`.
2. Node phải **online** (đã ghép cặp). Ở trang web gateway chọn `sensor_node/.pio/build/yolouno_sensor_node/firmware.bin` → **Nạp cho NODE**. Mất khoảng 1–2 phút; LED node chuyển **tím**.
3. Node kiểm tra CRC32 và ảnh, khởi động lại; phiên bản mới hiện ở `FW node` trên web và `node_fw` trong telemetry.

### 8.3. Gateway qua CoreIOT
1. Build `firmware.bin` (đã đổi `FW_VERSION`).
2. CoreIOT → **OTA packages** → thêm gói: tiêu đề **`smart-classroom-gw`**, phiên bản khác `FW_VERSION` hiện chạy, tải `gateway/.pio/build/yolouno_gateway/firmware.bin`, thuật toán checksum **SHA256**.
3. Gán gói cho thiết bị/profile. Quan sát `fw_state`: `DOWNLOADING → DOWNLOADED → VERIFIED → UPDATING → UPDATED`; sau khởi động lại có `current_fw_version` mới.
4. Thử lỗi (minh chứng khôi phục): tạo gói với checksum sai → `FAILED` và firmware cũ vẫn chạy.

Chụp lại: phiên bản trước/sau, chuỗi `fw_state`, log Serial.

---

## 9. Dashboard riêng (N06)

1. Mở file `dashboard/index.html` bằng trình duyệt (nhấp đúp là được, không cần máy chủ, không cần internet).
2. Nhập **IP gateway** (AP: `192.168.4.1`; STA: IP trong log `STA IP address`) rồi bấm **Kết nối**. Máy tính phải cùng mạng với gateway.
3. Trang hiển thị giá trị, 3 biểu đồ, và bảng **Lịch sử sự kiện**. Sự kiện do **gateway** phát hiện và ghi (48 sự kiện gần nhất), nên đóng trang rồi mở lại vẫn thấy.
4. **Xuất CSV sự kiện** tạo `events.csv` (thời gian UTC, loại, chi tiết, giá trị cảm biến) làm minh chứng N06.

Khi node offline, trang hiện banner đỏ và biểu đồ để trống thay vì vẽ số cũ.

---

## 10. Đo đạc cho Chương 4

1. Lưu log của cả hai board khi chạy ≥ 10 phút ở mỗi kịch bản (`Tee-Object` ở phần 4.4).
2. Chạy:
   ```powershell
   python tools\parse_logs.py node.log gateway.log
   ```
   Kết quả là bảng Markdown (tỉ lệ mất gói, thời gian chuyển ESP-NOW, RSSI, thời gian suy luận, số bản tin MQTT) để dán vào báo cáo.
3. Các số cần đo tay: sai số cảm biến so với nhiệt kế/ứng dụng lux chuẩn, độ trễ từ lúc đổi điều kiện đến lúc dashboard cập nhật, thời gian nhận notification, thời gian OTA,
   thời gian ghép lại khi đổi kênh.
   (`delivery_us` là thời gian đến ACK của tầng MAC, không phải độ trễ đầu-cuối.)

---

## 11. Thứ tự bật thiết bị khi quay video demo (gợi ý)

1. Bật gateway (đã lưu Wi-Fi router) → chờ `[MQTT] connected`.
2. Bật node → chờ `[PAIR]` và LED xanh lá.
3. Mở web gateway, dashboard CoreIOT, dashboard riêng (N06) cạnh nhau.
4. Theo kịch bản: đọc cảm biến → ESP-NOW (log hai board, rút/cắm node) → CoreIOT → RuleChain/notification (sấy tóc) → web local (đổi ngưỡng, chế độ tự động) → TinyML → OTA → dashboard riêng.

---

## 12. Xử lý sự cố

| Triệu chứng | Nguyên nhân thường gặp | Cách xử lý |
|---|---|---|
| `pio` không chạy | chưa cài PlatformIO hoặc chưa vào PATH | cài PlatformIO Core / mở terminal trong VS Code có PlatformIO |
| Biên dịch báo `LIGHT_PIN is on ADC2` | chọn GPIO 11–20 cho quang trở | đổi sang GPIO 1–10 |
| Cảnh báo `LIGHT_PIN not set` / `TRIG_PIN/ECHO_PIN not set` | chưa điền chân | làm phần 2 |
| Không nạp được | sai cổng COM, thiếu driver, board không vào chế độ nạp | `pio device list`; giữ BOOT + nhấn RST; thử cáp/cổng USB khác |
| Serial Monitor trống | board in log qua USB gốc | bật hai cờ `ARDUINO_USB_*` (phần 4.3) |
| Node mãi `[PAIR] no gateway answered` | gateway chưa bật, khác `ESPNOW_PAIR_KEY`, hai board build từ hai bản `shared_types.h` khác nhau, cách xa quá | bật gateway trước; kiểm tra cùng bản code; để hai board gần nhau |
| Gateway in `[PAIR]` nhưng không có `[RX]` | khác phiên bản giao thức (`ver`) hoặc kích thước gói | nạp lại **cả hai** board từ cùng một bản mã nguồn |
| `D=-1.0` liên tục | chưa nối/sai chân TRIG-ECHO, vật ngoài 3–200 cm, vật hấp thụ âm | kiểm tra dây (thử đổi TRIG/ECHO), đưa tay cách 20–50 cm |
| Ánh sáng luôn 0 % hoặc 100 %, hoặc che mà hiện 100 % | mới đặt một mức hiệu chỉnh, hoặc bấm TỐI/SÁNG sai tình huống, hoặc module bão hòa | bấm **↺ Đặt lại hiệu chỉnh ánh sáng**, làm lại: che → TỐI, chiếu mạnh → SÁNG (phần 5, bước 5); xem ô ADC thô có đổi không, nếu không thì kiểm tra chân AO |
| Phòng luôn `idle_long` | cảm biến siêu âm không thấy người; chưa hiệu chỉnh nền | hiệu chỉnh khoảng cách nền; hướng lại cảm biến |
| Môi trường luôn `attention` | độ ẩm phòng > 70 % hoặc nhiệt độ ngoài 22–28 °C | chỉnh ngưỡng trên web cho đúng phòng |
| Trang web hỏi mật khẩu | `WEB_PASS` đã đặt | đăng nhập với `WEB_USER`/`WEB_PASS`, hoặc để `WEB_PASS` trống |
| Trang Wi-Fi báo thất bại | xem lý do ngay trên trang, hoặc dòng `[WIFI] disconnected, reason=N` trên Serial | các dòng ngay dưới |
| `[WIFI] disconnected, reason=201` | không thấy mạng: sai tên, mạng 5 GHz, ở quá xa | dùng mạng 2.4 GHz, đưa gateway lại gần router |
| `reason=15`, `202`, `204` | sai mật khẩu, hoặc WPA3-only / Enterprise | nhập lại mật khẩu; đặt router WPA2-PSK |
| Không vào được web sau khi nối router | gateway đã tắt AP, IP đổi | mở `http://smartclassroom.local/` hoặc dùng `STA IP address` trong log, trên máy cùng mạng router |
| `[MQTT] connect failed rc=5` | sai access token | kiểm tra `COREIOT_TOKEN` |
| `[MQTT] connect failed rc=-2` | không tới được máy chủ | kiểm tra internet của router, `COREIOT_HOST/PORT` |
| OTA CoreIOT báo `FAILED` | tiêu đề gói khác `FW_TITLE`, checksum không phải SHA256, ảnh lớn hơn khe OTA, hoặc timeout | xem `fw_error` trong telemetry và log gateway |
| OTA node báo thất bại | node offline/chưa ghép, mất kết nối giữa chừng | đảm bảo node online, đặt hai board gần nhau, thử lại (node giữ nguyên bản cũ) |
| `train.py` báo thiếu mẫu | quá ít dữ liệu hoặc ít phiên | thu thêm theo phần 7.1 |
| `AllocateTensors() failed` | mô hình lớn hơn vùng nhớ | tăng `kTensorArenaSize` |

### Đặt lại về trạng thái ban đầu
- Quên Wi-Fi đã lưu: giữ nút BOOT của gateway 3 giây.
- Xóa toàn bộ cấu hình đã lưu (Wi-Fi, ngưỡng, hiệu chỉnh, ghép cặp, cờ OTA): xóa flash rồi nạp lại.
  ```powershell
  cd gateway
  pio run -e yolouno_gateway -t erase --upload-port COM11
  pio run -e yolouno_gateway -t upload --upload-port COM11
  ```
- Ghép cặp lại node: rút nguồn node rồi cắm lại; gateway sẽ chấp nhận node mới có đúng `ESPNOW_PAIR_KEY`.
