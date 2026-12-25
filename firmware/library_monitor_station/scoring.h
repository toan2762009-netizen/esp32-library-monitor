#ifndef LIBMON_SCORING_H
#define LIBMON_SCORING_H

#include <cmath>
#include <stddef.h>
#include <stdint.h>

#include "config.h"

namespace libmon {

// =============================================================================
// Warning Bitmask Flags
// =============================================================================
enum WarningFlag : uint8_t {
    WARN_NONE              = 0,
    WARN_LOW_LIGHT         = 1u << 0,
    WARN_HIGH_LIGHT        = 1u << 1,
    WARN_HIGH_NOISE        = 1u << 2,
    WARN_TEMP_OUT_OF_RANGE = 1u << 3,
    WARN_HUM_OUT_OF_RANGE  = 1u << 4
};

// =============================================================================
// Study Environment Evaluation Result
// =============================================================================
struct StudyScoreResult {
    float       noiseScore;
    float       lightScore;
    float       tempScore;
    float       humScore;
    float       thermalScore;
    float       totalScore;
    uint8_t     warningFlags;
    const char* grade;
};

// =============================================================================
// Individual Sub-Score Functions (all return values in [0.0f, 100.0f])
// =============================================================================

// Noise Index (0-100):
//   <= 30 -> 100 pts; >= 85 -> 0 pts; linear decay in (30, 85).
inline float scoreNoise(float noiseLevel) {
    if (!std::isfinite(noiseLevel)) {
        return 0.0f;
    }
    if (noiseLevel <= NOISE_IDEAL_MAX) {
        return 100.0f;
    }
    if (noiseLevel >= NOISE_ZERO_POINT) {
        return 0.0f;
    }
    return 100.0f * (NOISE_ZERO_POINT - noiseLevel)
         / (NOISE_ZERO_POINT - NOISE_IDEAL_MAX);
}

// Illuminance (Lux):
//   [300, 500] -> 100 pts
//   (0, 300)   -> linear ramp from 0 to 100
//   (500, 1500)-> linear decay from 100 to 0 (glare)
//   <= 0 or >= 1500 -> 0 pts
inline float scoreLight(float lux) {
    if (!std::isfinite(lux) || lux <= LIGHT_MIN_ZERO_LUX) {
        return 0.0f;
    }
    if (lux >= LIGHT_IDEAL_MIN_LUX && lux <= LIGHT_IDEAL_MAX_LUX) {
        return 100.0f;
    }
    if (lux < LIGHT_IDEAL_MIN_LUX) {
        return 100.0f * (lux - LIGHT_MIN_ZERO_LUX)
             / (LIGHT_IDEAL_MIN_LUX - LIGHT_MIN_ZERO_LUX);
    }
    if (lux >= LIGHT_MAX_ZERO_LUX) {
        return 0.0f;
    }
    return 100.0f * (LIGHT_MAX_ZERO_LUX - lux)
         / (LIGHT_MAX_ZERO_LUX - LIGHT_IDEAL_MAX_LUX);
}

// Temperature (deg C):
//   [22, 26] -> 100 pts; <= 14 or >= 34 -> 0 pts; piecewise linear ramps.
inline float scoreTemperature(float tempC) {
    if (!std::isfinite(tempC)) {
        return 0.0f;
    }
    if (tempC >= TEMP_IDEAL_MIN_C && tempC <= TEMP_IDEAL_MAX_C) {
        return 100.0f;
    }
    if (tempC <= TEMP_MIN_ZERO_C || tempC >= TEMP_MAX_ZERO_C) {
        return 0.0f;
    }
    if (tempC < TEMP_IDEAL_MIN_C) {
        return 100.0f * (tempC - TEMP_MIN_ZERO_C)
             / (TEMP_IDEAL_MIN_C - TEMP_MIN_ZERO_C);
    }
    return 100.0f * (TEMP_MAX_ZERO_C - tempC)
         / (TEMP_MAX_ZERO_C - TEMP_IDEAL_MAX_C);
}

// Relative Humidity (% RH):
//   [45, 65] -> 100 pts; <= 20 or >= 90 -> 0 pts; piecewise linear ramps.
inline float scoreHumidity(float humPct) {
    if (!std::isfinite(humPct)) {
        return 0.0f;
    }
    if (humPct >= HUM_IDEAL_MIN_PCT && humPct <= HUM_IDEAL_MAX_PCT) {
        return 100.0f;
    }
    if (humPct <= HUM_MIN_ZERO_PCT || humPct >= HUM_MAX_ZERO_PCT) {
        return 0.0f;
    }
    if (humPct < HUM_IDEAL_MIN_PCT) {
        return 100.0f * (humPct - HUM_MIN_ZERO_PCT)
             / (HUM_IDEAL_MIN_PCT - HUM_MIN_ZERO_PCT);
    }
    return 100.0f * (HUM_MAX_ZERO_PCT - humPct)
         / (HUM_MAX_ZERO_PCT - HUM_IDEAL_MAX_PCT);
}

// Thermal Comfort Sub-Score: equal-weight average of temperature & humidity.
inline float scoreThermal(float tempC, float humPct) {
    return 0.5f * (scoreTemperature(tempC) + scoreHumidity(humPct));
}

// Maps total score [0, 100] to discrete qualitative grade string.
inline const char* gradeFromScore(float totalScore) {
    if (!std::isfinite(totalScore)) {
        return "POOR";
    }
    if (totalScore >= GRADE_EXCELLENT_MIN) {
        return "EXCELLENT";
    }
    if (totalScore >= GRADE_GOOD_MIN) {
        return "GOOD";
    }
    if (totalScore >= GRADE_FAIR_MIN) {
        return "FAIR";
    }
    return "POOR";
}

// =============================================================================
// Full Environment Evaluation
// =============================================================================
inline StudyScoreResult evaluateEnvironment(
    float tempC,
    float humPct,
    float lux,
    float noiseLevel
) {
    StudyScoreResult res;
    res.noiseScore   = scoreNoise(noiseLevel);
    res.lightScore   = scoreLight(lux);
    res.tempScore    = scoreTemperature(tempC);
    res.humScore     = scoreHumidity(humPct);
    res.thermalScore = 0.5f * (res.tempScore + res.humScore);

    float total = WEIGHT_NOISE * res.noiseScore
                + WEIGHT_LIGHT * res.lightScore
                + WEIGHT_THERMAL * res.thermalScore;
    if (total < 0.0f) {
        total = 0.0f;
    } else if (total > 100.0f) {
        total = 100.0f;
    }
    res.totalScore = total;

    uint8_t flags = WARN_NONE;
    if (std::isfinite(lux) && lux < LIGHT_WARN_LOW_LUX) {
        flags |= WARN_LOW_LIGHT;
    }
    if (std::isfinite(lux) && lux > LIGHT_WARN_HIGH_LUX) {
        flags |= WARN_HIGH_LIGHT;
    }
    if (std::isfinite(noiseLevel) && noiseLevel >= NOISE_WARN_HIGH) {
        flags |= WARN_HIGH_NOISE;
    }
    if (std::isfinite(tempC) && (tempC < TEMP_WARN_LOW_C || tempC > TEMP_WARN_HIGH_C)) {
        flags |= WARN_TEMP_OUT_OF_RANGE;
    }
    if (std::isfinite(humPct) && (humPct < HUM_WARN_LOW_PCT || humPct > HUM_WARN_HIGH_PCT)) {
        flags |= WARN_HUM_OUT_OF_RANGE;
    }
    res.warningFlags = flags;
    res.grade = gradeFromScore(res.totalScore);
    return res;
}

// =============================================================================
// Zero-Heap Warning Flag Formatter
//
// Writes "NONE" or pipe-separated warning names (e.g. "LOW_LIGHT|HIGH_NOISE")
// into `buf`, always null-terminating when `buf != nullptr && bufSize > 0`.
// =============================================================================
inline void formatWarnings(uint8_t flags, char* buf, size_t bufSize) {
    if (buf == nullptr || bufSize == 0) {
        return;
    }

    auto appendStr = [&](size_t& pos, const char* s) {
        while (*s != '\0' && pos + 1 < bufSize) {
            buf[pos++] = *s++;
        }
    };

    size_t pos = 0;
    if (flags == WARN_NONE) {
        appendStr(pos, "NONE");
        buf[pos] = '\0';
        return;
    }

    struct FlagEntry {
        uint8_t     mask;
        const char* label;
    };
    static constexpr FlagEntry kEntries[] = {
        {WARN_LOW_LIGHT,         "LOW_LIGHT"},
        {WARN_HIGH_LIGHT,        "HIGH_LIGHT"},
        {WARN_HIGH_NOISE,        "HIGH_NOISE"},
        {WARN_TEMP_OUT_OF_RANGE, "TEMP_OUT_OF_RANGE"},
        {WARN_HUM_OUT_OF_RANGE,  "HUM_OUT_OF_RANGE"}
    };

    bool first = true;
    for (size_t i = 0; i < (sizeof(kEntries) / sizeof(kEntries[0])); ++i) {
        if ((flags & kEntries[i].mask) != 0) {
            if (!first) {
                appendStr(pos, "|");
            }
            appendStr(pos, kEntries[i].label);
            first = false;
        }
    }

    if (first) {
        // Fallback if an unknown flag bit was passed
        appendStr(pos, "NONE");
    }
    buf[pos] = '\0';
}

}  // namespace libmon

#endif  // LIBMON_SCORING_H
