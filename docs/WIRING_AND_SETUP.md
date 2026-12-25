# Hướng Dẫn Nối Dây, Cài Đặt macOS, Firmware & Blynk IoT

Tài liệu hướng dẫn lắp ráp phần cứng và cài đặt phần mềm từng bước cho **Trạm Giám Sát & Chấm Điểm Môi Trường Tự Học Thư Viện (ESP32 Library Study Environment Monitoring and Scoring Station)**.

---

## 1. Danh Sách Linh Kiện (BOM) & Lưu Ý Phần Cứng

| STT | Linh kiện | Thông số chính | Số lượng |
|---:|---|---|---:|
| 1 | **ESP32-CP210-M** | Vi điều khiển ESP32 (chip nạp USB-UART **CP2102**, cổng **Micro-USB**) | 1 |
| 2 | **DHT22** (module 3 chân) | Cảm biến nhiệt độ & độ ẩm (tích hợp sẵn điện trở pull-up trên PCB) | 1 |
| 3 | **BH1750 (GY-302)** | Cảm biến cường độ ánh sáng kỹ thuật số I2C (địa chỉ mặc định `0x23`) | 1 |
| 4 | **MAX4466** (fixed-gain) | Module micro khuếch đại analog (độ lợi cố định, xuất tín hiệu AC đặt trên mức DC `VCC/2`) | 1 |
| 5 | **Breadboard MB-102** | Testboard 830 lỗ | 1 |
| 6 | **Dây cắm Breadboard** | Jumper Male-Male / Male-Female | ~15 sợi |
| 7 | **Cáp Micro-USB truyền dữ liệu** | Hỗ trợ Data + Power (không dùng cáp chỉ sạc) | 1 |

### Lưu Ý Quan Trọng Về Thiết Kế Phần Cứng
- **KHÔNG dùng màn hình OLED** và **KHÔNG dùng cảm biến khí CO2/O2** — toàn bộ hiển thị trực quan đi qua **Blynk IoT (Web/Mobile)** và **Serial CSV + Python Analytics**.
- **Bus nguồn chung `3V3` & `GND`**: Cả 3 cảm biến (DHT22, BH1750, MAX4466) đều dùng nguồn **3.3V** lấy từ chân `3V3` của ESP32 và nối chung đất `GND`. Tuyệt đối **không cấp 5V (`VIN`)** cho MAX4466 hay BH1750 để tránh quá áp chân GPIO/ADC của ESP32.
- **Cảnh báo Breadboard MB-102 830 lỗ (Đường nguồn bị chia đôi ở giữa!)**:
  - Trên hầu hết breadboard MB-102 830 lỗ, hai thanh nguồn dọc (`+` đỏ và `-` xanh) bị **ngắt mạch ở giữa** (giữa cột 30 và 31 — vạch màu đỏ/xanh bị đứt quãng).
  - Nếu bạn cắm cảm biến trải dài sang nửa bên phải breadboard, **bắt buộc dùng 2 dây jumper ngắn nối cầu qua khoảng ngắt giữa** của thanh `+` (`3V3`) và thanh `-` (`GND`), hoặc cắm toàn bộ 3 cảm biến nằm cùng một nửa breadboard với chân `3V3`/`GND` của ESP32.

---

## 2. Bảng Nối Dây Chi Tiết (Pin-by-Pin)

| Module cảm biến | Chân trên Module | Nối tới ESP32 / Bus | Ghi chú kỹ thuật |
|---|---|---|---|
| **ESP32-CP210-M** | `3V3` | Thanh nguồn `+` (3.3V bus) | Cấp nguồn chung cho cả 3 cảm biến |
| **ESP32-CP210-M** | `GND` | Thanh nguồn `-` (GND bus) | Nối chung đất toàn mạch |
| **DHT22 (3 chân)** | `VCC` (`+`) | `3V3` bus | Hoạt động tốt ở 3.3V |
| | `GND` (`-`) | `GND` bus | — |
| | `DAT` (`OUT`) | **`GPIO4`** (`D4`) | Module 3 chân đã có sẵn pull-up 10kΩ |
| **BH1750 (GY-302)** | `VCC` | `3V3` bus | Giao tiếp logic 3.3V |
| | `GND` | `GND` bus | — |
| | `SDA` | **`GPIO21`** (`D21`) | Bus I2C mặc định của ESP32 |
| | `SCL` | **`GPIO22`** (`D22`) | Bus I2C mặc định của ESP32 |
| | `ADDR` | `GND` bus (hoặc bỏ trống) | Kéo LOW chọn địa chỉ I2C **`0x23`** |
| **MAX4466 (fixed-gain)** | `VCC` | `3V3` bus | **Bắt buộc 3V3** (xem giải thích bên dưới) |
| | `GND` | `GND` bus | — |
| | `OUT` | **`GPIO34`** (`D34`) | **`ADC1_CH6`** (Input-only, an toàn với Wi-Fi) |

