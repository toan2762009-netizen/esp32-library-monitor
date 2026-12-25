#ifndef LIBMON_SIGNAL_PROCESSING_H
#define LIBMON_SIGNAL_PROCESSING_H

#include <cmath>
#include <limits>
#include <stddef.h>
#include <stdint.h>

#include "config.h"

namespace libmon {

// =============================================================================
// Utility Helpers
// =============================================================================
inline float clampf(float val, float lo, float hi) {
    if (val < lo) {
        return lo;
    }
    if (val > hi) {
        return hi;
    }
    return val;
}

// =============================================================================
// MovingAverageFilter<N>
//
// Fixed-size circular-buffer Moving Average filter with zero dynamic memory
// allocation. Non-finite samples (NaN, +/-Inf) are ignored so sensor dropouts
// do not poison the filter state; the last valid output (or 0.0f if empty)
// is returned instead.
// =============================================================================
template <size_t N = MA_WINDOW_SIZE>
class MovingAverageFilter {
    static_assert(N > 0, "MovingAverageFilter window size N must be > 0");

public:
    MovingAverageFilter() {
        reset();
    }

    void reset() {
        for (size_t i = 0; i < N; ++i) {
            buffer_[i] = 0.0f;
        }
        index_ = 0;
        count_ = 0;
        lastValid_ = 0.0f;
        hasValid_ = false;
    }

    float update(float sample) {
        if (!std::isfinite(sample)) {
            return hasValid_ ? lastValid_ : 0.0f;
        }

        buffer_[index_] = sample;
        index_ = (index_ + 1) % N;
        if (count_ < N) {
            ++count_;
        }

        // Re-summing N elements avoids cumulative floating-point drift over
        // long-running deployments while costing only N additions.
        double sum = 0.0;
        for (size_t i = 0; i < count_; ++i) {
            sum += static_cast<double>(buffer_[i]);
        }
        lastValid_ = static_cast<float>(sum / static_cast<double>(count_));
        hasValid_ = true;
        return lastValid_;
    }

    float value() const {
        return hasValid_ ? lastValid_ : 0.0f;
    }

    size_t count() const {
        return count_;
    }

    bool isFull() const {
        return count_ == N;
    }

    constexpr size_t capacity() const {
        return N;
    }

private:
    float  buffer_[N];
    size_t index_;
    size_t count_;
    float  lastValid_;
    bool   hasValid_;
};

// =============================================================================
// NoiseMeasurement & NoiseWindowAccumulator (MAX4466 50 ms Window)
// =============================================================================
struct NoiseMeasurement {
    float    dcOffsetMv;
    float    peakToPeakMv;
    float    rmsMv;
    float    noiseIndex;
    uint32_t sampleCount;
};

// Maps a positive amplitude in [quietVal, loudVal] to [0.0f, 100.0f] using a
// perceptual logarithmic (dB-like) curve. Strictly monotonic and bounded.
inline float logMapTo100(float val, float quietVal, float loudVal) {
    if (!std::isfinite(val) || val <= quietVal) {
        return 0.0f;
    }
    if (val >= loudVal) {
        return 100.0f;
    }
    if (quietVal <= 0.0f || loudVal <= quietVal) {
        return 0.0f;
    }
    const float num = std::log10(val / quietVal);
    const float den = std::log10(loudVal / quietVal);
    if (den <= 0.0f) {
        return 0.0f;
    }
    return clampf((num / den) * 100.0f, 0.0f, 100.0f);
}

// Blends logarithmic AC RMS index (70%, sustained ambient loudness) and
// Peak-to-Peak index (30%, sharp transient events) into [0.0f, 100.0f].
inline float mapNoiseToIndex(float rmsMv, float peakToPeakMv) {
    const float rmsIdx = logMapTo100(rmsMv, NOISE_RMS_QUIET_MV, NOISE_RMS_LOUD_MV);
    const float p2pIdx = logMapTo100(peakToPeakMv, NOISE_P2P_QUIET_MV, NOISE_P2P_LOUD_MV);
    return clampf(
        NOISE_BLEND_RMS_WEIGHT * rmsIdx + NOISE_BLEND_P2P_WEIGHT * p2pIdx,
        0.0f,
        100.0f
    );
}

// Streaming O(1)-RAM accumulator using Welford's numerically stable online
// variance algorithm to remove the ~1.65V DC bias of the MAX4466 microphone
// and compute AC RMS, Peak-to-Peak voltage (mV), and relative Noise Index.
class NoiseWindowAccumulator {
public:
    NoiseWindowAccumulator() {
        reset();
    }

