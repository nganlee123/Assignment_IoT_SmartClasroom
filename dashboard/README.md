# SmartClass dashboard riêng — N06

Dashboard dùng CoreIOT làm nguồn dữ liệu chính, nhận diện gateway bằng Device ID thay vì IP LAN. Chỉ phần `dashboard/` được thay đổi; firmware hiện tại tiếp tục gửi dữ liệu như trước.

## Chạy

Cần Python 3.10 trở lên. Chỉ dùng thư viện chuẩn có sẵn trong Python; không cần Node.js, pip, Flask hay package khác. JavaScript giao diện chạy sẵn trong trình duyệt.

1. Mở `dashboard/config.json` và điền `deviceId` cùng `username` (tài khoản CoreIOT). `host` mặc định là `https://app.coreiot.io`. Chỉ lưu ba trường này, không thêm password hoặc token.
2. Chạy từ thư mục gốc project:

```powershell
python dashboard/server.py
```

3. Nhập mật khẩu CoreIOT khi terminal hỏi (ẩn ký tự), sau đó mở http://127.0.0.1:8080. Web tự nhận dữ liệu, không có form đăng nhập/kết nối. Không cần sao chép JWT.

File mẫu `config.example.json` được giữ trong repository; `config.json` là cấu hình cá nhân được Git bỏ qua. Nếu clone mới chưa có file cá nhân, sao chép file mẫu thành `config.json`. Các trường còn trống sẽ được báo trước khi hỏi mật khẩu.

Ví dụ cấu hình (thay bằng thông tin thật của nhóm):

```json
{
  "host": "https://app.coreiot.io",
  "deviceId": "UUID-thiet-bi-tren-CoreIOT",
  "username": "tai-khoan-coreiot@example.com"
}
```

Có thể chọn file khác bằng `python dashboard/server.py --config dashboard/config.json`. File cấu hình mặc định luôn nằm cạnh `server.py`, không phụ thuộc thư mục terminal hiện tại.

Mở http://127.0.0.1:8080 (không mở trực tiếp file HTML). Giữ terminal đang chạy để tiếp tục giám sát, nhấn Ctrl+C để dừng. Đổi cổng bằng `python dashboard/server.py --port 8081` hoặc biến môi trường `DASHBOARD_PORT`. Nếu đang đứng trong thư mục `dashboard`, chạy `python server.py`.

Device ID là UUID tại trang chi tiết thiết bị CoreIOT, không phải IP gateway hay device access token MQTT. Tài khoản cần quyền đọc thiết bị. Mật khẩu chỉ nhập qua terminal tương tác; nếu terminal không hỗ trợ ẩn ký tự, server yêu cầu chạy lại trong terminal phù hợp.

Mật khẩu không lưu vào file; Python gọi `/api/auth/login` để lấy JWT và refresh token, chỉ giữ các token trong RAM server. Trình duyệt không nhập, lưu hoặc gửi thông tin đăng nhập CoreIOT. Server tự làm mới JWT bằng refresh token khi có thể; nếu phiên không còn gia hạn được, chạy lại Python và nhập mật khẩu. API web chỉ đọc `/api/snapshot`, không có form hoặc API đổi tài khoản. Muốn đổi thiết bị/tài khoản, dừng server bằng Ctrl+C, sửa file cấu hình rồi chạy lại. Server chỉ lắng nghe trên máy local; không được thiết kế để public trực tiếp lên Internet. Các lỗi HTTP giữ chi tiết API và lý do CoreIOT trả về, đồng thời che thông tin bí mật.

## Dữ liệu và cấu hình

- Latest telemetry và lịch sử lấy qua API tương thích ThingsBoard của CoreIOT; server đọc lại mỗi khoảng 5 giây sau khi hoàn tất lượt trước. Firmware hiện gửi khoảng 10 giây/lần.
- Số liệu cảm biến là giá trị board đã gửi (trung bình tối đa 10 mẫu), không phải mẫu tức thời. Dùng timestamp của telemetry để vẽ biểu đồ, không tạo mẫu giả theo mỗi lần web refresh.
- Sau 45 giây không có telemetry mới, hoặc node báo offline, các thẻ số liệu hiện `—`. Mỗi key cảm biến cần timestamp cùng frame với `node_online` (sai lệch tối đa 1 giây) để không dùng giá trị cũ của cảm biến đã tháo. API truy cập được không đồng nghĩa gateway/ESP-NOW đang online.
- `CLIENT_SCOPE`: cấu hình board báo đã áp dụng gần nhất, có thời gian báo. `SHARED_SCOPE`: cấu hình mong muốn. Hiển thị riêng khi khác nhau hoặc chưa có xác nhận. Khớp giá trị không chứng minh board hiện online. Dashboard chỉ đọc cấu hình, không tự ghi xuống board.
- Tên gateway lấy từ label/name của thiết bị; định danh và nhật ký dùng cặp CoreIOT host + Device ID. Đổi IP gateway không cần cấu hình lại web. Tên hiển thị được lấy khi kết nối; kết nối lại nếu đổi tên trên CoreIOT.