### Tại Sao MAX4466 Bắt Buộc Dùng `GPIO34` (`ADC1`) và Nguồn `3V3`?
1. **Tránh xung đột phần cứng `ADC2` với Wi-Fi**: Trên ESP32, bộ chuyển đổi **ADC2** (GPIO 0, 2, 4, 12–15, 25–27) dùng chung phần cứng với khối vô tuyến Wi-Fi nên sẽ **báo lỗi hoặc đọc sai ngay khi bật Wi-Fi/Blynk**. `GPIO34` thuộc **`ADC1_CH6`**, hoàn toàn độc lập với Wi-Fi nên đọc âm thanh ổn định 100% song song với Blynk.
2. **Giảm nhiễu nguồn và chống quá áp cho ADC**:
   - Chân ADC ESP32 chỉ chịu tối đa **3.3V**. Nếu cấp 5V cho MAX4466, đỉnh tín hiệu có thể vượt 3.3V gây bão hòa (`4095`) hoặc hư hại chân ADC.
   - Đường `3V3` đã qua bộ ổn áp LDO trên mạch ESP32 nên ít gợn nhiễu hơn nhiều so với đường `5V` thô từ cổng USB máy tính, giúp nền nhiễu (noise floor) của micro sạch và ổn định hơn.

### Sơ Đồ Nối Dây ASCII Trên Breadboard MB-102

```text
                      +=========================================================+
                      |               BREADBOARD MB-102 (830 lỗ)                |
  [3V3 Bus]  (+) -----+---+---+---+---+----[cầu nối nếu cần]----+---+---+-------+
  [GND Bus]  (-) -----+---+---+---+---+----[cầu nối nếu cần]----+---+---+-------+
                      |   |   |       |                         |   |   |       |
                      |   |   |       |                         |   |   |       |
             +--------+---+   |   +---+--------+        +-------+---+   |   +---+---------+
             | ESP32-CP210-M  |   |   DHT22    |        |    BH1750     |   |   MAX4466   |
             |  (Micro-USB)   |   | (3-pin)    |        |   (GY-302)    |   | (FixedGain) |
             |                |   |            |        |               |   |             |
             | 3V3  o---> (+) |   | VCC o->(+) |        | VCC  o-> (+)  |   | VCC o-> (+) |
             | GND  o---> (-) |   | GND o->(-) |        | GND  o-> (-)  |   | GND o-> (-) |
             |                |   |            |        | ADDR o-> (-)  |   |             |
             | GPIO4  o-------+---+ DAT        |        |               |   |             |
             | GPIO21 o-------+----------------+--------+ SDA           |   |             |
             | GPIO22 o-------+----------------+--------+ SCL           |   |             |
             | GPIO34 o-------+----------------+--------+---------------+---+ OUT         |
             +----------------+   +------------+        +---------------+   +-------------+
```

> **Mẹo bố trí**: Nếu ESP32 quá rộng che hết hàng lỗ hai bên trên 1 breadboard, hãy cắm ESP32 lệch sang một mép (chừa 1 hàng lỗ lộ ra ở ít nhất một bên) hoặc đặt ESP32 bắc ngang rãnh giữa; kiểm tra chắc chắn mọi chân cần dùng (`3V3`, `GND`, `GPIO4`, `GPIO21`, `GPIO22`, `GPIO34`) đều cắm được dây chắc tay.

---

## 3. Cài Đặt Môi Trường Trên macOS

### Bước 3.1: Cài Driver USB-UART Silicon Labs CP210x
1. Tải **CP210x VCP Mac OSX Driver** từ trang chính thức của Silicon Labs:
   `https://www.silabs.com/developers/usb-to-uart-bridge-vcp-drivers`
2. Mở file `.dmg` và chạy trình cài đặt; trên macOS (Ventura/Sonoma/Sequoia), vào **System Settings → Privacy & Security** và nhấn **Allow** nếu hệ thống chặn phần mở rộng driver từ Silicon Labs.
3. Cắm ESP32-CP210-M vào máy Mac bằng **cáp Micro-USB có truyền dữ liệu**, sau đó mở Terminal kiểm tra:
   ```bash
   ls /dev/cu.*
   ```
   Bạn phải thấy một trong hai thiết bị sau:
   - `/dev/cu.SLAB_USBtoUART` (khi dùng driver VCP chính thức)
   - `/dev/cu.usbserial-0001` (hoặc `/dev/cu.usbserial-*` khi dùng driver mặc định của macOS)
   - *Nếu không thấy thiết bị nào mới xuất hiện sau khi cắm cáp*, hãy thử đổi sang một sợi cáp Micro-USB khác (nhiều cáp sạc pin dự phòng chỉ có 2 lõi nguồn, không có lõi D+/D-).

