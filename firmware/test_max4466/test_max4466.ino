// =============================================================================
// test_max4466 - Standalone MAX4466 microphone test (ESP32-CP210-M)
//
// Wiring: VCC -> 3V3, GND -> GND, OUT -> GPIO34 (ADC1_CH6, safe with Wi-Fi)
// Serial Monitor: 115200 baud. All diagnostic lines start with "# ".
// Try: silence -> talking -> clapping and watch RMS / P2P / Noise Index / bar.
//
// Constants below mirror firmware/library_monitor_station/config.h and
// signal_processing.h (logarithmic 70% RMS + 30% P2P blend).
// =============================================================================
#include <math.h>

constexpr uint8_t  PIN_MAX4466       = 34;
constexpr uint32_t SERIAL_BAUD_RATE  = 115200;
constexpr uint32_t NOISE_WINDOW_MS   = 50;
constexpr uint32_t PRINT_INTERVAL_MS = 500;

constexpr float NOISE_RMS_QUIET_MV     = 5.0f;
constexpr float NOISE_RMS_LOUD_MV      = 250.0f;
constexpr float NOISE_P2P_QUIET_MV     = 20.0f;
constexpr float NOISE_P2P_LOUD_MV      = 800.0f;
constexpr float NOISE_BLEND_RMS_WEIGHT = 0.70f;
constexpr float NOISE_BLEND_P2P_WEIGHT = 0.30f;

float clampf(float v, float lo, float hi) {
    return v < lo ? lo : (v > hi ? hi : v);
}

float logMapTo100(float val, float quietVal, float loudVal) {
    if (!isfinite(val) || val <= quietVal) return 0.0f;
    if (val >= loudVal) return 100.0f;
    const float num = log10f(val / quietVal);
    const float den = log10f(loudVal / quietVal);
    if (den <= 0.0f) return 0.0f;
    return clampf((num / den) * 100.0f, 0.0f, 100.0f);
}

float mapNoiseToIndex(float rmsMv, float p2pMv) {
    const float rmsIdx = logMapTo100(rmsMv, NOISE_RMS_QUIET_MV, NOISE_RMS_LOUD_MV);
    const float p2pIdx = logMapTo100(p2pMv, NOISE_P2P_QUIET_MV, NOISE_P2P_LOUD_MV);
    return clampf(NOISE_BLEND_RMS_WEIGHT * rmsIdx + NOISE_BLEND_P2P_WEIGHT * p2pIdx, 0.0f, 100.0f);
}

uint32_t lastPrintMs = 0;

void printBar(float index) {
    constexpr int BAR_WIDTH = 40;
    const int filled = (int)lroundf(clampf(index, 0.0f, 100.0f) * BAR_WIDTH / 100.0f);
    Serial.print(" [");
    for (int i = 0; i < BAR_WIDTH; ++i) {
        Serial.print(i < filled ? '#' : '.');
    }
    Serial.print("]");
}

void setup() {
    Serial.begin(SERIAL_BAUD_RATE);
    delay(1000);
    Serial.println();
    Serial.println("# ==== MAX4466 Test (ESP32) ====");
    analogReadResolution(12);
    analogSetPinAttenuation(PIN_MAX4466, ADC_11db);
    Serial.println("# MAX4466 on GPIO34 (ADC1_CH6), 12-bit, ADC_11db, 50 ms window, print every 500 ms");
    Serial.println("# Expect DC offset ~1650 mV (VCC/2). Far from it -> check 3V3 power and wiring.");
    lastPrintMs = millis();
}

void loop() {
    // Sample continuously for NOISE_WINDOW_MS with Welford's online algorithm
    uint32_t count = 0;
    double   mean = 0.0, m2 = 0.0;
    float    minMv = 0.0f, maxMv = 0.0f;

    const uint32_t startMs = millis();
    while (millis() - startMs < NOISE_WINDOW_MS) {
        const float mv = (float)analogReadMilliVolts(PIN_MAX4466);
        if (count == 0) {
            minMv = maxMv = mv;
        } else {
            if (mv < minMv) minMv = mv;
            if (mv > maxMv) maxMv = mv;
        }
        ++count;
        const double delta = (double)mv - mean;
        mean += delta / (double)count;
        m2 += delta * ((double)mv - mean);
    }

    const uint32_t now = millis();
    if (now - lastPrintMs < PRINT_INTERVAL_MS) {
        return;
    }
    lastPrintMs = now;

    const float dcMv  = (float)mean;
    const float p2pMv = maxMv - minMv;
    const float rmsMv = (float)sqrt(count > 0 && m2 > 0.0 ? m2 / (double)count : 0.0);
    const float index = mapNoiseToIndex(rmsMv, p2pMv);

    Serial.print("# DC=");
    Serial.print(dcMv, 0);
    Serial.print(" mV | P2P=");
    Serial.print(p2pMv, 1);
    Serial.print(" mV | RMS=");
    Serial.print(rmsMv, 1);
    Serial.print(" mV | N=");
    Serial.print(count);
    Serial.print(" | Noise=");
    Serial.print(index, 1);
    printBar(index);
    if (dcMv < 1000.0f || dcMv > 2300.0f) {
        Serial.print(" WARN: DC offset far from 1650 mV");
    } else if (p2pMv >= 3200.0f) {
        Serial.print(" WARN: ADC clipping (signal near rail)");
    }
    Serial.println();
}
