# ESP32 Library Study Environment Monitoring & Scoring Station

**Trạm Giám Sát & Chấm Điểm Môi Trường Tự Học Thư Viện (ESP32 IoT + DSP + Python Analytics)**

Hệ thống nhúng thu thập các thông số môi trường học tập theo thời gian thực (**tiếng ồn**, **ánh sáng**, **nhiệt độ**, **độ ẩm**), xử lý lọc nhiễu số (**Moving Average** + **Welford AC RMS**), tính **chỉ số nhiệt (Heat Index)** và **điểm môi trường tự học (0–100)** ngay trên ESP32, đồng thời đẩy dữ liệu lên **Blynk IoT** và ghi nhật ký **Serial CSV** để phân tích trực quan bằng Python.

---

## Kiến Trúc Hệ Thống (System Architecture)

```text
+--------------------+     +-----------------------------------------------+
|  Sensors (3.3V)    |     |        ESP32-CP210-M (Arduino C++17)          |
|  - DHT22  (GPIO4)  +---->|  1. Acquisition (2.5s cycle, 50ms ADC window) |
|  - BH1750 (I2C)    +---->|  2. DSP: Welford AC RMS + Moving Average N=5  |
|  - MAX4466 (GPIO34)+---->|  3. NOAA Heat Index + Weighted Scoring Engine |
+--------------------+     +----------------+-------------------+----------+
                                            |                   |
                            Wi-Fi (2.4 GHz) |                   | USB-UART (115200 bps)
                                            v                   v
                             +----------------------+   +----------------------------+
                             |  Blynk IoT Dashboard |   | Python Host Toolchain      |
                             |  V0..V4 Live Gauges  |   | - serial_logger.py -> CSV  |
                             +----------------------+   | - analyze_and_plot.py ->PNG|
                                                        +----------------------------+
```

### Mô Hình Chấm Điểm Môi Trường Tự Học (Study Score Model)

$$\text{Score}_{\text{total}} = 0.40 \times \text{Score}_{\text{noise}} + 0.35 \times \text{Score}_{\text{light}} + 0.25 \times \text{Score}_{\text{thermal}}$$

| Tiêu chí | Trọng số | Vùng lý tưởng (100 điểm) | Ngưỡng cảnh báo |
|---|---:|---|---|
| **Tiếng ồn (`noise_filt`)** | `40%` | `<= 30` (chỉ số tương đối 0–100) | `>= 65` (`HIGH_NOISE`), 0 điểm tại `>= 85` |
| **Ánh sáng (`lux_filt`)** | `35%` | `300 – 500 Lux` | `< 150 Lux` (`LOW_LIGHT`), `> 1000 Lux` (`HIGH_LIGHT`) |
| **Tiện nghi nhiệt (`thermal`)** | `25%` | Nhiệt độ `22 – 26 °C` & Độ ẩm `45 – 65 % RH` | Ngoài `[18, 30] °C` hoặc `[30, 75] % RH` |

- **Xếp loại (`grade`)**: `EXCELLENT` (`>= 85`), `GOOD` (`>= 70`), `FAIR` (`>= 50`), `POOR` (`< 50`).

---

## Cấu Trúc Thư Mục (Directory Structure)

```text
.
├── README.md
├── .gitignore
├── data/
│   └── .gitkeep                      # Thư mục lưu CSV đo đạc & biểu đồ PNG (git-ignored)
├── docs/
│   ├── WIRING_AND_SETUP.md           # Hướng dẫn nối dây, cài macOS, Arduino IDE, Blynk IoT
│   └── SERIAL_CSV_PROTOCOL.md        # Đặc tả giao thức Serial CSV 18 cột & host_timestamp
├── firmware/
│   ├── library_monitor_station/      # Firmware chính (mở bằng Arduino IDE)
│   │   ├── config.h                  # Hằng số chân GPIO, timing, ngưỡng chấm điểm, CSV_HEADER
│   │   ├── signal_processing.h       # MovingAverageFilter<N>, NoiseWindowAccumulator, Heat Index
│   │   ├── scoring.h                 # Bộ chấm điểm, cảnh báo bitmask & formatWarnings
│   │   ├── secrets.h.example         # Mẫu Wi-Fi / Blynk credentials (copy -> secrets.h)
│   │   └── library_monitor_station.ino
│   ├── test_dht22/                   # Sketch kiểm thử độc lập cảm biến DHT22
│   ├── test_bh1750/                  # Sketch kiểm thử độc lập cảm biến BH1750 (I2C 0x23)
│   └── test_max4466/                 # Sketch kiểm thử độc lập micro MAX4466 (GPIO34 ADC1)
├── python/                           # Công cụ ghi log Serial CSV & vẽ biểu đồ phân tích
└── tests/                            # Unit test C++ thuần cho DSP & thuật toán chấm điểm
```

---

## Phần Cứng Sử Dụng (Hardware Summary)

- **MCU**: ESP32-CP210-M (chip CP2102, cổng Micro-USB)
- **Cảm biến**: DHT22 (3-pin, `GPIO4`), BH1750 GY-302 (`SDA=GPIO21`, `SCL=GPIO22`, `0x23`), MAX4466 fixed-gain (`GPIO34 / ADC1_CH6`)
- **Testboard**: Breadboard MB-102 830 lỗ, bus nguồn chung `3V3` & `GND` (không dùng OLED, không dùng CO2/O2).

---

## Hướng Dẫn Nhanh (Quickstart)

1. **Đấu nối phần cứng & cài driver macOS**: Xem chi tiết từng chân và sơ đồ breadboard tại [docs/WIRING_AND_SETUP.md](docs/WIRING_AND_SETUP.md).
2. **Kiểm thử từng cảm biến**: Nạp lần lượt `firmware/test_dht22/`, `firmware/test_bh1750/`, `firmware/test_max4466/` và kiểm tra trên Serial Monitor (`115200` baud).
3. **Cấu hình & nạp firmware chính**:
   ```bash
   cp firmware/library_monitor_station/secrets.h.example \
      firmware/library_monitor_station/secrets.h
   ```
   Điền Wi-Fi / Blynk credentials (hoặc đặt `ENABLE_BLYNK 0` để chạy offline Serial-only), sau đó mở `firmware/library_monitor_station/library_monitor_station.ino` trong Arduino IDE và nhấn **Upload**.
4. **Chạy Unit Test C++ (không cần phần cứng ESP32)**:
   ```bash
   g++ -std=c++17 -Wall -Wextra -Werror -Ifirmware/library_monitor_station tests/test_math.cpp -o tests/test_math && ./tests/test_math
   ```
5. **Thu thập & phân tích dữ liệu Python**: Tham khảo định dạng dữ liệu tại [docs/SERIAL_CSV_PROTOCOL.md](docs/SERIAL_CSV_PROTOCOL.md) và các script trong `python/`.
