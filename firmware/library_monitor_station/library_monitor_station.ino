// =============================================================================
// Library Study Environment Monitoring and Scoring Station - ESP32 Firmware
//
// Hardware (ESP32-CP210-M): DHT22 @GPIO4, BH1750 @I2C(SDA21/SCL22, 0x23),
//                           MAX4466 @GPIO34 (ADC1_CH6).
// Serial: 115200 baud. Lines starting with "# " are diagnostics; everything
// else is the 18-column CSV defined in docs/SERIAL_CSV_PROTOCOL.md.
//
// IMPORTANT: "secrets.h" must be included FIRST (Blynk 2.0 template macros),
// and BLYNK_PRINT is intentionally NOT defined to keep Serial CSV-clean.
// =============================================================================
#if __has_include("secrets.h")
#include "secrets.h"
#else
#error "Missing secrets.h! Copy secrets.h.example to secrets.h and fill in your Wi-Fi/Blynk credentials (or set ENABLE_BLYNK 0)."
#endif

#include "config.h"
#include "signal_processing.h"
#include "scoring.h"

#include <Wire.h>
#include <DHT.h>
#include <BH1750.h>

#if ENABLE_BLYNK
#include <WiFi.h>
#include <BlynkSimpleEsp32.h>
#endif

// -----------------------------------------------------------------------------
// Globals
// -----------------------------------------------------------------------------
static DHT    dht(libmon::PIN_DHT22, DHT22);
static BH1750 lightMeter(libmon::BH1750_I2C_ADDR);
static bool   bhReady = false;

static libmon::MovingAverageFilter<libmon::MA_WINDOW_SIZE> tempFilter;
static libmon::MovingAverageFilter<libmon::MA_WINDOW_SIZE> humFilter;
static libmon::MovingAverageFilter<libmon::MA_WINDOW_SIZE> luxFilter;
static libmon::MovingAverageFilter<libmon::MA_WINDOW_SIZE> noiseFilter;

static uint32_t lastSampleMs = 0;

#if ENABLE_BLYNK
static constexpr uint32_t NET_RETRY_INTERVAL_MS = 15000;
static uint32_t lastNetRetryMs = 0;
#endif

// -----------------------------------------------------------------------------
// Helpers
// -----------------------------------------------------------------------------
static bool initBh1750() {
    return lightMeter.begin(BH1750::CONTINUOUS_HIGH_RES_MODE, libmon::BH1750_I2C_ADDR, &Wire);
}

// Appends "<value>," (or "nan,") to buf at position pos with given precision.
static void appendFloat(char* buf, size_t size, size_t& pos, float v, uint8_t decimals) {
    if (pos >= size) {
        return;
    }
    int n;
    if (std::isnan(v) || std::isinf(v)) {
        n = snprintf(buf + pos, size - pos, "nan,");
    } else if (decimals == 2) {
        n = snprintf(buf + pos, size - pos, "%.2f,", (double)v);
    } else {
        n = snprintf(buf + pos, size - pos, "%.1f,", (double)v);
    }
    if (n > 0) {
        pos += (size_t)n;
        if (pos >= size) {
            pos = size - 1;
        }
    }
}

#if ENABLE_BLYNK
static void connectWifiAndBlynk(uint32_t waitWifiMs) {
    if (WiFi.status() != WL_CONNECTED) {
        Serial.println(LOG_PREFIX "Wi-Fi connecting (non-blocking fall-through if unavailable)...");
        WiFi.mode(WIFI_STA);
        WiFi.begin(WIFI_SSID, WIFI_PASS);
        const uint32_t start = millis();
        while (WiFi.status() != WL_CONNECTED && millis() - start < waitWifiMs) {
            delay(100);
        }
    }
    if (WiFi.status() == WL_CONNECTED) {
        Serial.print(LOG_PREFIX "Wi-Fi connected, IP=");
        Serial.println(WiFi.localIP());
        if (!Blynk.connected()) {
            if (Blynk.connect(3000)) {
                Serial.println(LOG_PREFIX "Blynk connected");
            } else {
                Serial.println(LOG_PREFIX "WARN: Blynk connect failed, will retry");
            }
        }
    } else {
        Serial.println(LOG_PREFIX "WARN: Wi-Fi not connected yet, running offline (will retry)");
    }
}
#endif

// -----------------------------------------------------------------------------
// setup()
// -----------------------------------------------------------------------------
void setup() {
    Serial.begin(libmon::SERIAL_BAUD_RATE);
    delay(1000);  // USB-UART settle
    Serial.println();
    Serial.println(LOG_PREFIX "Library Study Environment Monitoring Station booting...");

    // DHT22
    dht.begin();
    Serial.println(LOG_PREFIX "DHT22 initialized on GPIO4");

    // BH1750
    Wire.begin(libmon::PIN_I2C_SDA, libmon::PIN_I2C_SCL);
    bhReady = initBh1750();
    if (bhReady) {
        Serial.println(LOG_PREFIX "BH1750 initialized on I2C (SDA=21, SCL=22, addr=0x23)");
    } else {
        Serial.println(LOG_PREFIX "WARN: BH1750 init failed (SDA=21, SCL=22, addr=0x23) - will retry");
    }

    // MAX4466 (ADC1_CH6 - safe with Wi-Fi)
    analogReadResolution(12);
    analogSetPinAttenuation(libmon::PIN_MAX4466, ADC_11db);
    Serial.println(LOG_PREFIX "MAX4466 ADC1 initialized on GPIO34 (50 ms window)");

#if ENABLE_BLYNK
    Blynk.config(BLYNK_AUTH_TOKEN);
    connectWifiAndBlynk(5000);
    lastNetRetryMs = millis();
#else
    Serial.println(LOG_PREFIX "Blynk disabled (ENABLE_BLYNK=0) -> running in offline Serial-only mode");
#endif

    delay(1000);  // DHT22 power-up settle
    Serial.println(CSV_HEADER);
    lastSampleMs = millis() - libmon::SAMPLE_INTERVAL_MS;  // first sample right away
}

