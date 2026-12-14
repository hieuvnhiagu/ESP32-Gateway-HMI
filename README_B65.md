# B65 — Nhận file thực từ COM4 và tự kiểm tra dung lượng thiết bị đích

## Phạm vi và phiên bản
- COM4: project `COM4_B65`, firmware 1.9.1; giữ User/Debug, SPIFFS, SHA-256 và TCP SUBMIT bản tin ngắn 1–16 byte của B62.
- COM8: giữ B64 firmware 1.8.2, địa chỉ I2C 0x0A. Không nạp lại.
- Pi4: Core B65 và HMI 65.0.0, versionCode 6500, targetSdk 34, Android User 10; cùng khóa ký AOSP B64.
- B65 chỉ nhận/lưu file tại Pi4 và kiểm tra kích thước thật đối với vùng OTA của đích. Không gửi file xuống COM8, không xác thực định dạng/chữ ký firmware, không ghi OTA, không giữ chỗ OTA, không cập nhật firmware.

## Luồng file
Web User Mode có khu riêng "Gửi file đến Pi4". Trình duyệt gửi HTTP POST raw binary `/api/file-to-pi4`; COM4 chuyển tiếp TCP từng khối tối đa 1024 byte sang Pi4 `192.168.50.2:50052`. Không lưu toàn bộ file trên Flash/RAM COM4. Core có thread nhận file riêng, ghi file tạm, tính SHA-256 và đối chiếu digest từ COM4 rồi fsync và công bố file hoàn chỉnh. HMI lấy danh sách qua cổng 50050 loopback. Chọn file và đường truyền để Core truy vấn lại B64 `CAPACITY` của đúng thiết bị, tự dùng số byte file đã lưu. Không có ô nhập kích thước. Tab Thiết bị chỉ đọc bộ nhớ.

TCP file protocol: `FILE65 labtest51-local-only <bytes> <name>\n`; đợi JSON `FILE_READY`, gửi đúng số byte binary, sau đó 64 ký tự SHA-256 chữ thường và LF; chỉ `FILE_STORED` xác nhận Pi4 đã lưu. Mất phản hồi: kiểm tra danh sách trước khi gửi lại; không tự retry. Thanh tiến độ Web đo byte trình duyệt đã gửi, không phải ACK Pi4. SHA-256 xác nhận nội dung COM4/Pi4 trùng nhau, không phải chữ ký số. Token cố định cho lab khớp token lúc khởi chạy Core, không bảo vệ trước người có quyền truy cập mạng lab/firmware. HTTP/TCP không mã hóa; không mở ra Internet. Một lượt upload TCP tại một thời điểm; server HTTP ESP32 có thể bận trong khi truyền.

Kho Pi4 `/data/local/tmp/b65_files`, quyền 0700, file tên `f-<id>_<sha256>_<name>`. Mỗi file 1 byte–8 MiB; tối đa 8 file hoàn chỉnh, 32 MiB tổng, 16 MiB dự phòng phân vùng Pi4; tên ASCII tối đa 64 ký tự gồm chữ, số, dấu chấm/gạch ngang/gạch dưới, không bắt đầu dấu chấm. Giới hạn lab có thể điều chỉnh trong mã; không phải dung lượng phần cứng. Tệp chưa hoàn tất không được liệt kê, xóa khi lỗi hoặc lúc Core khởi động. Các file hoàn chỉnh được quét lại khi Core khởi động; chưa kiểm thử mất điện/khởi động lại trên Pi4. SPIFFS B62 vẫn giới hạn 640 KiB/file. Lưu file thông thường của COM8 chưa có số đo; HMI kiểm tra kích thước với vùng OTA, không dùng RAM trống làm giới hạn toàn file.

