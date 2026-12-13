# Những điểm đã sửa (P0, P1, P2): tác dụng và ảnh hưởng

Tài liệu này ghi lại các thay đổi sau đợt đánh giá thiết kế và code. Mỗi mục có bốn phần: **vấn đề** (lúc đầu),
**đã sửa** (ở đâu), **tác dụng** (được gì) và **ảnh hưởng** (phải làm gì thêm hoặc cái gì không còn như cũ).

Cách kiểm chứng đã dùng: biên dịch cả hai firmware bằng PlatformIO (espressif32 6.5.0, Arduino-ESP32 2.0.14), có thêm một lần
biên dịch nhánh TinyML với model giả. **Chưa chạy trên phần cứng** (xem mục 5).

Cập nhật sau đợt đầu (nút đặt lại hiệu chỉnh ánh sáng, luồng kết nối Wi-Fi mới, dữ liệu mô phỏng cho AI) nằm ở mục **P3** cuối phần 3.

---

## 1. P0: để build và demo được

### P0-1. Cấu hình build
- **Vấn đề:** hai `platformio.ini` thiếu `platform`/`board`; `gateway` thiếu thư viện TFLite và ArduinoJson; không có bảng
  partition cho OTA.
- **Đã sửa:** `sensor_node/platformio.ini`, `gateway/platformio.ini`, `*/partitions_ota.csv`. Board dùng `esp32-s3-devkitc-1`
  vì platform 6.5.0 không có định nghĩa YoloUNO (mọi GPIO đã được gọi tên rõ trong `pins.h`).
- **Tác dụng:** `pio run` build được cả hai board ngay sau khi clone. Bảng partition có 2 khe OTA 1.9 MB, vừa flash 4 MB.
- **Ảnh hưởng:** phải **nạp cả hai board bằng USB một lần** (OTA không đổi được bảng partition). Nếu khóa học có board id riêng
  thì thay dòng `board =`.

### P0-2. Tách TinyML khỏi phần còn lại
- **Vấn đề:** `main.cpp` luôn include `tinyml.h`, mà header này include thư viện TFLite; thiếu thư viện hoặc chưa có model là lỗi build.
- **Đã sửa:** `gateway/include/tinyml.h` chỉ khai báo task; các header TFLite nằm trong `tinyml.cpp` và chỉ được include khi đã có
  `classroom_model.h` + `model_meta.h`. `system_setup.h` được bọc `__has_include`.
- **Tác dụng:** firmware chạy được trước khi có model (AI hiện `no-model`); sau khi `train.py` sinh file thì tự bật.
- **Ảnh hưởng:** không đổi cách dùng. Thư viện TFLite vẫn nằm trong `lib_deps`, nếu build lỗi với core của bạn thì dùng thư viện
  đã dùng trong lớp (ghi chú ở `platformio.ini`).

### P0-3. `secrets.h` không còn làm vỡ build
- **Đã sửa:** `gateway/include/secrets_include.h` dùng `secrets.h` nếu có, nếu không thì rơi về `secrets.h.example` kèm `#warning`.
  `secrets.h.example` có thêm `AP_SSID`, `AP_PASS`, `WEB_USER`, `WEB_PASS`.
- **Tác dụng:** bản clone mới build được; mật khẩu AP và mật khẩu web không còn nằm cứng trong code.
- **Ảnh hưởng:** token mẫu dĩ nhiên không kết nối được CoreIOT. Nên **đổi `AP_PASS`** (trước đây là `12345678`).

### P0-4. Chữ ký callback ESP-NOW
- **Vấn đề:** ngưỡng `ESP_ARDUINO_VERSION >= 3.1.0` cho callback gửi là phỏng đoán, có thể sai.
- **Đã sửa:** `common/espnow_compat.h` lấy kiểu tham số đầu của callback gửi trực tiếp từ `esp_now_send_cb_t`, và chọn kiểu callback
  nhận theo core 2.x/3.x.
- **Tác dụng:** cùng một mã nguồn build trên cả hai họ core, không cần đoán số phiên bản.
- **Ảnh hưởng:** chỉ được build thử trên core 2.0.14; nhánh core 3.x chưa được biên dịch.