    void reset() {
        count_ = 0;
        meanMv_ = 0.0;
        m2Mv_ = 0.0;
        minMv_ = 0.0f;
        maxMv_ = 0.0f;
    }

    void addAdcSample(uint16_t rawAdc) {
        const uint16_t clamped = (rawAdc > ADC_MAX_COUNTS) ? ADC_MAX_COUNTS : rawAdc;
        const float mv = (static_cast<float>(clamped) / static_cast<float>(ADC_MAX_COUNTS))
                       * ADC_VREF_MV;
        addMillivoltSample(mv);
    }

    void addMillivoltSample(float mv) {
        if (!std::isfinite(mv)) {
            return;
        }

        if (count_ == 0) {
            minMv_ = mv;
            maxMv_ = mv;
        } else {
            if (mv < minMv_) {
                minMv_ = mv;
            }
            if (mv > maxMv_) {
                maxMv_ = mv;
            }
        }

        ++count_;
        const double x = static_cast<double>(mv);
        const double delta = x - meanMv_;
        meanMv_ += delta / static_cast<double>(count_);
        const double delta2 = x - meanMv_;
        m2Mv_ += delta * delta2;
    }

    NoiseMeasurement finalize() const {
        NoiseMeasurement result = {0.0f, 0.0f, 0.0f, 0.0f, 0};
        if (count_ == 0) {
            return result;
        }

        result.dcOffsetMv = static_cast<float>(meanMv_);
        result.peakToPeakMv = maxMv_ - minMv_;

        const double variance = m2Mv_ / static_cast<double>(count_);
        result.rmsMv = static_cast<float>(std::sqrt(variance > 0.0 ? variance : 0.0));
        result.noiseIndex = mapNoiseToIndex(result.rmsMv, result.peakToPeakMv);
        result.sampleCount = count_;
        return result;
    }

private:
    uint32_t count_;
    double   meanMv_;
    double   m2Mv_;
    float    minMv_;
    float    maxMv_;
};

// =============================================================================
// Heat Index Computation (NOAA NWS Steadman / Rothfusz Regression in deg C)
//
// Converts Celsius to Fahrenheit, computes Steadman's simple formula, and when
// the averaged result is >= 80 deg F applies the full Rothfusz regression with
// low-humidity (<13% RH) and high-humidity (>85% RH) NWS adjustments.
// Returns quiet_NaN if either input is non-finite.
// =============================================================================
inline float computeHeatIndexC(float tempC, float humidityPct) {
    if (!std::isfinite(tempC) || !std::isfinite(humidityPct)) {
        return std::numeric_limits<float>::quiet_NaN();
    }

    const float tF = tempC * 1.8f + 32.0f;
    const float rh = clampf(humidityPct, 0.0f, 100.0f);

    // Steadman simple approximation (NOAA NWS Step 1)
    float hiF = 0.5f * (tF + 61.0f + ((tF - 68.0f) * 1.2f) + (rh * 0.094f));

    // Apply full Rothfusz regression when averaged HI >= 80 deg F
    if ((hiF + tF) * 0.5f >= 80.0f) {
        hiF = -42.379f
            + 2.04901523f * tF
            + 10.14333127f * rh
            - 0.22475541f * tF * rh
            - 0.00683783f * tF * tF
            - 0.05481717f * rh * rh
            + 0.00122874f * tF * tF * rh
            + 0.00085282f * tF * rh * rh
            - 0.00000199f * tF * tF * rh * rh;

        if (rh < 13.0f && tF >= 80.0f && tF <= 112.0f) {
            const float adj = ((13.0f - rh) / 4.0f)
                            * std::sqrt((17.0f - std::fabs(tF - 95.0f)) / 17.0f);
            hiF -= adj;
        } else if (rh > 85.0f && tF >= 80.0f && tF <= 87.0f) {
            const float adj = ((rh - 85.0f) / 10.0f) * ((87.0f - tF) / 5.0f);
            hiF += adj;
        }
    }

    return (hiF - 32.0f) * (5.0f / 9.0f);
}

}  // namespace libmon

#endif  // LIBMON_SIGNAL_PROCESSING_H