// -----------------------------------------------------------------------------
// loop()
// -----------------------------------------------------------------------------
void loop() {
#if ENABLE_BLYNK
    if (WiFi.status() == WL_CONNECTED && Blynk.connected()) {
        Blynk.run();
    }
#endif

    const uint32_t now = millis();

#if ENABLE_BLYNK
    // Periodic non-fatal reconnect (bounded: <= ~1 s Wi-Fi wait + 3 s Blynk connect)
    if (now - lastNetRetryMs >= NET_RETRY_INTERVAL_MS &&
        (WiFi.status() != WL_CONNECTED || !Blynk.connected())) {
        lastNetRetryMs = now;
        if (WiFi.status() != WL_CONNECTED) {
            WiFi.disconnect();
        }
        connectWifiAndBlynk(1000);
    }
#endif

    if (now - lastSampleMs < libmon::SAMPLE_INTERVAL_MS) {
        return;
    }
    lastSampleMs = now;

    // 1. DHT22
    const float humRaw  = dht.readHumidity();
    const float tempRaw = dht.readTemperature();
    if (std::isnan(tempRaw) || std::isnan(humRaw)) {
        Serial.println(LOG_PREFIX "WARN: DHT22 read failed");
    }
    const float tempF = tempFilter.update(tempRaw);
    const float humF  = humFilter.update(humRaw);
    const float tempFilt = (tempFilter.count() > 0) ? tempF : NAN;
    const float humFilt  = (humFilter.count() > 0) ? humF : NAN;

    // 2. BH1750
    float luxRaw = NAN;
    if (bhReady && lightMeter.measurementReady(true)) {
        const float l = lightMeter.readLightLevel();
        if (l >= 0.0f) {
            luxRaw = l;
        }
    }
    if (std::isnan(luxRaw)) {
        Serial.println(LOG_PREFIX "WARN: BH1750 read failed");
        bhReady = initBh1750();  // lightweight re-init attempt
    }
    const float luxF    = luxFilter.update(luxRaw);
    const float luxFilt = (luxFilter.count() > 0) ? luxF : NAN;

    // 3. MAX4466 50 ms window
    libmon::NoiseWindowAccumulator noiseAcc;
    const uint32_t winStart = millis();
    while (millis() - winStart < libmon::NOISE_WINDOW_MS) {
        noiseAcc.addMillivoltSample((float)analogReadMilliVolts(libmon::PIN_MAX4466));
    }
    const libmon::NoiseMeasurement nm = noiseAcc.finalize();
    const float noiseRaw  = nm.noiseIndex;
    const float noiseFilt = noiseFilter.update(noiseRaw);

    // 4. Heat index
    const float heatIndexC = libmon::computeHeatIndexC(tempFilt, humFilt);

    // 5. Scoring
    const libmon::StudyScoreResult score =
        libmon::evaluateEnvironment(tempFilt, humFilt, luxFilt, noiseFilt);
    char warnBuf[96];
    libmon::formatWarnings(score.warningFlags, warnBuf, sizeof(warnBuf));

    // 6. CSV row (18 columns)
    char row[320];
    size_t pos = 0;
    int n = snprintf(row, sizeof(row), "%lu,", (unsigned long)now);
    pos = (n > 0) ? (size_t)n : 0;
    appendFloat(row, sizeof(row), pos, tempRaw, 2);
    appendFloat(row, sizeof(row), pos, tempFilt, 2);
    appendFloat(row, sizeof(row), pos, humRaw, 2);
    appendFloat(row, sizeof(row), pos, humFilt, 2);
    appendFloat(row, sizeof(row), pos, heatIndexC, 2);
    appendFloat(row, sizeof(row), pos, luxRaw, 1);
    appendFloat(row, sizeof(row), pos, luxFilt, 1);
    appendFloat(row, sizeof(row), pos, nm.peakToPeakMv, 1);
    appendFloat(row, sizeof(row), pos, nm.rmsMv, 1);
    appendFloat(row, sizeof(row), pos, noiseRaw, 1);
    appendFloat(row, sizeof(row), pos, noiseFilt, 1);
    appendFloat(row, sizeof(row), pos, score.noiseScore, 1);
    appendFloat(row, sizeof(row), pos, score.lightScore, 1);
    appendFloat(row, sizeof(row), pos, score.thermalScore, 1);
    appendFloat(row, sizeof(row), pos, score.totalScore, 1);
    snprintf(row + pos, sizeof(row) - pos, "%s,%s", score.grade, warnBuf);
    Serial.println(row);

    // 7. Blynk gauges
#if ENABLE_BLYNK
    if (Blynk.connected()) {
        if (!std::isnan(tempFilt)) Blynk.virtualWrite(libmon::VPIN_TEMP, tempFilt);
        if (!std::isnan(humFilt))  Blynk.virtualWrite(libmon::VPIN_HUMIDITY, humFilt);
        if (!std::isnan(luxFilt))  Blynk.virtualWrite(libmon::VPIN_LUX, luxFilt);
        Blynk.virtualWrite(libmon::VPIN_NOISE, noiseFilt);
        Blynk.virtualWrite(libmon::VPIN_SCORE, score.totalScore);
    }
#endif
}