### P0-5. Không còn phải chép địa chỉ MAC (ghép cặp tự động)
- **Vấn đề:** phải chép MAC gateway vào `gw_mac.h`. Ngoài ra còn một lỗi tiềm ẩn: khi gateway ở chế độ AP, ESP-NOW chỉ nhận khung gửi
  tới **MAC của AP**, trong khi `[GW] MAC` in ra MAC của STA, nên node có thể gửi vào khoảng không.
- **Đã sửa:** `common/shared_types.h` (giao thức v2), `sensor_node/src/main.cpp`, `gateway/src/espnow_rx.cpp`. Node phát `PairReq`
  broadcast lần lượt trên kênh 1..13; gateway trả `PairAck` unicast, **địa chỉ nguồn của khung chính là MAC cần dùng** (MAC AP hoặc STA
  tùy chế độ). `gw_mac.h` còn lại chỉ là khóa tùy chọn.
- **Tác dụng:** hết bước chép MAC; đúng MAC ở cả hai chế độ; xem thêm P2-1 và P2-2.
- **Ảnh hưởng:** **giao thức v2 không tương thích với node/gateway bản cũ**: nạp lại cả hai. Gói cảm biến lớn hơn (34 byte).

### P0-6. Chân cảm biến và cảm biến chưa nối
- **Đã sửa:** `sensor_node/include/pins.h`: `LIGHT_PIN`, `TRIG_PIN`, `ECHO_PIN` đặt được bằng `-D` trong `platformio.ini`; `#error` nếu
  `LIGHT_PIN` thuộc ADC2 (GPIO11..20, xung đột Wi-Fi); `#warning` khi còn `-1`. Node gửi cờ `FLAG_LIGHT`/`FLAG_DIST` cho biết cảm biến
  nào thật sự được nối.
- **Tác dụng:** không thể lỡ chọn chân ADC2; gateway hiện `no_sensor` thay vì coi `-1` là dữ liệu (trước đây gây "thiếu sáng" giả
  và `idle_long` giả).
- **Ảnh hưởng:** **bạn phải điền 3 số chân** theo cổng Grove đang cắm (tôi không biết sơ đồ cổng của YoloUNO nên để `-1`).
  Siêu âm V3 là module 3.3 V (theo trang OhStem) nên bỏ lưu ý chia áp; vẫn nên đo điện áp VCC của cổng Grove.

### P0-7. Ánh sáng: thang phần trăm đã hiệu chỉnh
- **Vấn đề:** ngưỡng `LIGHT_LOW=1000/LIGHT_HIGH=3000` là số giả định trên ADC thô; không biết chiều đo của module quang trở; không có lux.
- **Đã sửa:** `config.h/.cpp`, `levels.cpp`: ánh sáng = 0..100 % giữa hai điểm hiệu chỉnh (mức tối, mức sáng). Chiều đo tự suy ra từ hai điểm
  nên module nào cũng đúng. Node đọc ADC 8 lần rồi lấy trung bình. Có nút hiệu chỉnh trên web và RPC `calibrate`
  (`dark`, `bright`, `distance`, và `reset_light`, xem P3-1).
- **Tác dụng:** ngưỡng "tối/chói" có nghĩa và đổi được; không phụ thuộc phân cực của module.
- **Ảnh hưởng:** cần hiệu chỉnh một lần. Đây là thang tương đối, **không phải lux**; báo cáo phải nói rõ (hoặc đối chiếu với app đo lux).
  Telemetry có thêm `light_pct`; `light` thô vẫn còn.

### P0-8. Dashboard N06 chạy được khi không có internet
- **Vấn đề:** nạp Chart.js từ CDN. Khi laptop nối vào AP của gateway (192.168.4.1) không có internet, `Chart` không tồn tại và cả script chết.
- **Đã sửa:** `dashboard/index.html` tự vẽ biểu đồ bằng `<canvas>`, không dùng thư viện ngoài; có khoảng trống trên biểu đồ khi node offline.
- **Tác dụng:** demo được ở chế độ AP.
- **Ảnh hưởng:** biểu đồ đơn giản hơn Chart.js (không có tooltip).

