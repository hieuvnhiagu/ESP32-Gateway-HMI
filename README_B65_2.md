# B65.2 – User Mode hiển thị kết quả kiểm tra dung lượng

## Thay đổi
- COM4 firmware 1.9.2: đưa gửi file thật lên đầu User Mode (1 byte–8 MiB), hiển thị kích thước ngay khi chọn. Bản tin 1–16 byte vẫn giữ trong mục thu gọn riêng. Debug Mode/SPIFFS giữ nguyên.
- Sau FILE_STORED, Web lưu biên nhận ID + SHA-256 trong sessionStorage của tab và hỏi Pi4 mỗi 3 giây qua POST /api/file-status. Có nút làm mới và chọn các biên nhận gần nhất (tối đa 8).
- Core B65.2: FILE_STATUS65 trên TCP 50052, yêu cầu token lab, ID và SHA-256 đúng. Chỉ trả trạng thái của file tương ứng; không có remote list/delete/check. HMI CHECK_FILE vẫn là nơi chọn file và tuyến, truy vấn dung lượng thật, sau đó Core lưu kết quả gần nhất của từng file trong RAM. Nếu chưa kiểm tra, báo WAITING_FOR_CHECK. Nếu kiểm tra thất bại, thay thế kết quả thành công cũ. Xóa file làm mất trạng thái; khởi động lại Core giữ file nhưng phải kiểm tra lại dung lượng.
- Web hiển thị SIZE_FITS, FILE_TOO_LARGE hoặc không xác định, số byte dư/vượt, giao thức, ID đích, SHA-256 và tuổi số đo. Quá 30 giây đánh dấu cần kiểm tra lại. Đây là kết quả kiểm tra kích thước OTA, không phải quyền gửi, chữ ký firmware, dung lượng lưu file thường hoặc hoàn thành truyền file tới COM8.
- HMI 65.0.0 và COM8 1.8.2 không đổi. FIX2 không đổi. Giữ file cũ trên Pi4 và SPIFFS. Không format, không remount, không sửa SELinux. Chỉ sử dụng mạng lab tin cậy; token/biên nhận không phải cơ chế xác thực đủ cho Internet.

## Cập nhật từ B65 đã cài
Giải nén ZIP vào Downloads để có `C:\Users\Admin\Downloads\B65_2_WebCapacity\COM4_B65` và `AOSP` cùng cấp. Nếu giải nén bằng Explorer vào thư mục cùng tên, có thể có thêm một cấp; chỉnh đường dẫn theo thực tế.

### 1. COM4 (Windows PowerShell)
Đóng Serial Monitor COM4; không có file đang truyền. Chạy từng dòng:
```powershell
cd "$env:USERPROFILE\Downloads\B65_2_WebCapacity\COM4_B65"
$pio = "$env:USERPROFILE\.platformio\penv\Scripts\platformio.exe"
& $pio run -e esp32dev
& $pio run -e esp32dev -t upload --upload-port COM4
& $pio device monitor -p COM4 -b 115200 --echo --eol LF
```
Chỉ upload nếu build SUCCESS. Kiểm tra firmware 1.9.2 và IP Web. Không uploadfs/erase.

### 2. Core (Ubuntu/WSL)
Nền AOSP đã cập nhật B65. Sao lưu module trước khi thay hai file. Chỉ build Core.
```bash
cd /mnt/aosp-source-code/android
SRC=/mnt/c/Users/Admin/Downloads/B65_2_WebCapacity
BK="$HOME/esp32_gateway_before_B652_$(date +%Y%m%d_%H%M%S)"
cp -a external/esp32_gateway "$BK"
cp "$SRC/AOSP/esp32_gateway/"{main.cpp,B65Files.h} external/esp32_gateway/
source build/envsetup.sh
lunch aosp_rpi4_car-ap3a-userdebug
m esp32_gateway -j6
```
Sau SUCCESS, xuất binary:
```bash
cp "$ANDROID_PRODUCT_OUT/system/bin/esp32_gateway" /mnt/d/download/AndroidPlatformTool2/platform-tools/esp32_gateway_b652
```