## 1. Build AOSP (Ubuntu/WSL)
Giả sử giải nén trong Downloads, điều chỉnh SRC đúng thư mục thực tế chứa AOSP và COM4_B65.
```bash
cd /mnt/aosp-source-code/android
SRC="/mnt/c/Users/Admin/Downloads/B65_File_Ingress/B65_File_Ingress"
ls "$SRC/AOSP/esp32_gateway/B65Files.h" "$SRC/COM4_B65/platformio.ini"
BK="$HOME/B65_backup_$(date +%Y%m%d_%H%M%S)"
mkdir -p "$BK"
cp -a external/esp32_gateway external/ESP32GatewayHmi "$BK/"
cp "$SRC/AOSP/esp32_gateway/"{main.cpp,B65Files.h,B62Sha256.h} external/esp32_gateway/
cp "$SRC/AOSP/ESP32GatewayHmi/src/org/esp32/gatewayhmi/"*.kt external/ESP32GatewayHmi/src/org/esp32/gatewayhmi/
cp "$SRC/AOSP/ESP32GatewayHmi/"{Android.bp,AndroidManifest.xml} external/ESP32GatewayHmi/
source build/envsetup.sh
lunch aosp_rpi4_car-ap3a-userdebug
m esp32_gateway ESP32GatewayHmi -j6
out/host/linux-x86/bin/aapt2 dump badging "$ANDROID_PRODUCT_OUT/system/app/ESP32GatewayHmi/ESP32GatewayHmi.apk" | grep -E '^package:|targetSdkVersion'
cp "$ANDROID_PRODUCT_OUT/system/bin/esp32_gateway" /mnt/d/download/AndroidPlatformTool2/platform-tools/esp32_gateway_b65
cp "$ANDROID_PRODUCT_OUT/system/app/ESP32GatewayHmi/ESP32GatewayHmi.apk" /mnt/d/download/AndroidPlatformTool2/platform-tools/ESP32GatewayHmi_B65.apk
```
Cần versionCode 6500, versionName 65.0.0, targetSdkVersion 34. Chỉ tiếp tục nếu build thành công.

## 2. Cài Core/HMI (PowerShell)
```powershell
cd "D:\download\AndroidPlatformTool2\platform-tools"
.\adb.exe -s 192.168.50.2:5555 shell id
.\adb.exe -s 192.168.50.2:5555 shell "cp /data/local/tmp/esp32_gateway /data/local/tmp/esp32_gateway_before_b65"
.\adb.exe -s 192.168.50.2:5555 push .\esp32_gateway_b65 /data/local/tmp/esp32_gateway_b65
```
Xác nhận root, backup/push thành công, không có bản tin/file đang truyền, sau đó chạy:
```powershell
.\adb.exe -s 192.168.50.2:5555 shell "pkill -x esp32_gateway"
.\adb.exe -s 192.168.50.2:5555 shell "cp /data/local/tmp/esp32_gateway_b65 /data/local/tmp/esp32_gateway && chmod 755 /data/local/tmp/esp32_gateway"
.\adb.exe -s 192.168.50.2:5555 shell "/data/local/tmp/esp32_gateway labtest51-local-only 192.168.50.2 auto /dev/ttyS0 /dev/i2c-1@0x08,0x09,0x0A /dev/spidev0.1"
```
Giữ Core chạy, chờ `[ESP32 GATEWAY B65 READY] FILE_TCP=50052` và 4 dòng DEVICE VERIFIED. PowerShell khác ở platform-tools:
```powershell
.\adb.exe -s 192.168.50.2:5555 install -r --user 10 .\ESP32GatewayHmi_B65.apk
.\adb.exe -s 192.168.50.2:5555 shell am force-stop --user 10 org.esp32.gatewayhmi
.\adb.exe -s 192.168.50.2:5555 shell am start --user 10 -n org.esp32.gatewayhmi/.MainActivity
```
Nếu lỗi chữ ký, không tự gỡ app; kiểm tra signing key. Không cần reset Pi4 hoặc đổi định tuyến.