### P0-9. README đúng sự thật
- **Đã sửa:** `README.md` bỏ câu "unit-tested on a PC" (repo không có test nào), ghi rõ trạng thái build/chạy thật.

---

## 2. P1: điểm số và độ đúng đắn

### P1-1. Web server T07 đủ chức năng theo đặc tả F06
- **Vấn đề:** chỉ có hiển thị, hai nút LED vô nghĩa và cấu hình Wi-Fi; thiếu chế độ tự động, ngưỡng, bật/tắt cảnh báo.
- **Đã sửa:** `gateway/src/mainserver.cpp` (trang tĩnh trong PROGMEM, dữ liệu tải qua JS): bật/tắt **chế độ tự động**, bật/tắt **cảnh báo**,
  sửa **ngưỡng**, **hiệu chỉnh** (tối/sáng/khoảng cách nền), thống kê liên kết node, nạp OTA. Ở chế độ tự động LED1 = môi trường cần
  chú ý/kém, LED2 = phòng có hoạt động; chế độ tay thì hai nút điều khiển LED.
- **Tác dụng:** T07 có điều khiển thật (1.0 điểm trước đây rủi ro); trang gọn hơn nhiều và bớt tốn RAM (không ghép chuỗi lớn).
- **Ảnh hưởng:** `/toggle` và `/connect` đổi từ **GET sang POST**; mật khẩu Wi-Fi không còn nằm trong URL. Nếu đặt `WEB_PASS`
  thì các trang và thao tác ghi cần đăng nhập Basic (`/sensors`, `/events` vẫn mở để dashboard đọc).

### P1-2. Một nguồn ngưỡng duy nhất, đổi được lúc chạy
- **Vấn đề:** ngưỡng nằm trong `#define`, lệch đặc tả (đặc tả 22–28 °C và 40–70 %; code 30/35/40 °C và 30–60 %); firmware không đọc
  attribute nào dù README nói ngưỡng sửa được từ CoreIOT; RuleChain có bộ ngưỡng riêng.
- **Đã sửa:** `config.h/.cpp`: một struct `Config` lưu trong NVS, kiểm tra khoảng giá trị và thứ tự (không nhận cả bản vá nếu sai).
  Nhận từ web, từ **shared attributes** của CoreIOT (khi kết nối và khi có thay đổi) và RPC `setConfig`; gateway gửi giá trị đang áp dụng
  lại lên client attributes. Giá trị mặc định theo đặc tả: tốt 22–28 °C, cảnh báo > 30, nguy hiểm 35; độ ẩm tốt 40–70, nguy hiểm 85.
- **Tác dụng:** hết lệch giữa web, firmware, RuleChain và đặc tả; hiệu chỉnh theo phòng thật mà không cần nạp lại.
- **Ảnh hưởng:** **phân loại môi trường thay đổi so với bản cũ** (ví dụ 29 °C giờ là "chú ý"). Mức nguy hiểm hạ từ 40 xuống 35 °C
  nên dễ tạo ra khi demo. Phòng ẩm (trên 70 %) sẽ luôn "chú ý": hãy chỉnh `h_humid` theo phòng.

### P1-3. OTA (T14), mục điểm lớn nhất
- **Vấn đề:** chưa có.
- **Đã sửa:**
  - `gateway/src/ota.cpp`: OTA qua CoreIOT theo giao thức firmware MQTT của ThingsBoard (nhận `fw_*`, tải từng khối 4 KB, kiểm tra **SHA256**,
    báo `fw_state` DOWNLOADING → DOWNLOADED → VERIFIED → UPDATING → UPDATED/FAILED, báo `current_fw_version` sau khi khởi động lại).
  - `mainserver.cpp`: `/update` nạp firmware gateway từ trang web; `/update_node` chuyển firmware cho node qua ESP-NOW (dừng-chờ, từng
    khung 200 byte, CRC32 + kiểm tra ảnh trên node).
  - `common/ota_guard.h`: **rollback theo số lần khởi động**: ảnh mới phải chạy 60 s (gateway) / 30 s (node) mới được xác nhận; hỏng thì lần khởi
    động thứ 3 quay về ảnh cũ. (Core Arduino không bật rollback của IDF nên phải tự làm.)