### 3. Pi4 (Windows PowerShell)
Chạy từng dòng theo đúng thứ tự. Không có bản tin/file đang truyền. Kiểm tra root và file mới. Giữ nguyên bản sao lưu B64 đã có.
```powershell
cd "D:\download\AndroidPlatformTool2\platform-tools"
$dev = "192.168.50.2:5555"
.\adb.exe -s $dev shell id
Get-Item .\esp32_gateway_b652
$stamp = Get-Date -Format yyyyMMdd_HHmmss
.\adb.exe -s $dev shell "cp /data/local/tmp/esp32_gateway /data/local/tmp/esp32_gateway_before_b652_$stamp"
.\adb.exe -s $dev push .\esp32_gateway_b652 /data/local/tmp/esp32_gateway_b652
```
Sau khi xác nhận backup/push thành công:
```powershell
.\adb.exe -s $dev shell "pkill -x esp32_gateway"
.\adb.exe -s $dev shell pidof esp32_gateway
```
Chỉ tiếp tục khi không còn PID:
```powershell
.\adb.exe -s $dev shell "cp /data/local/tmp/esp32_gateway_b652 /data/local/tmp/esp32_gateway && chmod 755 /data/local/tmp/esp32_gateway"
.\adb.exe -s $dev shell "sha256sum /data/local/tmp/esp32_gateway /data/local/tmp/esp32_gateway_b652"
```
Hai SHA phải giống nhau. PowerShell Administrator:
```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "$env:USERPROFILE\Downloads\B65_1_Auto_Startup\B65_1_Auto_Startup\Recover-Gateway.ps1"
```
Kiểm tra `[ESP32 GATEWAY B65.2 READY]`:
```powershell
& "D:\download\AndroidPlatformTool2\platform-tools\adb.exe" -s 192.168.50.2:5555 shell "tail -n 60 /data/local/tmp/gateway_boot/core.log"
```
Nếu thất bại, dừng Core, xác nhận không có PID, phục hồi binary backup B65 rồi chạy FIX2. Để Web hoàn toàn tương thích với Core cũ, nạp lại COM4 B65 1.9.1 nếu cần. Không xóa file trong kho.

### 4. Kiểm thử trên phần cứng
- Mở URL Web do FIX2 in ra (IP thay đổi theo hotspot), Ctrl+F5. Xác nhận 1.9.2.
- User Mode: chọn file B65_test_65536.bin, gửi đến Pi4; đợi FILE_STORED. Web báo chờ kiểm tra dung lượng.
- HMI: Gửi dữ liệu → chọn file đúng ID/tên → chọn UART/SPI/Wi-Fi UDP của COM8. Sau CHECK_FILE, Web tự hiển thị kết quả gần nhất. Có thể nhấn Làm mới kết quả. Thử file 2 MiB và hai biên 1.310.720/1.310.721 B.
- Với vùng OTA 1.310.720 B: 65.536 B dư 1.245.184 B; 2.097.152 B vượt 786.432 B; tại biên vừa đủ và vượt 1 B. Đối chiếu số đo thực tế, không gán cứng dung lượng.
- Xóa một file trên HMI và xác minh Web báo không còn file. Kiểm tra lại khi Core reboot. Biên nhận được giữ khi reload cùng tab, không chia sẻ giữa các tab/máy; đóng tab có thể mất biên nhận. Không tự upload lại nếu mất phản hồi.
- Thử bản tin ngắn; không đánh dấu PASS cho I2C khi vẫn OFFLINE. Kiểm tra Debug Mode còn file cũ.

## Kiểm thử đã thực hiện
- `python3 tests/test_b65_host.py`: 51 dòng PASS trên Linux với Core thực và thiết bị Wi-Fi UDP mô phỏng; gồm 7 kiểm tra mới về trạng thái file, lỗi token/SHA, kết quả đủ/vượt, lỗi thay kết quả cũ, file đã xóa.
- `bash COM4_B65/host_tests/run.sh`: kiểm thử C++ Web với stubs, 126 ca SHA-256 đối chiếu OpenSSL và Node kiểm tra cú pháp JavaScript; PASS.
- Chưa build bằng PlatformIO/AOSP thực tế, chưa chạy trình duyệt với phần cứng, chưa đo tốc độ/I2C/UART/SPI thực. Kết quả cũ B65 trong README_B65.md và RESULT_B65.txt là tài liệu lịch sử; log mới B652_HOST_RESULT.txt và RESULT_B652.txt.
