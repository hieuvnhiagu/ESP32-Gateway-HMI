# B62 – COM4 Firmware File Manager (1.9.0)

Nền: B61_COM4_WebServer_WiFi_Only, giữ nguyên SSID, TCP SUBMIT đến Pi4 192.168.50.2:50051 và nhận hàng đợi 1–16 byte, không có downstream discovery. Không thay đổi COM8 1.8.1, Gateway Core B60.2 hoặc HMI.

## Nạp (Windows PowerShell, ở thư mục có platformio.ini)

```powershell
& "$env:USERPROFILE\.platformio\penv\Scripts\platformio.exe" run -e esp32dev
& "$env:USERPROFILE\.platformio\penv\Scripts\platformio.exe" run -e esp32dev -t upload --upload-port COM4
& "$env:USERPROFILE\.platformio\penv\Scripts\platformio.exe" device monitor -p COM4 -b 115200
```

Đọc IP từ `[WEB62] READY`. Máy tính dùng Ethernet qua Pi4; nếu dải Hotspot đã thay đổi cần cập nhật route, policy route và NAT. Không chạy erase_flash hoặc uploadfs. Giữ bảng phân vùng cũ. Mở Web với Ctrl+F5.

## Kiểm thử

1. Debug Mode > Quản lý file > Làm mới. Nếu SPIFFS mount thất bại, nút Khởi tạo chỉ được dùng khi chắc chắn không cần dữ liệu cũ. Khởi tạo sẽ format phân vùng SPIFFS, không tự format khi boot. Nếu có dữ liệu quan trọng, dừng lại để kiểm tra/sao lưu trước.
2. Tạo `ecu_config.txt`, xem/sửa, nhập `temperature=25` và `light=30`, lưu. Tải lại trang và mở lại file.
3. Tạo file nhị phân 64 KiB trên PC: `[IO.File]::WriteAllBytes((Join-Path (Get-Location) 'test64.bin'), [byte[]](0..65535 | ForEach-Object { $_ % 256 }))`. Upload, xem HEX (chỉ 256 byte đầu), SHA-256, download. Đối chiếu `Get-FileHash .\test64.bin -Algorithm SHA256` và file tải về. Không kích hoạt firmware từ file dữ liệu thử nghiệm này.
4. Đổi tên và xóa file thử, kiểm tra dung lượng. Khởi động lại COM4 và xác nhận file đã lưu vẫn còn. Không cần xóa Flash.
5. User Mode gửi `B62_TEST` đến Pi4. Chọn bản tin trong HMI, chuyển tiếp COM8 qua một giao thức đã kiểm chứng, đối chiếu ACK và Serial. Web mới chỉ xác nhận Pi4 nhận vào hàng đợi.

## Giới hạn thiết kế

- 896 KiB phân vùng SPIFFS thô; dung lượng khả dụng thực tế nhỏ hơn, xem số liệu khi mount. Giới hạn 640 KiB/file, tối đa 32 file, chỉnh sửa văn bản UTF-8 tối đa 16 KiB. Tên ASCII gồm chữ, số, dấu chấm/gạch dưới/gạch ngang, tối đa 24 ký tự, bắt đầu bằng chữ/số. Không ghi đè khi upload. Tạo file rỗng, sửa bằng textarea. File nhị phân không sửa trực tiếp trên Web.
- Đọc/ghi/hash theo bộ đệm 1024 byte. Upload báo tiến độ gửi từ trình duyệt, chỉ hoàn tất khi HTTP xác nhận. Tạm ghi rồi đổi tên; sửa văn bản giữ bản sao tạm và cố gắng khôi phục sau reset. SPIFFS không bảo đảm chống mọi lỗi mất nguồn; sao lưu dữ liệu quan trọng. Không tự gửi lại khi kết quả không rõ.
- B62 chỉ quản lý file cục bộ; User Mode vẫn gửi 1–16 byte. Firmware lớn hơn dung lượng cục bộ sẽ cần truyền luồng browser → COM4 → Pi4 trong B64. Chưa có OTA, chưa có cập nhật kết quả ECU về Web. SHA-256 là kiểm tra toàn vẹn, không phải xác thực chữ ký.
- HTTP trong mạng lab tin cậy, không khóa theo yêu cầu. Không đưa ra Internet. API file dùng marker cùng origin, không phải authentication. Một HTTP task xử lý lần lượt, giám sát tạm hoãn khi thao tác file. CPU % chưa đo, không giả lập số đo.

## Kiểm thử đã thực hiện

Xem `host_tests/RESULT.txt`. Các bài kiểm thử C++ dùng SPIFFS/HTTP/WiFi giả lập trên máy tính, hash OpenSSL và kiểm tra cú pháp JavaScript. Chưa build bằng Xtensa/PlatformIO, chưa nạp và chưa kiểm tra API trên thiết bị thật. Kết quả test host không thay thế nghiệm thu phần cứng.

## B62 fix SHA-256

Khắc phục lỗi build `mbedtls/sha256.h: No such file or directory` trên môi trường Arduino-ESP32 4.0.0 của người dùng. Thay header mbedTLS bằng `include/B62Sha256.h`, triển khai SHA-256 theo luồng bằng C++ chuẩn; `include/B62Files.h` vẫn đọc từng khối 1024 byte. Không thay đổi firmware version 1.9.0, phân vùng Flash, HTTP API hay giao thức TCP SUBMIT. Không format SPIFFS khi chỉ nạp bản sửa này.

Kiểm thử host: `bash host_tests/run.sh`; bao gồm 126 trường hợp đối chiếu SHA-256 với OpenSSL, kiểm thử CRUD file, upload/download nhị phân, TCP SUBMIT và cú pháp JavaScript. Chưa kiểm thử biên dịch Xtensa hoặc phần cứng ESP32. OpenSSL chỉ dùng cho kiểm thử host, không phải dependency của firmware.