- **Tác dụng:** đáp ứng yêu cầu "kiểm tra phiên bản, xác nhận firmware mới hoạt động, khôi phục khi lỗi" cho cả hai board.
- **Ảnh hưởng:** gói trên CoreIOT phải đặt tiêu đề `smart-classroom-gw`, checksum **SHA256** (thuật toán khác bị từ chối chứ không nạp mù).
  Bộ đệm MQTT tăng lên 4.6 KB. **Chưa thử trên phần cứng và CoreIOT thật.**

### P1-4. AI: dữ liệu và đánh giá trung thực hơn
- **Vấn đề:** chia tập ngẫu nhiên trên dữ liệu trung bình trượt 10 mẫu làm độ chính xác cao giả; chuẩn hóa dùng cả tập test; baseline chỉ có 3 lớp;
  nhãn có dấu cách làm baseline bị bỏ qua im lặng; 10 mẫu đầu mỗi lần thu còn lẫn trạng thái cũ.
- **Đã sửa:** `ai/collect_serial.py`: thêm cột `session`, bỏ `--skip` mẫu khởi động (mặc định 10), cấm nhãn có dấu cách.
  `ai/train.py`: chia theo **phiên** (khi mỗi lớp có ít nhất 3 phiên) hoặc theo **khối thời gian có khoảng đệm**; MEAN/STD chỉ tính trên tập huấn luyện;
  baseline có đủ Hot/HighHumidity/LowLight/Normal; báo cáo ghi cách chia, số mẫu độc lập ước tính.
  Đặc trưng ánh sáng là `light_pct` (độc lập chiều đo). `tinyml.cpp` không suy luận khi node offline hoặc thiếu cảm biến.
- **Tác dụng:** con số độ chính xác trong báo cáo có ý nghĩa; so sánh AI với luật ngưỡng công bằng (T04/T05).
- **Ảnh hưởng:** định dạng CSV đổi (`light` là %, thêm `session`) nên **dữ liệu cũ không dùng được**; cần thu lại, mỗi lớp ≥ 3 phiên.
  `train.py` mới chỉ kiểm tra cú pháp (máy này chưa có TensorFlow/pandas).

### P1-5. Phát hiện node mất kết nối
- **Vấn đề:** node chết thì gateway vẫn gửi số liệu cũ lên CoreIOT và báo online.
- **Đã sửa:** `global.cpp`, `espnow_rx.cpp`, `internet_task.cpp`: quá 10 s không có gói thì `node_online=false`, `env=unknown`, `room=node_offline`;
  telemetry **bỏ** các khóa cảm biến; cửa sổ trung bình được xóa khi node trở lại; AI tạm dừng; dashboard hiện cảnh báo và để trống biểu đồ.
- **Tác dụng:** không còn hiển thị số liệu cũ như số mới; RuleChain có luật `NODE_OFFLINE`.
- **Ảnh hưởng:** khi offline, widget CoreIOT sẽ giữ giá trị cuối kèm mốc thời gian cũ.

### P1-6. Phát hiện hiện diện chính xác hơn
- **Vấn đề:** hiện diện tính từ khoảng cách **trung bình 20 s** nên người đi ngang bị che mất, trạng thái `unstable` gần như không bao giờ xảy ra;
  ngưỡng cố định 100 cm; "không có echo" bị coi như "xa".
- **Đã sửa:** node lấy mẫu khoảng cách mỗi 250 ms (mỗi mẫu là trung vị 3 lần đo) và gửi **trung vị + nhỏ nhất** của cửa sổ 2 s; gateway dùng
  giá trị nhỏ nhất so với **khoảng cách nền hiệu chỉnh** trừ biên (có ngưỡng cố định dự phòng). "Không echo" chỉ là "không có bằng chứng", không phải "ở xa".
- **Tác dụng:** bắt được người đi ngang; `unstable` có thể xảy ra; ít nhiễu hơn.
- **Ảnh hưởng:** cần bấm "Đặt khoảng cách nền" khi phòng trống và hướng cảm biến vào một vùng cố định. Góc đo 30° của module khá rộng nên dễ thu
  cả đồ vật hai bên.

