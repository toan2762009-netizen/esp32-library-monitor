// =============================================================================
// test_dht22 - Standalone DHT22 sensor test (ESP32-CP210-M)
//
// Wiring (DHT22 3-pin module): VCC -> 3V3, GND -> GND, DATA -> GPIO4
// Libraries (Library Manager): "DHT sensor library" + "Adafruit Unified Sensor"
// Serial Monitor: 115200 baud. All diagnostic lines start with "# ".
// =============================================================================
#include <DHT.h>

constexpr uint8_t  PIN_DHT22           = 4;        // GPIO4
constexpr uint32_t SERIAL_BAUD_RATE    = 115200;
constexpr uint32_t READ_INTERVAL_MS    = 2500;     // DHT22 needs >= 2000 ms

// Library "ideal" study ranges (same as firmware/library_monitor_station/config.h)
constexpr float TEMP_IDEAL_MIN_C  = 22.0f;
constexpr float TEMP_IDEAL_MAX_C  = 26.0f;
constexpr float HUM_IDEAL_MIN_PCT = 45.0f;
constexpr float HUM_IDEAL_MAX_PCT = 65.0f;

DHT dht(PIN_DHT22, DHT22);

uint32_t lastReadMs      = 0;
uint32_t okCount         = 0;
uint32_t errCount        = 0;
uint8_t  consecutiveErrs = 0;

void printTroubleshooting() {
    Serial.println("# HINT: DHT22 read failed (NaN). Check:");
    Serial.println("#   1) DATA wire on GPIO4, VCC on 3V3, GND on GND (module has built-in pull-up)");
    Serial.println("#   2) Loose/dupont jumper or swapped VCC/DATA pins");
    Serial.println("#   3) Bare 4-pin DHT22 (not 3-pin module) needs a 4.7k-10k pull-up DATA->VCC");
    Serial.println("#   4) Reads faster than every 2 s fail; sensor may need ~1 s to settle after power-up");
    Serial.println("#   5) Make sure the sensor type is DHT22 (AM2302), not DHT11");
}

void setup() {
    Serial.begin(SERIAL_BAUD_RATE);
    delay(1000);  // let USB-UART settle
    Serial.println();
    Serial.println("# ==== DHT22 Test (ESP32) ====");
    Serial.println("# DHT22 DATA on GPIO4, read interval 2500 ms");
    dht.begin();
    Serial.println("# Waiting for first reading...");
    lastReadMs = millis() - READ_INTERVAL_MS;  // read as soon as loop() starts (after ~2 s settle below)
    delay(1500);                               // DHT22 power-up settle
}

void loop() {
    const uint32_t now = millis();
    if (now - lastReadMs < READ_INTERVAL_MS) {
        return;  // non-blocking: nothing to do yet
    }
    lastReadMs = now;

    const float humPct = dht.readHumidity();
    const float tempC  = dht.readTemperature();  // Celsius

    if (isnan(humPct) || isnan(tempC)) {
        ++errCount;
        if (consecutiveErrs < 255) {
            ++consecutiveErrs;
        }
        Serial.print("# WARN: DHT22 read failed (NaN) - errors so far: ");
        Serial.print(errCount);
        Serial.print(" / ");
        Serial.println(okCount + errCount);
        if (consecutiveErrs == 1 || consecutiveErrs % 5 == 0) {
            printTroubleshooting();
        }
        return;
    }

    ++okCount;
    consecutiveErrs = 0;
    const float heatIndexC = dht.computeHeatIndex(tempC, humPct, false);  // false = Celsius

    const bool tempOk = (tempC >= TEMP_IDEAL_MIN_C && tempC <= TEMP_IDEAL_MAX_C);
    const bool humOk  = (humPct >= HUM_IDEAL_MIN_PCT && humPct <= HUM_IDEAL_MAX_PCT);

    Serial.print("# t=");
    Serial.print(now);
    Serial.print(" ms | Temp: ");
    Serial.print(tempC, 1);
    Serial.print(" C | Humidity: ");
    Serial.print(humPct, 1);
    Serial.print(" %RH | Heat Index: ");
    Serial.print(heatIndexC, 1);
    Serial.println(" C");

    Serial.print("#   Temp ");
    Serial.print(tempOk ? "IN" : "OUT OF");
    Serial.print(" ideal range (22-26 C) | Humidity ");
    Serial.print(humOk ? "IN" : "OUT OF");
    Serial.println(" ideal range (45-65 %RH)");
}