## 3. Build/upload COM4
Đóng Serial Monitor COM4. PowerShell:
```powershell
cd "$env:USERPROFILE\Downloads\B65_File_Ingress\B65_File_Ingress\COM4_B65"
& "$env:USERPROFILE\.platformio\penv\Scripts\platformio.exe" run -e esp32dev
& "$env:USERPROFILE\.platformio\penv\Scripts\platformio.exe" run -e esp32dev -t upload --upload-port COM4
& "$env:USERPROFILE\.platformio\penv\Scripts\platformio.exe" device monitor -p COM4 -b 115200 --echo --eol LF
```
Kiểm tra firmware 1.9.1, SPIFFS, IP (trước đó 192.168.212.217), WEB65 READY. Giữ phân vùng cũ, không format SPIFFS nếu muốn giữ file B62. Không cần nạp COM8.

## 4. Test trên thiết bị thật
- Mở Web COM4 bằng IP thực, Ctrl+F5. User Mode -> mục Gửi file đến Pi4 (không dùng ô bản tin ngắn). Chọn `test64.bin` đã có ở Downloads. Chờ FILE_STORED, ghi SHA-256 và ID. HMI Gửi dữ liệu -> file từ Web COM4. Chọn file và tuyến UART/I2C/SPI/Wi-Fi; tự hiển thị kết quả, size file 65536, OTA 1310720, RAM/Flash thực. Chỉ kiểm tra kích thước.
- Tạo file lớn hơn OTA nhưng nhỏ hơn 8 MiB: `[IO.File]::WriteAllBytes("$env:USERPROFILE\Downloads\test2m.bin", (New-Object byte[] 2097152))`. Upload qua Web. Pi4 lưu file 2097152 byte; chọn route COM8, HMI phải báo file vượt 786432 byte. Không có gửi file xuống COM8 ở bài này.
- Biên đúng: tạo file 1310720 và 1310721 byte; thử cùng tuyến, đủ và vượt 1 byte tương ứng. Đối chiếu hash máy tính với Web/HMI và Pi4:
```powershell
Get-FileHash "$env:USERPROFILE\Downloads\test64.bin" -Algorithm SHA256
.\adb.exe -s 192.168.50.2:5555 shell "ls -l /data/local/tmp/b65_files; sha256sum /data/local/tmp/b65_files/f-*"
```
- Xóa file thử qua HMI nếu cần; kiểm tra tab Thiết bị không nhập số byte; tab Tài nguyên B63 vẫn đọc được dữ liệu. Test lại bản tin 1–16 byte 4 tuyến, Serial COM8 `[APPLICATION ACCEPTED]` và ACK HMI.
- Nếu COM4 báo GATEWAY_CONNECT_FAILED: kiểm tra Core có chạy B65 và port 50052 (`ss -ltn` trên Pi4), kiểm tra COM4 vẫn kết nối hotspot. Không thay đổi firewall rộng, không format Flash. Nếu thất bại SHA/timeout: xem danh sách HMI trước khi thử lại; không tự phát lại.

## 5. Kiểm thử đã thực hiện
`COM4_B65/host_tests/run.sh`: mock Arduino/HTTP/TCP, chính xác byte truyền/digest file 64 KiB, kiểm tra tên và kích thước, hồi quy B62, SHA-256 126 trường hợp so với OpenSSL, cú pháp JS. `tests/test_b65_host.py`: Core thật build Linux, socket TCP thật, đích ESP32 UDP mô phỏng; file 64 KiB, 2 MiB, biên 1310720 và 1310721, byte disk, sai SHA, ngắt kết nối, tên sai, token sai, xóa/list, hồi quy bản tin 16 byte, đọc tài nguyên. Log đính kèm. Chưa build bằng PlatformIO/AOSP hoặc chạy B65 trên Pi4/COM4 thật; HMI Kotlin chưa biên dịch Android trong môi trường này. Test vật lý là bước tiếp theo. Không coi kiểm thử giả lập là nghiệm thu phần cứng.