### Bước 3.2: Cài Đặt Arduino IDE & Gói Board ESP32
1. Cài đặt **Arduino IDE 2.x** trên macOS (`https://www.arduino.cc/en/software`).
2. Mở **Arduino IDE → Settings (`Cmd + ,`)**, ở mục **Additional boards manager URLs**, thêm dòng:
   ```text
   https://raw.githubusercontent.com/espressif/arduino-esp32/gh-pages/package_esp32_index.json
   ```
3. Mở **Boards Manager** (biểu tượng bảng mạch bên trái), tìm `esp32` của **Espressif Systems** và nhấn **Install**.
4. Chọn cấu hình nạp:
   - **Tools → Board → esp32 → `ESP32 Dev Module`**
   - **Tools → Port → `/dev/cu.SLAB_USBtoUART`** (hoặc `/dev/cu.usbserial-*`)
   - **Tools → Upload Speed → `115200`** (hoặc `921600`, hạ xuống `115200` nếu gặp lỗi khi nạp).

### Bước 3.3: Cài Đặt Các Thư Viện Bắt Buộc
Mở **Library Manager** (`Cmd + Shift + I`) và cài đúng 4 thư viện sau:
1. **`DHT sensor library`** by **Adafruit**
2. **`Adafruit Unified Sensor`** by **Adafruit** (thư viện phụ thuộc bắt buộc của DHT)
3. **`BH1750`** by **Christopher Laws**
4. **`Blynk`** by **Volodymyr Shymanskyy** (phiên bản 1.3.x trở lên cho Blynk IoT 2.0)

---

## 4. Trình Tự Nạp & Kiểm Thử Firmware

Để cô lập lỗi phần cứng nhanh nhất, **luôn test từng cảm biến độc lập trước khi chạy firmware chính**:

1. **Test 1 — DHT22**:
   - Mở `firmware/test_dht22/test_dht22.ino`, nạp lên ESP32, mở **Serial Monitor** tốc độ **`115200` baud**.
   - Xác nhận đọc được nhiệt độ (~20–35 °C) và độ ẩm (~40–85 % RH) sau mỗi 2.5 giây, không ra `NaN`.
2. **Test 2 — BH1750**:
   - Mở `firmware/test_bh1750/test_bh1750.ino`, nạp và mở Serial Monitor `115200`.
   - Xác nhận tìm thấy cảm biến tại `0x23`; lấy tay che cảm biến (Lux giảm gần 0) và soi đèn flash điện thoại (Lux tăng > 1000).
3. **Test 3 — MAX4466**:
   - Mở `firmware/test_max4466/test_max4466.ino`, nạp và mở Serial Monitor `115200`.
   - Xác nhận DC offset xấp xỉ `~1650 mV` (`~2048` ADC), giữ yên lặng để xem `noise_rms_mv` thấp (~3–15 mV), sau đó vỗ tay hoặc nói gần micro để kiểm tra `noise_p2p_mv` và `noise_rms_mv` tăng rõ rệt.
4. **Cấu hình `secrets.h` cho Firmware chính**:
   ```bash
   cp firmware/library_monitor_station/secrets.h.example \
      firmware/library_monitor_station/secrets.h
   ```
   - Mở `firmware/library_monitor_station/secrets.h`, điền thông tin Wi-Fi (băng tần **2.4 GHz**) và token Blynk (xem Mục 5).
   - Nếu muốn chạy thử **offline (chỉ xuất Serial CSV, không cần Wi-Fi/Blynk)**, đặt `#define ENABLE_BLYNK 0`.
5. **Nạp Firmware Chính**:
   - Mở `firmware/library_monitor_station/library_monitor_station.ino` trong Arduino IDE (các file `config.h`, `signal_processing.h`, `scoring.h`, `secrets.h` sẽ tự động mở dưới dạng tab).
   - Nhấn **Upload** và mở Serial Monitor ở `115200` baud để xác nhận dòng header CSV 18 cột và dữ liệu cập nhật mỗi `2.5s`.

---

## 5. Thiết Lập Blynk IoT (Free Tier)

