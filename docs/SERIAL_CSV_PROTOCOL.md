# Serial CSV Telemetry Protocol

This document defines the exact UART Serial communication contract between the ESP32 firmware (`firmware/library_monitor_station/`) and the host-side Python logger & analytics tools (`python/`).

---

## 1. Transport Layer

| Parameter | Value | Macro / Constant (`config.h`) |
|---|---|---|
| Baud Rate | `115200` bps | `libmon::SERIAL_BAUD_RATE` |
| Framing | `8N1` (8 data bits, No parity, 1 stop bit) | Arduino `Serial.begin(115200)` |
| Line Ending | `\n` (`LF`; host parsers must tolerate `\r\n`) | `Serial.println(...)` |
| Encoding | ASCII / UTF-8 | — |
| Sample Cadence | `2500 ms` (`0.4 Hz`) | `libmon::SAMPLE_INTERVAL_MS` |

---

## 2. Line Types & Parsing Rules

Every line emitted by the ESP32 falls into one of three categories:

1. **Diagnostic / Log Lines** — start with `# ` (`LOG_PREFIX` in `config.h`):
   - Used for boot banners, sensor initialization status, Wi-Fi/Blynk connection events, and non-fatal warnings.
   - **Parser rule**: Ignore any line whose stripped prefix starts with `#` (or is empty).
2. **CSV Header Line** — exact match to `CSV_HEADER` (18 columns):
   - Emitted once immediately after setup finishes (before the first data row).
   - **Parser rule**: Detect and skip duplicate header lines (e.g., if the ESP32 resets mid-session) so recorded CSV files contain only one header at row 1.
3. **CSV Data Rows** — exactly 18 comma-separated fields matching the schema below:
   - **Parser rule**: Validate `len(fields) == 18` before appending to the output CSV. Malformed/truncated partial lines (e.g., first line captured mid-transmission on serial attach) must be discarded cleanly.

---

## 3. Exact 18-Column ESP32 CSV Header

Defined in `firmware/library_monitor_station/config.h` as `CSV_HEADER`:

```csv
uptime_ms,temp_raw_c,temp_filt_c,hum_raw_pct,hum_filt_pct,heat_index_c,lux_raw,lux_filt,noise_p2p_mv,noise_rms_mv,noise_raw,noise_filt,score_noise,score_light,score_thermal,score_total,grade,warnings
```

### Column Schema

| # | Column Name | Type | Unit | Expected Range | Description |
|---:|---|---|---|---|---|
| 1 | `uptime_ms` | `uint32` | `ms` | `>= 0` | Milliseconds since ESP32 boot (`millis()`) |
| 2 | `temp_raw_c` | `float` (`.2f`) | `°C` | `-40.0` .. `80.0` (or `nan`) | Raw DHT22 temperature reading |
| 3 | `temp_filt_c` | `float` (`.2f`) | `°C` | `-40.0` .. `80.0` | Moving-average (`N=5`) filtered temperature |
| 4 | `hum_raw_pct` | `float` (`.2f`) | `% RH` | `0.0` .. `100.0` (or `nan`) | Raw DHT22 relative humidity reading |
| 5 | `hum_filt_pct` | `float` (`.2f`) | `% RH` | `0.0` .. `100.0` | Moving-average (`N=5`) filtered humidity |
| 6 | `heat_index_c` | `float` (`.2f`) | `°C` | `-40.0` .. `80.0` (or `nan`) | NOAA Steadman/Rothfusz heat index computed from `temp_filt_c` & `hum_filt_pct` |
| 7 | `lux_raw` | `float` (`.1f`) | `Lux` | `0.0` .. `65535.0` (or `nan`) | Raw BH1750 illuminance reading |
| 8 | `lux_filt` | `float` (`.1f`) | `Lux` | `0.0` .. `65535.0` | Moving-average (`N=5`) filtered illuminance |
| 9 | `noise_p2p_mv` | `float` (`.1f`) | `mV` | `0.0` .. `3300.0` | MAX4466 Peak-to-Peak amplitude over 50 ms window |
| 10 | `noise_rms_mv` | `float` (`.1f`) | `mV` | `0.0` .. `1650.0` | MAX4466 AC RMS amplitude (Welford DC-removed) over 50 ms window |
| 11 | `noise_raw` | `float` (`.1f`) | `index` | `0.0` .. `100.0` | Instantaneous relative noise index (70% log-RMS + 30% log-P2P) |
| 12 | `noise_filt` | `float` (`.1f`) | `index` | `0.0` .. `100.0` | Moving-average (`N=5`) filtered noise index |
| 13 | `score_noise` | `float` (`.1f`) | `pts` | `0.0` .. `100.0` | Noise sub-score (weight `40%`) |
| 14 | `score_light` | `float` (`.1f`) | `pts` | `0.0` .. `100.0` | Lighting sub-score (weight `35%`) |
| 15 | `score_thermal` | `float` (`.1f`) | `pts` | `0.0` .. `100.0` | Thermal comfort sub-score = avg(temp, hum) (weight `25%`) |
| 16 | `score_total` | `float` (`.1f`) | `pts` | `0.0` .. `100.0` | Weighted total study score (`0.40*noise + 0.35*light + 0.25*thermal`) |
| 17 | `grade` | `string` | — | `EXCELLENT`, `GOOD`, `FAIR`, `POOR` | Qualitative grade (`>=85`, `>=70`, `>=50`, `<50`) |
| 18 | `warnings` | `string` | — | `NONE` or `\|`-joined flags | Active warning flags: `LOW_LIGHT`, `HIGH_LIGHT`, `HIGH_NOISE`, `TEMP_OUT_OF_RANGE`, `HUM_OUT_OF_RANGE` |