### P1-7. Wi-Fi được lưu
- **Đã sửa:** `mainserver.cpp`: lưu SSID/mật khẩu vào NVS **sau khi kết nối thành công**; khởi động lại thì tự nối lại router. Nút BOOT: nhấn = về AP,
  giữ 3 giây = xóa Wi-Fi đã lưu. Mất router giữa chừng thì tự chờ và kết nối MQTT lại (`isWifiConnected` giờ là `volatile`).
  Luồng nhập Wi-Fi trên trang `/settings` được làm lại ở P3-2.
- **Tác dụng:** mất điện không phải nhập lại; demo OTA/CoreIOT bớt rủi ro.
- **Ảnh hưởng:** AP không còn xuất hiện sau khi khởi động nếu đã lưu Wi-Fi; muốn quay lại AP thì nhấn BOOT.

### P1-8. Giảm độ trễ do lọc hai lần
- **Đã sửa:** `pins.h`: `EMA_ALPHA` 0.2 → 0.5 (cộng trung bình 10 mẫu ở gateway, đáp ứng bậc thang từ khoảng 30–40 s xuống khoảng 12 s).
- **Ảnh hưởng:** số liệu nhiễu hơn một chút; **dữ liệu AI phải thu lại** sau thay đổi này.

### P1-9. Công tắc "cảnh báo" có hiệu lực với cả RuleChain
- **Vấn đề:** `setAlerts` chỉ chặn khóa `alert` của firmware; RuleChain vẫn tạo alarm và gửi thông báo.
- **Đã sửa:** telemetry luôn có `alerts_enabled`; README CoreIOT hướng dẫn thêm `msg.alerts_enabled !== false &&` vào mọi luật.
- **Ảnh hưởng:** phải chỉnh các luật trong CoreIOT theo hướng dẫn.

### P1-10. Ghi nhận sự kiện ở gateway (N06 "detect + record")
- **Vấn đề:** dashboard chỉ ghi sự kiện khi trang đang mở, bằng localStorage.
- **Đã sửa:** `events.h/.cpp`: gateway lưu 48 sự kiện gần nhất (nhiệt độ, độ ẩm, ánh sáng, môi trường, phòng, AI, node) kèm giá trị cảm biến, trả qua `GET /events`.
  Dashboard lấy về, đổi giờ hoạt động của gateway sang giờ thực, lưu vào trình duyệt và xuất CSV (có dấu nháy kép đúng chuẩn).
- **Tác dụng:** đóng trang vẫn không mất sự kiện; có đủ giá trị cảm biến cho tệp `events.csv`.
- **Ảnh hưởng:** log nằm trong RAM nên mất khi gateway mất điện; bản đã sao chép vào trình duyệt thì còn.

---

## 3. P2 và P3: độ bền, chất lượng báo cáo, cập nhật sau đợt đầu