### Bước 5.1: Tạo Template
1. Đăng nhập [Blynk.Console](https://blynk.cloud/) → chọn **Developer Zone → My Templates → + New Template**.
2. Điền:
   - **Name**: `Library Study Monitor`
   - **Hardware**: `ESP32`
   - **Connection Type**: `WiFi`
3. Nhấn **Done**.

### Bước 5.2: Tạo 5 Datastreams (Virtual Pins)
Trong Template vừa tạo, mở tab **Datastreams → + New Datastream → Virtual Pin** và tạo lần lượt 5 chân sau (khớp chính xác với `config.h`):

| Virtual Pin | Name | Data Type | Units | Min | Max | Default |
|---|---|---|---|---:|---:|---:|
| **`V0`** | Temperature | `Double` | `°C` | `0` | `50` | `25` |
| **`V1`** | Humidity | `Double` | `%` | `0` | `100` | `50` |
| **`V2`** | Illuminance | `Double` | `Lux` | `0` | `2000` | `400` |
| **`V3`** | Noise Level | `Double` | `None` (Index) | `0` | `100` | `0` |
| **`V4`** | Study Score | `Double` | `None` (Pts) | `0` | `100` | `0` |

### Bước 5.3: Thiết Kế Dashboard (Web & Mobile App)
1. **Web Dashboard**: Vào tab **Web Dashboard**, kéo **5 widget Gauge** vào giao diện và gán từng widget với `V0` (Temp), `V1` (Humidity), `V2` (Lux), `V3` (Noise), `V4` (Study Score). Nhấn **Save**.
2. **Mobile App (Blynk IoT trên iOS/Android)**: Đăng nhập cùng tài khoản, mở thiết bị → biểu tượng cờ lê (**Developer Mode**) → thêm 5 widget **Gauge** tương ứng `V0`–`V4`.

### Bước 5.4: Tạo Device & Lấy Credentials
1. Vào **Search (Devices) → + New Device → From template** → chọn `Library Study Monitor` → đặt tên thiết bị → **Create**.
2. Sao chép 3 dòng cấu hình từ mục **Device Info** dán vào `firmware/library_monitor_station/secrets.h`:
   ```cpp
   #define BLYNK_TEMPLATE_ID   "TMPLxxxxxxxxx"
   #define BLYNK_TEMPLATE_NAME "Library Study Monitor"
   #define BLYNK_AUTH_TOKEN    "xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx"
   ```

---

## 6. Xử Lý Sự Cố (Troubleshooting)

| Sự cố | Nguyên nhân phổ biến | Cách khắc phục |
|---|---|---|
| **Không thấy cổng `/dev/cu.*` trên macOS** | Cáp Micro-USB chỉ sạc; chưa cài driver CP210x hoặc macOS chặn extension. | Đổi cáp có truyền dữ liệu; cài lại CP210x VCP driver và bấm *Allow* trong *Privacy & Security*; rút ra cắm lại. |
| **Arduino IDE báo `Failed to connect to ESP32: Timed out`** | Board không tự vào chế độ Bootloader. | Nhấn giữ nút **`BOOT`** trên ESP32 khi thấy dòng `Connecting...`, thả tay khi bắt đầu hiện `%` nạp. |
| **DHT22 luôn trả về `NaN`** | Đấu nhầm thứ tự chân `VCC/DAT/GND`, dây lỏng, hoặc đọc quá nhanh (< 2s). | Kiểm tra đúng thứ tự chân trên PCB DHT22 (nhiều module là `VCC-DAT-GND`, số khác là `DAT-VCC-GND`); đảm bảo `GPIO4` và `SAMPLE_INTERVAL_MS >= 2500`. |
| **BH1750 báo không tìm thấy thiết bị ở `0x23`** | Đảo ngược `SDA`/`SCL`, `ADDR` đang nối `3V3` (đổi địa chỉ thành `0x5C`), hoặc mất nguồn do breadboard MB-102 bị ngắt đôi. | Kiểm tra `SDA=GPIO21`, `SCL=GPIO22`, nối `ADDR` về `GND`, và đo/kiểm tra thông mạch thanh nguồn breadboard. |
| **MAX4466 kẹt ở `0` hoặc `4095` (DC offset ≠ ~1650 mV)** | Nối nhầm sang chân không phải `GPIO34`, quên nối `GND`/`3V3`, hoặc cấp nhầm `5V` gây bão hòa. | Kiểm tra `OUT -> GPIO34`, `VCC -> 3V3`, `GND -> GND`. Ở môi trường yên tĩnh, DC offset phải quanh `1.5V–1.8V` (`~1900–2250` ADC). |
| **Không kết nối được Wi-Fi / Blynk** | Kết nối Wi-Fi 5 GHz (ESP32 chỉ hỗ trợ **2.4 GHz**), sai mật khẩu/token, hoặc Wi-Fi thư viện có trang đăng nhập Captive Portal. | Dùng điểm phát sóng điện thoại 2.4 GHz để kiểm tra; hoặc đặt `#define ENABLE_BLYNK 0` trong `secrets.h` để chạy ổn định ở chế độ **offline Serial-only** (firmware cũng tự fallback về Serial nếu mất mạng). |