## Detect / record và lịch sử

Server dashboard tự phát hiện trạng thái đầu tiên quan sát được và các chuyển trạng thái của `temp_level`, `hum_level`, `light_level`, `room`, `env`, `ai`, `node_online` trong telemetry. Không tự tính lại ngưỡng từ số đo vì firmware có hysteresis. Trạng thái đầu tiên ghi rõ là **ghi nhận ban đầu**, không khẳng định vừa xảy ra chuyển trạng thái. Sau khoảng trống quá 45 giây, bắt đầu lại mốc quan sát; không suy diễn một chuyển trạng thái xuyên khoảng trống.

Nhật ký lưu tại `dashboard/.data/events.json`, ghi file tạm rồi đổi tên. Tối đa 10.000 bản ghi trên server; web và CSV lấy 1.000 bản ghi mới nhất của thiết bị đang chọn, bảng hiện tối đa 50 bản ghi sau lọc. Dữ liệu cũ trong LocalStorage của bản local không bị xóa, cũng không tự nhập vào lịch sử CoreIOT vì chưa xác định được Device ID tương ứng.

Đóng tab không dừng ghi nhận nếu server vẫn chạy và còn phiên CoreIOT hợp lệ. Khi server dừng, không có tiến trình giám sát; lần kết nối sau tái dựng chuyển trạng thái từ lịch sử cloud còn lưu: lần đầu tối đa 1 giờ, các lần sau tối đa 24 giờ kể từ thời điểm hiện tại. Quá cửa sổ này, hoặc cloud đã xóa lịch sử, có thể thiếu sự kiện. Truy vấn phân trang ASC, tối đa 24.000 mẫu/key/lượt; nếu vượt giới hạn sẽ báo lỗi đồng bộ và không đánh dấu đã đọc hết.

Đây là **nhật ký phát hiện bởi ứng dụng từ telemetry**, không phải bản sao đầy đủ `/events` của gateway và không phải danh sách alarm RuleChain. Các trạng thái đổi qua lại giữa hai lần gửi cloud có thể không được quan sát. Không ghi lại mẫu cảm biến cũ vào sự kiện offline. Không tự tạo sự kiện cảnh báo chỉ vì trình duyệt mất kết nối.

Nhật ký dùng chung giữa các tab truy cập cùng server đã kết nối từ terminal. Không tự đồng bộ file nhật ký giữa nhiều máy chạy server khác nhau, không ghi event mới lên CoreIOT. Nếu cần kho sự kiện chung trên cloud, cần bổ sung lưu alarm/event phía CoreIOT và xác minh quyền ghi trước khi triển khai.

## Kiểm tra

```powershell
python -m unittest discover -s dashboard/tests -p "test_*.py" -v
```

Kiểm thử dùng API giả lập, không dùng thông tin tài khoản thật. Để nghiệm thu cần kết nối tài khoản CoreIOT của nhóm và kiểm tra: tên/ID, số liệu và timestamp, đổi shared attributes rồi chờ client attributes phản hồi, vượt ngưỡng/phục hồi, node offline, đổi IP gateway, đóng tab/mở lại và khởi động lại server.

API cần quyền đọc `GET /api/device/{id}`, `/api/plugins/telemetry/DEVICE/{id}/values/timeseries`, `/values/attributes/CLIENT_SCOPE`, `/values/attributes/SHARED_SCOPE`. Server đăng nhập qua `POST /api/auth/login`, làm mới phiên qua `/api/auth/token`, rồi gửi JWT qua header `X-Authorization: Bearer ...`. JWT hợp lệ nhưng không có quyền đọc thiết bị sẽ nhận HTTP 403. Xác minh tương thích với phiên bản CoreIOT thực tế. Tham chiếu: [ThingsBoard REST API](https://thingsboard.io/docs/reference/rest-api/) và [Kết nối và gửi dữ liệu CoreIOT](https://coreiot.io/docs/ket-noi-va-gui-du-lieu/).