| Mục | Vấn đề | Đã sửa | Tác dụng | Ảnh hưởng |
|---|---|---|---|---|
| P2-1 Dò kênh nhanh | Node chỉ đổi kênh sau 5 lần lỗi liên tiếp, tệ nhất khoảng 130 s | Ghép cặp lại bằng broadcast trên cả 13 kênh (~2 s); gateway đổi MAC khi chuyển AP ↔ STA cũng được xử lý | Chuyển AP ↔ router mất dữ liệu khoảng 2–10 s thay vì tối đa 130 s | Cần phát sóng thêm khi ghép lại |
| P2-2 Lọc nguồn | Ai gửi gói đúng kích thước cũng lọt vào | Chỉ nhận gói từ MAC đã ghép; ghép cặp cần `ESPNOW_PAIR_KEY`; MAC lạ bị trả `NACK` (giới hạn 1 lần/giây); MAC node lưu vào NVS | Máy khác trong lab không chen vào được | **Nội dung gói vẫn không mã hóa** và không chống phát lại; đổi `ESPNOW_PAIR_KEY` theo nhóm |
| P2-3 RSSI thật | `rssi` gửi đi là RSSI gateway–router, không phải chất lượng liên kết ESP-NOW | Đọc RSSI từ khung ESP-NOW (chế độ promiscuous, chỉ khung quản lý) → `link_rssi` | Có số liệu liên kết thật cho báo cáo | `rssi` vẫn là gateway–router. Chưa thử trên phần cứng; có công tắc `ENABLE_RSSI_SNIFFER` trong `espnow_rx.cpp` |
| P2-4 Lỗi nhỏ | `snprintf` có thể tràn bộ đệm; `alert` mất nếu publish lỗi; thống kê mất gói bị xóa khi node reset; `light=-1` gây cảnh báo giả | JSON dựng bằng ArduinoJson có kiểm tra độ dài; `alert` được gửi lại ở chu kỳ sau; tổng nhận/mất giữ nguyên khi node reset (gói trùng bị bỏ); `light` vắng mặt khi chưa nối cảm biến | Số liệu đáng tin hơn | Telemetry có thể thiếu khóa `light`/`distance` |
| P2-5 Đo độ trễ | Không có cách đo | Node in `[LAT]` (thời gian từ lúc gửi đến ACK tầng MAC, tỉ lệ lỗi, min/avg/max); `tools/parse_logs.py` gom log thành bảng Markdown | Có số liệu cho Chương 4 | ACK tầng MAC không phải độ trễ đầu-cuối tới dashboard; cái đó vẫn phải đo tay |
| P2-6 Tài liệu | Thiếu bảng F-ánh xạ T, thiếu hướng dẫn OTA/RPC | `docs/FEATURES.md`, `docs/EVIDENCE.md`, `coreiot/README.md` cập nhật (khóa telemetry, shared attributes, RPC, OTA, luật mới) | Khớp mẫu báo cáo | JSON export dashboard/RuleChain **chưa có**, phải xuất từ CoreIOT sau khi dựng |
| P2-7 Bảo mật mức lab | Mật khẩu AP cố định, `/connect` không xác thực | `AP_PASS`/`WEB_PASS` trong `secrets.h`; Basic auth cho trang và thao tác ghi; Wi-Fi qua POST | Giảm nguy cơ ở phòng lab chung | `WEB_PASS` mặc định để trống (không bảo vệ) cho dễ demo |

### P3. Cập nhật sau đợt đầu (khi chạy thử và gộp nhánh)

#### P3-1. Hiệu chỉnh ánh sáng: nút đặt lại và dòng trạng thái
- **Vấn đề:** hai mốc mặc định là tối = 0, sáng = 4095 (giả định ADC càng cao càng sáng). Nếu chỉ bấm "Đặt mức TỐI" với module có ADC **giảm** khi sáng hơn,
  mọi ánh sáng mạnh hơn mốc tối cho số âm và bị cắt về 0 %: ánh sáng hiện 0 % mãi và không có cách quay lại trạng thái đầu.
- **Đã sửa:** `config.h/.cpp`: `cfgResetLightCalib()` đưa hai mốc về 0 và 4095. `mainserver.cpp`: nút **↺ Đặt lại hiệu chỉnh ánh sáng**
  (`POST /api/calibrate?what=reset_light`), thêm dòng trạng thái cạnh hai mốc ("chưa hiệu chỉnh", "mới đặt một mức", "đã hiệu chỉnh đủ hai mức") và
  lời nhắc phải đặt cả hai mức. `internet_task.cpp`: RPC `calibrate` nhận thêm `"reset_light"`.
- **Tác dụng:** thoát được tình trạng kẹt 0 % hoặc 100 %; nhìn thấy ngay hiệu chỉnh đã đủ chưa.
- **Ảnh hưởng:** sau khi đặt lại phải hiệu chỉnh lại cả hai mức. Nút TỐI phải bấm lúc **che kín**, nút SÁNG lúc **sáng hơn mức phòng bình thường**
  (nếu bấm SÁNG đúng ánh sáng phòng thì phòng luôn là 100 %, vượt ngưỡng "Chói trên" 90 % và báo chói liên tục). Số hiển thị là trung bình 10 mẫu nên
  đợi khoảng 20 giây trước khi bấm và trước khi đọc.

