# B65.3 – Dung lượng lưu trữ động và kiểm tra file

Nền B65.2 đang hoạt động trên Pi4. B65.3 thay COM4 (firmware 1.9.3), Core (B65.3), HMI (65.3.0, code 6530, target SDK 34). COM8 1.8.2, Android 15, Ethernet/Hotspot và Recover-Gateway FIX2 giữ nguyên. Không sửa System, không nạp COM8, không tự format SPIFFS. File cũ trong SPIFFS COM4 và `/data/local/tmp/b65_files` được giữ. Không dùng bản README cũ để cập nhật phiên bản B65.3.

## Thay đổi và giới hạn còn lại
- Core dùng `statvfs` trên filesystem chứa `/data/local/tmp/b65_files`, trả tổng, đã dùng (total - free), free, available, dự phòng, dung lượng kho file, số file và giới hạn nhận thực tế. Web COM4 gọi GET `/api/pi4-storage`, chuyển tiếp TCP `FILE_SPACE65` đến Pi4:50052. HMI đọc `FILES.storage`.
- Bỏ 8 MiB/file và 32 MiB tổng. Dự phòng 16 MiB; giới hạn nhận là min(dung lượng khả dụng trừ dự phòng, làm tròn xuống block, 2.147.483.647 byte). Vẫn giới hạn 128 file để đáp ứng JSON HMI 64 KiB và tránh danh sách quá lớn. Giới hạn 2 GiB - 1 là trần kỹ thuật bảo thủ tương thích trường kích thước HTTP signed 32-bit trên ESP32; không phải dung lượng ổ đĩa. Chưa kiểm thử file gần trần này trên phần cứng. File không rỗng, tên ASCII tối đa 64 ký tự, không khoảng trắng, dùng chữ/số/gạch ngang/gạch dưới/dấu chấm, không bắt đầu bằng dấu chấm. Không giới hạn đuôi file.
- Web tự đọc dung lượng 5 giây/lần khi rảnh; nếu mất phản hồi hoặc dữ liệu quá 15 giây thì không cho gửi. Hiển thị file / mức nhận hiện tại, số byte dư/vượt, khóa nút nếu vượt. Khi bấm gửi đọc lại dung lượng; Core kiểm tra trước khi cấp FILE_READY, kiểm tra lại từng 1 MiB và sau fsync. Kiểm tra reserve là best-effort khi filesystem được dùng chung; không giữ chỗ tuyệt đối trước tiến trình bên ngoài. Lỗi ghi/thiếu dung lượng hoặc mất kết nối không công bố file chưa hoàn chỉnh. SHA-256 và file tạm giữ nguyên cơ chế B65.2.
- Bỏ deadline tổng 175/180/200 giây cũ cho upload lớn. HTTP receive timeout 10 s; Core giới hạn 20 s cho mỗi khối nhận 4096 B, handshake 5 s; browser hủy nếu 90 s không có tiến độ/phản hồi. Chưa hỗ trợ resume, không tự retry khi chưa rõ kết quả. Server nhận tuần tự một upload; truy vấn Web có thể tạm bận. Thời gian thực tế phụ thuộc Wi-Fi, ESP32, filesystem. Tiến độ Web là byte trình duyệt gửi, FILE_STORED mới xác nhận lưu thành công.
- HMI và Web hiển thị file / OTA và tỷ lệ, chênh lệch, độ mới mẫu. Pi4 nhận file trước, sau đó chọn tuyến COM8 trên HMI để kiểm tra kích thước OTA. File vượt OTA vẫn có thể lưu Pi4 nếu đủ dung lượng Pi4, nhưng không đủ điều kiện truyền OTA. B65.3 chưa truyền file xuống ECU, chưa xác thực firmware, chưa giữ chỗ OTA. File thường COM8 chưa có số đo riêng. Không mở ADB/HTTP/token lab ra Internet.

## Cập nhật lần đầu
Giải nén ZIP vào Downloads, kiểm tra thư mục chứa `AOSP`, `COM4_B65`, `README_B65_3.md`. Các lệnh giả định thư mục lồng `C:\Users\Admin\Downloads\B65_3_DynamicCapacity\B65_3_DynamicCapacity`; nếu khác, thay đường dẫn thực. Chạy từng khối theo thứ tự, không dán ngược. Giữ HMI cũ hoạt động cho đến lúc thay Core, dừng các thao tác truyền.

