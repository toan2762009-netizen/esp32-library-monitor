#ifndef LIBMON_CONFIG_H
#define LIBMON_CONFIG_H

#include <stddef.h>
#include <stdint.h>

// =============================================================================
// Serial CSV Protocol Macros
// =============================================================================
#define LOG_PREFIX "# "
#define CSV_HEADER \
    "uptime_ms,temp_raw_c,temp_filt_c,hum_raw_pct,hum_filt_pct," \
    "heat_index_c,lux_raw,lux_filt,noise_p2p_mv,noise_rms_mv," \
    "noise_raw,noise_filt,score_noise,score_light,score_thermal," \
    "score_total,grade,warnings"

namespace libmon {

// =============================================================================
// Hardware Pin Mapping (ESP32-CP210-M / ESP32 Dev Module)
// =============================================================================
constexpr uint8_t PIN_DHT22       = 4;     // GPIO4  - DHT22 3-pin module DATA
constexpr uint8_t PIN_I2C_SDA     = 21;    // GPIO21 - I2C SDA (BH1750 GY-302)
constexpr uint8_t PIN_I2C_SCL     = 22;    // GPIO22 - I2C SCL (BH1750 GY-302)
constexpr uint8_t BH1750_I2C_ADDR = 0x23;  // BH1750 default address (ADDR=LOW/NC)
constexpr uint8_t PIN_MAX4466     = 34;    // GPIO34 - ADC1_CH6 (avoids ADC2/Wi-Fi conflict)

// =============================================================================
// Serial, Timing & ADC Configuration
// =============================================================================
constexpr uint32_t SERIAL_BAUD_RATE   = 115200;  // USB-UART baud rate
constexpr uint32_t SAMPLE_INTERVAL_MS = 2500;    // >= 2000 ms for DHT22 & 2-3 s for Blynk
constexpr uint32_t NOISE_WINDOW_MS    = 50;      // 50 ms sampling window for MAX4466
constexpr uint16_t ADC_MAX_COUNTS     = 4095;    // 12-bit ESP32 ADC full-scale count
constexpr float    ADC_VREF_MV        = 3300.0f; // 3.3V ADC reference in millivolts

// =============================================================================
// Signal Filtering Configuration
// =============================================================================
constexpr size_t MA_WINDOW_SIZE = 5;  // Moving Average filter window (N = 5)

// =============================================================================
// MAX4466 Fixed-Gain (3.3V) Noise Calibration Constants
//
// Acoustic amplitude is mapped logarithmically (perceptual dB-like curve) from
// quiet-floor to loud-ceiling into [0.0, 100.0] for both AC RMS and Peak-to-Peak,
// then blended (70% RMS for sustained loudness + 30% P2P for sharp transients).
// =============================================================================
constexpr float NOISE_RMS_QUIET_MV     = 5.0f;    // Quiet library floor (mV AC RMS)
constexpr float NOISE_RMS_LOUD_MV      = 250.0f;  // Loud room ceiling (mV AC RMS)
constexpr float NOISE_P2P_QUIET_MV     = 20.0f;   // Quiet library floor (mV P2P)
constexpr float NOISE_P2P_LOUD_MV      = 800.0f;  // Loud room ceiling (mV P2P)
constexpr float NOISE_BLEND_RMS_WEIGHT = 0.70f;   // Weight of RMS sub-index
constexpr float NOISE_BLEND_P2P_WEIGHT = 0.30f;   // Weight of P2P sub-index

// =============================================================================
// Study Environment Scoring Weights (must sum to 1.0)
// =============================================================================
constexpr float WEIGHT_NOISE   = 0.40f;
constexpr float WEIGHT_LIGHT   = 0.35f;
constexpr float WEIGHT_THERMAL = 0.25f;

// =============================================================================
// Scoring Thresholds & Warning Boundaries
// =============================================================================
// Light (Lux)
constexpr float LIGHT_MIN_ZERO_LUX  = 0.0f;     // <= 0 Lux    -> 0 pts
constexpr float LIGHT_WARN_LOW_LUX  = 150.0f;   // < 150 Lux   -> WARN_LOW_LIGHT
constexpr float LIGHT_IDEAL_MIN_LUX = 300.0f;   // 300-500 Lux -> 100 pts
constexpr float LIGHT_IDEAL_MAX_LUX = 500.0f;
constexpr float LIGHT_WARN_HIGH_LUX = 1000.0f;  // > 1000 Lux  -> WARN_HIGH_LIGHT
constexpr float LIGHT_MAX_ZERO_LUX  = 1500.0f;  // >= 1500 Lux -> 0 pts (glare)

// Temperature (degrees Celsius)
constexpr float TEMP_MIN_ZERO_C  = 14.0f;  // <= 14 C    -> 0 pts
constexpr float TEMP_WARN_LOW_C  = 18.0f;  // < 18 C     -> WARN_TEMP_OUT_OF_RANGE
constexpr float TEMP_IDEAL_MIN_C = 22.0f;  // 22-26 C    -> 100 pts
constexpr float TEMP_IDEAL_MAX_C = 26.0f;
constexpr float TEMP_WARN_HIGH_C = 30.0f;  // > 30 C     -> WARN_TEMP_OUT_OF_RANGE
constexpr float TEMP_MAX_ZERO_C  = 34.0f;  // >= 34 C    -> 0 pts

// Relative Humidity (% RH)
constexpr float HUM_MIN_ZERO_PCT  = 20.0f;  // <= 20% RH  -> 0 pts
constexpr float HUM_WARN_LOW_PCT  = 30.0f;  // < 30% RH   -> WARN_HUM_OUT_OF_RANGE
constexpr float HUM_IDEAL_MIN_PCT = 45.0f;  // 45-65% RH  -> 100 pts
constexpr float HUM_IDEAL_MAX_PCT = 65.0f;
constexpr float HUM_WARN_HIGH_PCT = 75.0f;  // > 75% RH   -> WARN_HUM_OUT_OF_RANGE
constexpr float HUM_MAX_ZERO_PCT  = 90.0f;  // >= 90% RH  -> 0 pts

// Relative Noise Index (0 - 100)
constexpr float NOISE_IDEAL_MAX  = 30.0f;  // <= 30      -> 100 pts
constexpr float NOISE_WARN_HIGH  = 65.0f;  // >= 65      -> WARN_HIGH_NOISE
constexpr float NOISE_ZERO_POINT = 85.0f;  // >= 85      -> 0 pts

// Overall Grade Thresholds (0 - 100)
constexpr float GRADE_EXCELLENT_MIN = 85.0f;  // >= 85 -> EXCELLENT
constexpr float GRADE_GOOD_MIN      = 70.0f;  // >= 70 -> GOOD
constexpr float GRADE_FAIR_MIN      = 50.0f;  // >= 50 -> FAIR (< 50 -> POOR)

// =============================================================================
// Blynk IoT Virtual Pin Assignments
// =============================================================================
constexpr uint8_t VPIN_TEMP     = 0;  // V0: Filtered Temperature (deg C)
constexpr uint8_t VPIN_HUMIDITY = 1;  // V1: Filtered Humidity (% RH)
constexpr uint8_t VPIN_LUX      = 2;  // V2: Filtered Illuminance (Lux)
constexpr uint8_t VPIN_NOISE    = 3;  // V3: Filtered Noise Index (0-100)
constexpr uint8_t VPIN_SCORE    = 4;  // V4: Total Study Score (0-100)

}  // namespace libmon

#endif  // LIBMON_CONFIG_H
