# B61 – COM4 Web Server (Wi-Fi Only)

## Phạm vi và nguồn
Project đầy đủ PlatformIO, ghép `ESP32_Gateway_Bai60_2.zip` với bản vá người dùng gửi `B60_3_cap_nhat_COM4(1).zip`, rồi sửa B61. Firmware mục tiêu 1.8.0. Device ID vẫn lấy từ eFuse MAC, không hardcode ID.

COM4 chỉ đóng vai trò nguồn dữ liệu: không khởi tạo UART2/I2C/SPI, không mở UDP nhận 5001 và không phản hồi discovery 5002. Nhờ vậy Pi4 không nhận COM4 là đích truyền mới. Serial USB 115200 vẫn dùng để debug. Giữ lệnh B59 gửi UDP lên Pi4 để kiểm thử tùy chọn, không tự retry. Giữ Web User/Debug không khóa, giao thức TCP `SUBMIT <HEX>\n` đến 192.168.50.2:50051 và phản hồi hàng đợi B60.3. HEX chỉ là encoding của giao thức cũ 1–16 byte, chưa phải thiết kế truyền firmware lớn.

B61 chưa quản lý filesystem, chưa OTA, chưa gửi file lớn, chưa phản hồi kết quả ECU lên Web. Debug hiển thị heap, flash, RSSI, số liệu TCP SUBMIT; dung lượng filesystem khả dụng chưa đo. Không đưa Web không xác thực ra Internet hoặc mạng không tin cậy.

## Build và upload trên Windows PowerShell
Giải nén thành một thư mục mới, không ghi đè project B60.3 đang hoạt động. Mở PowerShell ở thư mục chứa platformio.ini. Đóng Serial Monitor trước khi upload.

```powershell
& "$env:USERPROFILE\.platformio\penv\Scripts\platformio.exe" run -e esp32dev
& "$env:USERPROFILE\.platformio\penv\Scripts\platformio.exe" run -e esp32dev -t upload --upload-port COM4
& "$env:USERPROFILE\.platformio\penv\Scripts\platformio.exe" device monitor -p COM4 -b 115200
```

Dùng chung bảng phân vùng 4 MiB đã sử dụng ở B60.3 (`partitions_b602.csv`); không cần erase flash toàn bộ. Nếu lỗi build, gửi log thay vì đổi framework hoặc phân vùng tùy ý. Phiên bản platform espressif32 vẫn để như project gốc; ưu tiên môi trường PlatformIO đã build B60.3 thành công.

## Kiểm thử
1. Pi4 chạy Hotspot PI4_GATEWAY và Gateway Core B60.2 như trước. COM4 chỉ cần USB cấp nguồn/debug, không nối GPIO tới Pi4.
2. Serial dự kiến có `ESP32 GATEWAY BAI 61 (WEB SOURCE / WIFI ONLY)`, firmware=1.8.0, `[ROLE]`, `[WIFI] CONNECTED IP=...`, `[WEB61] READY http://.../`.
3. Dùng IP thực tế từ Serial. Nếu subnet đổi, cập nhật host route Windows và policy routing/NAT Pi4 tương ứng như B60.3. PC không cần chuyển sang Wi-Fi Hotspot nếu đang truy cập qua Ethernet và Pi4 forwarding.
4. User Mode gửi HELLO_PI4 hoặc TEST_UART_01. Pi4 trả `WAITING_FOR_DESTINATION` và pending ID. Không coi đây là ACK từ COM8.
5. Debug mở trực tiếp, không nhập khóa. Kiểm tra nguồn dữ liệu, bộ nhớ, RSSI và số liệu TCP. HMI cũ có thể còn lưu tuyến COM4 từ phiên trước; chờ hết TTL/làm mới và không chọn COM4 làm đích. Không restart Core khi còn bản tin cần giữ vì hàng đợi có thể mất.
6. Sau khi COM8 sẵn sàng, kiểm thử Pi4 chuyển tiếp và xem ACK/HMI/Serial COM8.

## Kiểm tra đã thực hiện
`host_tests/RESULT.txt`: C++ host với stub HTTP/Wi-Fi; kiểm tra JavaScript syntax. Không phải build ESP32, không kiểm chứng phần cứng hay tốc độ. Có thể chạy lại trên máy có g++ và Node.js (lệnh trong host_tests/run.sh). Chưa có Xtensa/PlatformIO trong môi trường tạo ZIP này; chưa có file .bin đã biên dịch.