### 1. COM4 – PowerShell
Đóng Serial Monitor COM4.
```powershell
cd "$env:USERPROFILE\Downloads\B65_3_DynamicCapacity\B65_3_DynamicCapacity\COM4_B65"
$pio = "$env:USERPROFILE\.platformio\penv\Scripts\platformio.exe"
& $pio run -e esp32dev
```
Chỉ nếu SUCCESS:
```powershell
& $pio run -e esp32dev -t upload --upload-port COM4
```
Sau SUCCESS:
```powershell
& $pio device monitor -p COM4 -b 115200 --echo --eol LF
```
Xác nhận firmware 1.9.3, Web READY. Không erase/format SPIFFS.

### 2. Ubuntu/WSL – build hai module trên nền AOSP B65.2
```bash
cd /mnt/aosp-source-code/android
SRC=/mnt/c/Users/Admin/Downloads/B65_3_DynamicCapacity/B65_3_DynamicCapacity
ls "$SRC/AOSP/esp32_gateway/B65Files.h"
BK="$HOME/B653_backup_$(date +%Y%m%d_%H%M%S)"
mkdir -p "$BK"
cp -a external/esp32_gateway external/ESP32GatewayHmi "$BK/"
cp "$SRC/AOSP/esp32_gateway/"{main.cpp,B65Files.h} external/esp32_gateway/
H=external/ESP32GatewayHmi
K=src/org/esp32/gatewayhmi
cp "$SRC/AOSP/ESP32GatewayHmi/$K/"*.kt "$H/$K/"
cp "$SRC/AOSP/ESP32GatewayHmi/"{Android.bp,AndroidManifest.xml} "$H/"
source build/envsetup.sh
lunch aosp_rpi4_car-ap3a-userdebug
m esp32_gateway ESP32GatewayHmi -j6
```
Chỉ khi build thành công:
```bash
APK="$ANDROID_PRODUCT_OUT/system/app/ESP32GatewayHmi/ESP32GatewayHmi.apk"
out/host/linux-x86/bin/aapt2 dump badging "$APK" | grep -E '^package:|targetSdkVersion'
WIN=/mnt/d/download/AndroidPlatformTool2/platform-tools
cp "$ANDROID_PRODUCT_OUT/system/bin/esp32_gateway" "$WIN/esp32_gateway_b653"
cp "$APK" "$WIN/ESP32GatewayHmi_B653.apk"
```
APK phải 6530 / 65.3.0 / target SDK 34. Không dùng đầu ra cũ nếu build thất bại.

### 3. PowerShell – cập nhật Core và HMI
```powershell
cd "D:\download\AndroidPlatformTool2\platform-tools"
$dev = "192.168.50.2:5555"
.\adb.exe -s $dev shell id
Get-Item .\esp32_gateway_b653, .\ESP32GatewayHmi_B653.apk
```
Nếu chưa root, phục hồi ADB root trước. Sao lưu, push, kiểm tra rồi mới dừng Core. Mỗi khối một lần.
```powershell
.\adb.exe -s $dev shell "cp /data/local/tmp/esp32_gateway /data/local/tmp/esp32_gateway_before_b653_$(Get-Date -Format yyyyMMdd_HHmmss)"
```
```powershell
.\adb.exe -s $dev push .\esp32_gateway_b653 /data/local/tmp/esp32_gateway_b653
```
```powershell
.\adb.exe -s $dev shell "ls -l /data/local/tmp/esp32_gateway_before_b653* /data/local/tmp/esp32_gateway_b653"
```
Khi cả backup và push đúng, không có phiên truyền file/bản tin:
```powershell
.\adb.exe -s $dev shell "pkill -x esp32_gateway"
```
```powershell
.\adb.exe -s $dev shell pidof esp32_gateway
```
Nếu không còn PID:
```powershell
.\adb.exe -s $dev shell "cp /data/local/tmp/esp32_gateway_b653 /data/local/tmp/esp32_gateway && chmod 755 /data/local/tmp/esp32_gateway"
```
```powershell
.\adb.exe -s $dev shell "sha256sum /data/local/tmp/esp32_gateway /data/local/tmp/esp32_gateway_b653"
```
Hai SHA phải giống. Xác minh Android User (10 theo máy hiện tại):
```powershell
.\adb.exe -s $dev shell am get-current-user
```
Nếu User 10, cài HMI, giữ dữ liệu:
```powershell
.\adb.exe -s $dev install -r --user 10 .\ESP32GatewayHmi_B653.apk
```
Chỉ khi Success:
```powershell
.\adb.exe -s $dev shell am force-stop --user 10 org.esp32.gatewayhmi
```
Nếu lỗi chữ ký, dừng, không uninstall. Lưu APK B65 cũ. Rollback Core bằng file backup tương ứng và FIX2; để rollback HMI cần APK cùng khóa và phương án downgrade hợp lệ (không tự gỡ app). Rollback COM4 dùng project B65.2; không xóa SPIFFS. Lưu ý nếu đã gửi file >8 MiB, Core B65.2 sẽ không liệt kê file vượt 8 MiB dù còn trên đĩa.