#### P3-2. Kết nối Wi-Fi trên trang `/settings` hiện được kết quả
- **Vấn đề:** bấm Kết nối thì gateway chuyển sang STA và **tắt ngay Wi-Fi của chính nó**; điện thoại/laptop mất kết nối nên trang đứng ở "Connecting...." dù thành công hay thất bại;
  không biết lý do khi thất bại; hạn chờ 10 giây quá ngắn cho router chậm.
- **Đã sửa:** `mainserver.cpp`:
  - Thử router ở chế độ **AP+STA** (AP vẫn bật). Thêm `GET /wifi_status` trả `state` (`connecting|connected|failed|ap`), `reason`, `ip`, `ssid`.
    Trang hiện ⏳ đang kết nối, ✅ thành công kèm **STA IP address** và link `http://smartclassroom.local/`, hoặc ❌ thất bại kèm lý do.
  - Lý do lấy từ mã ngắt kết nối của Wi-Fi driver (sai mật khẩu, không thấy mạng, router từ chối...), cũng in trên Serial: `[WIFI] disconnected, reason=N`.
  - Hạn chờ 20 giây. Thành công: AP giữ thêm khoảng 25 giây (`AP_GRACE_MS`) để trang đọc được kết quả rồi tắt, chỉ còn STA, ESP-NOW và mDNS được khởi tạo lại.
    Thất bại: bỏ phần STA, **không khởi động lại AP** nên máy đang nối vẫn giữ kết nối.
  - mDNS `smartclassroom.local`; quét mọi kênh và chọn router sóng mạnh nhất; `WiFi.persistent(false)` (thông tin Wi-Fi do `saveWifi()` lưu).
- **Tác dụng:** biết ngay kết nối được hay không và vì sao; vào trang gateway sau khi nối router không cần dò IP.
- **Ảnh hưởng:** khi nối router, AP có thể phải đổi sang kênh của router nên máy đang nối vào AP có thể rớt vài giây (trang tự thử lại khoảng 40 giây).
  `smartclassroom.local` cần hệ điều hành hỗ trợ mDNS. ESP32-S3 chỉ bắt được **2.4 GHz, WPA2 thường**: mạng 5 GHz, WPA3-only, WPA2-Enterprise hoặc mạng
  bắt đăng nhập qua trình duyệt (Wi-Fi trường) sẽ thất bại. **Chưa thử trên board thật**; JavaScript của trang chỉ qua kiểm tra cú pháp.

#### P3-3. AI: dữ liệu mô phỏng và đánh giá chéo (bạn Ngan)
- **Thêm:** `ai/gen_synthetic.py` (sinh `data/sensor_data_synthetic.csv`: 5 lớp x 5 phiên x 200 dòng = 5000 dòng, có làm mượt trung bình trượt 10 mẫu),
  `ai/cv_eval.py` (đánh giá chéo giữ lại từng phiên, dùng scikit-learn, không cần TensorFlow), `ai/report.txt` (kết quả `train.py`), và `train.py` đổi hằng `CSV` sang file mô phỏng.
- **Tác dụng:** chạy thử toàn bộ pipeline huấn luyện khi chưa có cảm biến.
- **Ảnh hưởng:** **đây không phải dữ liệu đo thật nên con số độ chính xác không được đưa vào báo cáo như kết quả của hệ thống.** `ai/report.txt` đang là kết quả trên dữ liệu mô phỏng
  (độ chính xác kiểm thử 0.596, thấp hơn luật ngưỡng 0.800). Khi có dữ liệu thật phải đổi `CSV` về
  `data/sensor_data.csv` trong `train.py` và chạy lại. `classroom_model.h` và `model_meta.h` chưa nằm trong repo, nên gateway vẫn hiện `no-model` cho tới khi bạn sinh và build lại.

#### P3-4. Kho mã
- `ai/.venv` (môi trường Python ảo, 450 file khoảng 7 MB) bị commit nhầm trong `25eb81f`; đã bỏ khỏi git và thêm `.venv/` vào `.gitignore`. Lịch sử cũ vẫn còn bản đó.

---

## 4. Tổng hợp những thay đổi không tương thích ngược