> **Note on warnings delimiter**: Warning flags are joined with a pipe (`|`), **never** a comma, so the CSV column count is always strictly 18 without requiring quoting.

---

## 4. Example Serial Stream

```text
# Library Study Environment Monitoring Station booting...
# DHT22 initialized on GPIO4
# BH1750 initialized on I2C (SDA=21, SCL=22, addr=0x23)
# MAX4466 ADC1 initialized on GPIO34 (50 ms window)
# Blynk disabled (ENABLE_BLYNK=0) -> running in offline Serial-only mode
uptime_ms,temp_raw_c,temp_filt_c,hum_raw_pct,hum_filt_pct,heat_index_c,lux_raw,lux_filt,noise_p2p_mv,noise_rms_mv,noise_raw,noise_filt,score_noise,score_light,score_thermal,score_total,grade,warnings
2504,24.20,24.20,55.10,55.10,24.11,412.5,412.5,38.4,11.2,19.8,19.8,100.0,100.0,100.0,100.0,EXCELLENT,NONE
5005,24.30,24.25,55.30,55.20,24.17,410.0,411.3,42.1,12.5,22.4,21.1,100.0,100.0,100.0,100.0,EXCELLENT,NONE
7506,24.40,24.30,55.50,55.30,24.23,118.0,213.4,340.5,92.4,75.4,68.2,30.5,71.1,100.0,62.1,FAIR,HIGH_NOISE
10008,24.50,24.35,55.60,55.38,24.29,95.0,132.0,395.0,108.0,79.5,71.8,24.0,44.0,100.0,50.0,FAIR,LOW_LIGHT|HIGH_NOISE
```

---

## 5. Host-Side Logged CSV Convention (`data/*.csv`)

When the Python serial logger (`python/serial_logger.py`) saves records to disk under `data/`, it prepends **`host_timestamp`** as the first column (ISO-8601 format with timezone or local timestamp, e.g., `2026-12-25T10:35:12.418+07:00`), producing a **19-column CSV**:

```csv
host_timestamp,uptime_ms,temp_raw_c,temp_filt_c,hum_raw_pct,hum_filt_pct,heat_index_c,lux_raw,lux_filt,noise_p2p_mv,noise_rms_mv,noise_raw,noise_filt,score_noise,score_light,score_thermal,score_total,grade,warnings
2026-12-25T10:35:12.418+07:00,2504,24.20,24.20,55.10,55.10,24.11,412.5,412.5,38.4,11.2,19.8,19.8,100.0,100.0,100.0,100.0,EXCELLENT,NONE
```

- Analysis scripts (`python/analyze_and_plot.py`) should accept **both** 19-column host-logged CSVs (using `host_timestamp` for wall-clock axes) and raw 18-column ESP32 CSVs (falling back to `uptime_ms / 1000.0` elapsed seconds).

---

## 6. Sensor Dropout & Error Handling

- If DHT22 fails a read cycle (`isnan`), `temp_raw_c` / `hum_raw_pct` are emitted as `nan`, while `MovingAverageFilter` retains its last valid filtered value (`temp_filt_c`, `hum_filt_pct`) so scoring remains stable without crashing. Firmware also prints a `# WARN: DHT22 read failed` comment line.
- If BH1750 fails or returns a negative error value, `lux_raw` is emitted as `nan` and `lux_filt` holds its last valid reading.
- Python tools must parse `nan` cleanly using `pandas.to_numeric(..., errors="coerce")` or `float("nan")`.