### 4. PowerShell Administrator – phục hồi và mở Web/HMI
```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "$env:USERPROFILE\Downloads\B65_1_Auto_Startup\B65_1_Auto_Startup\Recover-Gateway.ps1"
```
```powershell
& "D:\download\AndroidPlatformTool2\platform-tools\adb.exe" -s 192.168.50.2:5555 shell "tail -n 60 /data/local/tmp/gateway_boot/core.log"
```
Cần thấy B65.3 READY. Mở URL `Web:` do FIX2 trả về, Ctrl+F5. Mở HMI trong PowerShell khác:
```powershell
& "C:\Users\Admin\Downloads\scrcpy-win64-v5.1\scrcpy-win64-v5.1\scrcpy.exe" -s 192.168.50.2:5555 --no-audio --video-codec=h264 --video-encoder=c2.android.avc.encoder --max-size=800 --max-fps=10 --video-bit-rate=1M
```

## Kiểm thử thực tế
1. User Mode hiện firmware 1.9.3, tổng/đã dùng/khả dụng/dự phòng/giới hạn nhận. Đối chiếu `adb shell df -k /data/local/tmp/b65_files` (df có thể làm tròn). `FILES.storage` HMI phải hiện số liệu tương ứng.
2. Chọn file B65_test_65536.bin. Xem kích thước / giới hạn động, bấm gửi, chờ FILE_STORED. Xem lại dung lượng và số file. Trên HMI chọn UART/SPI/UDP đã VERIFIED, đối chiếu file / OTA = 65536 / 1310720 (5%) nếu OTA vẫn đúng số đo cũ. Web đồng bộ kết quả.
3. Chọn B65_test_1310720.bin và B65_test_1310721.bin: lần lượt 100% và vượt 1 byte nếu OTA 1310720. Chọn 2 MiB: Pi4 có thể lưu, HMI/Web báo vượt OTA. Chưa có nút truyền tới COM8.
4. Thử file 9 MiB nếu dung lượng nhận hiện tại đủ (không cần làm đầy đĩa). Tạo: ` [IO.File]::WriteAllBytes("$env:USERPROFILE\Downloads\B653_test_9MiB.bin", (New-Object byte[] 9437184)) `. So sánh SHA-256 trên Windows và Pi4, xóa file thử qua HMI, kiểm tra dung lượng/số file cập nhật. Không cố lấp đầy bộ nhớ Pi4 chỉ để kiểm tra từ chối.
5. Thử mất Core hoặc Wi-Fi khi rảnh: Web không được cho gửi với dung lượng cũ. Chạy FIX2 phục hồi. Kiểm thử lại bản tin ngắn. I2C 0x0A đang offline từ trước, chưa được sửa bởi B65.3.

## Kiểm thử đã thực hiện tại môi trường tạo gói
Xem `tests/B653_HOST_RESULT.txt`, `COM4_B65/host_tests/RESULT_B653.txt`, `tests/B653_UI_RESULT.txt`. Core Linux + ECU UDP mô phỏng, HTTP mock, logic UI JavaScript, SHA-256 OpenSSL; không có AOSP Android SDK / ESP32 toolchain hoặc thiết bị vật lý ở môi trường tạo gói nên chưa build PlatformIO/AOSP B65.3, chưa xác nhận HMI Kotlin hoặc tốc độ thực tế. Các log B65/B65.2 cũ là tham khảo, không phải kết quả mới. Phần mềm vẫn là bản LAB chưa triển khai bảo mật sản phẩm.