1. **Giao thức ESP-NOW v2**: nạp lại cả node lẫn gateway.
2. **Bảng partition mới**: nạp bằng USB một lần cho cả hai board.
3. **AI**: định dạng CSV, đặc trưng ánh sáng (`light_pct`) và bộ lọc EMA đều đổi, nên phải **thu lại dữ liệu** và huấn luyện lại.
4. **Ngưỡng mặc định** đổi theo đặc tả; mô tả `env`, `room` có giá trị mới (`unknown`, `node_offline`, `no_sensor`).
5. **API web**: `/toggle` và `/connect` là POST; `/sensors` thêm nhiều trường (`light_pct`, `node_online`, `rx`, `lost`, `link_rssi`, `fw`...); thêm `/events`, `/api/config`, `/api/calibrate` (`dark|bright|distance|reset_light`), `/wifi_status`, `/update`, `/update_node`.
6. **Telemetry**: thêm `light_pct`, `node_online`, `alerts_enabled`, `auto_mode`, `fw_version`, `loss_pct`, `link_rssi`, `node_fw`; khóa cảm biến vắng mặt khi node offline.
7. **`secrets.h`** có thêm `AP_SSID`, `AP_PASS`, `WEB_USER`, `WEB_PASS`.

## 5. Đã kiểm chứng và chưa kiểm chứng

| Đã làm | Chưa làm (cần bạn kiểm tra trên phần cứng) |
|---|---|
| Biên dịch `sensor_node` và `gateway` thành công (PlatformIO, core 2.0.14); nhánh TinyML biên dịch với model giả | Chạy trên board thật: ghép cặp, đổi kênh AP ↔ STA, mất gói, RSSI promiscuous |
| `tools/parse_logs.py` chạy đúng trên log mẫu; `train.py`/`collect_serial.py` qua kiểm tra cú pháp; JavaScript của các trang web qua `node --check` | `train.py` chưa chạy trên máy này (thiếu TensorFlow/pandas); bạn Ngan đã chạy trên **dữ liệu mô phỏng** (`ai/report.txt`), chưa có dữ liệu thật và chưa có model trong repo |
| | OTA qua CoreIOT, OTA web, relay OTA sang node, rollback: chưa thử |
| | Giao diện web, luồng Wi-Fi AP+STA mới (P3-2) và dashboard chưa mở với firmware thật |
| | Giao thức MQTT/RPC/attributes chưa thử với CoreIOT thật (theo tài liệu ThingsBoard) |

## 6. Việc bạn cần làm tiếp
1. Điền `LIGHT_PIN`, `TRIG_PIN`, `ECHO_PIN` (ADC1 cho ánh sáng) và copy `secrets.h.example` thành `secrets.h` (token, `AP_PASS`).
2. Nạp USB cả hai board, theo thứ tự trong `README.md`, rồi **hiệu chỉnh** ánh sáng và khoảng cách nền.
3. Thu dữ liệu AI: mỗi lớp ≥ 3 phiên, nhãn không có dấu cách; chạy `train.py`.
4. Dựng dashboard và RuleChain trên CoreIOT theo `coreiot/README.md`, xuất JSON vào `coreiot/`.
5. Quay minh chứng theo `docs/EVIDENCE.md`; ghi phạm vi dùng AI trong báo cáo; mỗi thành viên có commit riêng (kho đã có commit của nhiều người; kiểm tra lại cho mọi thành viên trước khi nộp).

## 7. Giới hạn còn lại
- Gói ESP-NOW không mã hóa, không chống phát lại; khóa ghép cặp chỉ xác thực lúc ghép.
- Siêu âm V3: trang OhStem ghi 3–200 cm ở phần mô tả và 3–400 cm ở bảng thông số; code dùng 3–200 cm, cần đo lại.
- Chế độ AP rồi STA của LAB4 vẫn giữ: khi nối router thành công AP tắt sau khoảng 25 giây (trong lúc thử và 25 giây đó dùng AP+STA, xem P3-2). Muốn có cả hai lâu dài phải đổi thiết kế.
- Thang ánh sáng là phần trăm, không phải lux.
- Log sự kiện trong RAM, không lưu bền.
