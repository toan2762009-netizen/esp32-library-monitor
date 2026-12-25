// =============================================================================
// test_bh1750 - Standalone BH1750 (GY-302) light sensor test (ESP32-CP210-M)
//
// Wiring: VCC -> 3V3, GND -> GND, SDA -> GPIO21, SCL -> GPIO22, ADDR -> GND/NC (0x23)
// Libraries: <Wire.h> (built in), "BH1750" by Christopher Laws
// Serial Monitor: 115200 baud. All diagnostic lines start with "# ".
// =============================================================================
#include <Wire.h>
#include <BH1750.h>

constexpr uint8_t  PIN_I2C_SDA        = 21;
constexpr uint8_t  PIN_I2C_SCL        = 22;
constexpr uint8_t  BH1750_I2C_ADDR    = 0x23;
constexpr uint32_t SERIAL_BAUD_RATE   = 115200;
constexpr uint32_t READ_INTERVAL_MS   = 1000;

BH1750 lightMeter(BH1750_I2C_ADDR);

uint32_t lastReadMs  = 0;
bool     sensorReady = false;
uint8_t  failStreak  = 0;

void scanI2CBus() {
    Serial.println("# Scanning I2C bus (SDA=GPIO21, SCL=GPIO22)...");
    uint8_t found = 0;
    for (uint8_t addr = 1; addr < 127; ++addr) {
        Wire.beginTransmission(addr);
        const uint8_t err = Wire.endTransmission();
        if (err == 0) {
            ++found;
            Serial.print("#   Found device at 0x");
            if (addr < 16) {
                Serial.print('0');
            }
            Serial.print(addr, HEX);
            if (addr == 0x23) {
                Serial.print("  <- BH1750 (ADDR low/NC) - expected");
            } else if (addr == 0x5C) {
                Serial.print("  <- BH1750 with ADDR pin HIGH (change BH1750_I2C_ADDR to 0x5C!)");
            }
            Serial.println();
        }
    }
    if (found == 0) {
        Serial.println("# WARN: No I2C devices found. Check VCC(3V3)/GND/SDA(21)/SCL(22) wiring.");
    } else {
        Serial.print("# I2C scan done, devices found: ");
        Serial.println(found);
    }
}

bool initSensor() {
    return lightMeter.begin(BH1750::CONTINUOUS_HIGH_RES_MODE, BH1750_I2C_ADDR, &Wire);
}

const char* classifyLux(float lux) {
    if (lux < 150.0f)  return "LOW_LIGHT";
    if (lux < 300.0f)  return "BELOW_IDEAL";
    if (lux <= 500.0f) return "IDEAL";
    if (lux <= 1000.0f) return "BRIGHT";
    return "HIGH_LIGHT";
}

void setup() {
    Serial.begin(SERIAL_BAUD_RATE);
    delay(1000);
    Serial.println();
    Serial.println("# ==== BH1750 Test (ESP32) ====");
    Wire.begin(PIN_I2C_SDA, PIN_I2C_SCL);
    scanI2CBus();

    sensorReady = initSensor();
    if (sensorReady) {
        Serial.println("# BH1750 initialized: CONTINUOUS_HIGH_RES_MODE @ 0x23");
    } else {
        Serial.println("# ERROR: BH1750 init failed at 0x23. Check the I2C scan above (0x5C = ADDR pin high).");
    }
    lastReadMs = millis() - READ_INTERVAL_MS;
}

void loop() {
    const uint32_t now = millis();
    if (now - lastReadMs < READ_INTERVAL_MS) {
        return;
    }
    lastReadMs = now;

    if (!sensorReady) {
        sensorReady = initSensor();
        Serial.println(sensorReady ? "# BH1750 re-init OK" : "# WARN: BH1750 not responding (re-init failed)");
        if (!sensorReady) {
            return;
        }
    }

    const float lux = lightMeter.readLightLevel();
    if (lux < 0.0f) {
        Serial.print("# WARN: BH1750 read error (value=");
        Serial.print(lux, 1);
        Serial.println("). Check wiring; attempting re-init.");
        if (++failStreak >= 3) {
            sensorReady = false;
            failStreak = 0;
        }
        return;
    }
    failStreak = 0;

    Serial.print("# t=");
    Serial.print(now);
    Serial.print(" ms | Lux: ");
    Serial.print(lux, 1);
    Serial.print(" lx | ");
    Serial.println(classifyLux(lux));
}
