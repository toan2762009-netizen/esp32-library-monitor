#include <cmath>
#include <cstring>
#include <iostream>
#include <limits>
#include <string>
#include <vector>

#include "config.h"
#include "scoring.h"
#include "signal_processing.h"

namespace {

int g_checksRun = 0;
int g_checksFailed = 0;
int g_testsRun = 0;
int g_testsFailed = 0;
const char* g_currentTest = "";

void recordFailure(const char* expr, int line, const std::string& detail) {
    ++g_checksFailed;
    std::cerr << "  [FAIL] " << g_currentTest << " (line " << line << "): " << expr;
    if (!detail.empty()) {
        std::cerr << " | " << detail;
    }
    std::cerr << "\n";
}

#define EXPECT_TRUE(cond)                                                     \
    do {                                                                      \
        ++g_checksRun;                                                        \
        if (!(cond)) {                                                        \
            recordFailure(#cond, __LINE__, "expected true, got false");       \
        }                                                                     \
    } while (0)

#define EXPECT_EQ(actual, expected)                                           \
    do {                                                                      \
        ++g_checksRun;                                                        \
        const auto _act = (actual);                                           \
        const auto _exp = (expected);                                         \
        if (!(_act == _exp)) {                                                \
            recordFailure(                                                    \
                #actual " == " #expected,                                     \
                __LINE__,                                                     \
                "actual=" + std::to_string(_act) +                            \
                    ", expected=" + std::to_string(_exp));                    \
        }                                                                     \
    } while (0)

#define EXPECT_NEAR(actual, expected, tol)                                    \
    do {                                                                      \
        ++g_checksRun;                                                        \
        const double _act = static_cast<double>(actual);                      \
        const double _exp = static_cast<double>(expected);                    \
        const double _tol = static_cast<double>(tol);                         \
        if (!std::isfinite(_act) || std::fabs(_act - _exp) > _tol) {          \
            recordFailure(                                                    \
                #actual " ~= " #expected,                                     \
                __LINE__,                                                     \
                "actual=" + std::to_string(_act) +                            \
                    ", expected=" + std::to_string(_exp) +                    \
                    ", tol=" + std::to_string(_tol));                         \
        }                                                                     \
    } while (0)

#define EXPECT_STREQ(actual, expected)                                        \
    do {                                                                      \
        ++g_checksRun;                                                        \
        const char* _act = (actual);                                          \
        const char* _exp = (expected);                                        \
        if (_act == nullptr || _exp == nullptr || std::strcmp(_act, _exp) != 0) { \
            recordFailure(                                                    \
                #actual " == " #expected,                                     \
                __LINE__,                                                     \
                std::string("actual=\"") + (_act ? _act : "<null>") +         \
                    "\", expected=\"" + (_exp ? _exp : "<null>") + "\"");     \
        }                                                                     \
    } while (0)

template <typename Fn>
void runTest(const char* name, Fn fn) {
    g_currentTest = name;
    ++g_testsRun;
    const int failedBefore = g_checksFailed;
    fn();
    if (g_checksFailed == failedBefore) {
        std::cout << "[PASS] " << name << "\n";
    } else {
        ++g_testsFailed;
        std::cout << "[FAIL] " << name << "\n";
    }
}

double computeStdDev(const std::vector<float>& vals) {
    if (vals.size() < 2) {
        return 0.0;
    }
    double mean = 0.0;
    for (float v : vals) {
        mean += static_cast<double>(v);
    }
    mean /= static_cast<double>(vals.size());

    double sq = 0.0;
    for (float v : vals) {
        const double d = static_cast<double>(v) - mean;
        sq += d * d;
    }
    return std::sqrt(sq / static_cast<double>(vals.size() - 1));
}

// =============================================================================
// 1. MovingAverageFilter<5> Tests
// =============================================================================
void testMovingAverageBasicAndWarmup() {
    libmon::MovingAverageFilter<5> f;

    // Empty initial state
    EXPECT_EQ(f.capacity(), static_cast<size_t>(5));
    EXPECT_EQ(f.count(), static_cast<size_t>(0));
    EXPECT_TRUE(!f.isFull());
    EXPECT_NEAR(f.value(), 0.0f, 1e-6f);

    // Warm-up partial averages (1..4 samples)
    EXPECT_NEAR(f.update(10.0f), 10.0f, 1e-5f);
    EXPECT_EQ(f.count(), static_cast<size_t>(1));
    EXPECT_TRUE(!f.isFull());

    EXPECT_NEAR(f.update(20.0f), 15.0f, 1e-5f);
    EXPECT_EQ(f.count(), static_cast<size_t>(2));

    EXPECT_NEAR(f.update(30.0f), 20.0f, 1e-5f);
    EXPECT_EQ(f.count(), static_cast<size_t>(3));

    EXPECT_NEAR(f.update(40.0f), 25.0f, 1e-5f);
    EXPECT_EQ(f.count(), static_cast<size_t>(4));
    EXPECT_TRUE(!f.isFull());

    // Full sliding window (5+ samples)
    EXPECT_NEAR(f.update(50.0f), 30.0f, 1e-5f);
    EXPECT_EQ(f.count(), static_cast<size_t>(5));
    EXPECT_TRUE(f.isFull());
    EXPECT_NEAR(f.value(), 30.0f, 1e-5f);

    // Window becomes [20, 30, 40, 50, 60] -> 40
    EXPECT_NEAR(f.update(60.0f), 40.0f, 1e-5f);
    EXPECT_EQ(f.count(), static_cast<size_t>(5));

    // Window becomes [30, 40, 50, 60, 70] -> 50
    EXPECT_NEAR(f.update(70.0f), 50.0f, 1e-5f);
}

void testMovingAverageStepAndNoiseAttenuation() {
    libmon::MovingAverageFilter<5> f;

    // Settle at 0.0f
    for (int i = 0; i < 5; ++i) {
        EXPECT_NEAR(f.update(0.0f), 0.0f, 1e-6f);
    }

    // Step to 100.0f -> linear ramp by 20 per sample
    EXPECT_NEAR(f.update(100.0f), 20.0f, 1e-5f);
    EXPECT_NEAR(f.update(100.0f), 40.0f, 1e-5f);
    EXPECT_NEAR(f.update(100.0f), 60.0f, 1e-5f);
    EXPECT_NEAR(f.update(100.0f), 80.0f, 1e-5f);
    EXPECT_NEAR(f.update(100.0f), 100.0f, 1e-5f);
    EXPECT_NEAR(f.update(100.0f), 100.0f, 1e-5f);

    // Impulse & high-frequency noise Std Dev attenuation
    f.reset();
    std::vector<float> rawSamples;
    std::vector<float> filtSamples;
    for (int i = 0; i < 100; ++i) {
        // Deterministic alternating + impulse perturbations around 25.0
        float noise = ((i % 2 == 0) ? 2.0f : -2.0f);
        if (i % 15 == 0) {
            noise += 6.0f;
        }
        const float raw = 25.0f + noise;
        const float filt = f.update(raw);
        if (i >= 5) {
            rawSamples.push_back(raw);
            filtSamples.push_back(filt);
        }
    }
    const double rawStd = computeStdDev(rawSamples);
    const double filtStd = computeStdDev(filtSamples);
    EXPECT_TRUE(rawStd > 2.0);
    EXPECT_TRUE(filtStd < rawStd * 0.5);
}

void testMovingAverageNonFiniteAndReset() {
    libmon::MovingAverageFilter<5> f;
    const float qnan = std::numeric_limits<float>::quiet_NaN();
    const float pinf = std::numeric_limits<float>::infinity();
    const float ninf = -std::numeric_limits<float>::infinity();

    // Non-finite on empty filter returns 0.0f without incrementing count
    EXPECT_NEAR(f.update(qnan), 0.0f, 1e-6f);
    EXPECT_NEAR(f.update(pinf), 0.0f, 1e-6f);
    EXPECT_NEAR(f.update(ninf), 0.0f, 1e-6f);
    EXPECT_EQ(f.count(), static_cast<size_t>(0));

    // Populate with valid samples
    EXPECT_NEAR(f.update(20.0f), 20.0f, 1e-5f);
    EXPECT_NEAR(f.update(30.0f), 25.0f, 1e-5f);
    EXPECT_EQ(f.count(), static_cast<size_t>(2));

    // Non-finite samples must return lastValid without corrupting state
    EXPECT_NEAR(f.update(qnan), 25.0f, 1e-5f);
    EXPECT_NEAR(f.update(pinf), 25.0f, 1e-5f);
    EXPECT_NEAR(f.update(ninf), 25.0f, 1e-5f);
    EXPECT_EQ(f.count(), static_cast<size_t>(2));
    EXPECT_NEAR(f.value(), 25.0f, 1e-5f);

    // Next valid sample averages cleanly with [20, 30, 40] -> 30
    EXPECT_NEAR(f.update(40.0f), 30.0f, 1e-5f);
    EXPECT_EQ(f.count(), static_cast<size_t>(3));

    // Reset clears everything
    f.reset();
    EXPECT_EQ(f.count(), static_cast<size_t>(0));
    EXPECT_TRUE(!f.isFull());
    EXPECT_NEAR(f.value(), 0.0f, 1e-6f);
    EXPECT_NEAR(f.update(42.0f), 42.0f, 1e-5f);
    EXPECT_EQ(f.count(), static_cast<size_t>(1));
}

// =============================================================================
// 2. NoiseWindowAccumulator, logMapTo100 & mapNoiseToIndex Tests
// =============================================================================
void testNoiseAccumulatorWaveforms() {
    libmon::NoiseWindowAccumulator acc;

    // Empty finalize
    const libmon::NoiseMeasurement empty = acc.finalize();
    EXPECT_EQ(empty.sampleCount, 0u);
    EXPECT_NEAR(empty.dcOffsetMv, 0.0f, 1e-6f);
    EXPECT_NEAR(empty.peakToPeakMv, 0.0f, 1e-6f);
    EXPECT_NEAR(empty.rmsMv, 0.0f, 1e-6f);
    EXPECT_NEAR(empty.noiseIndex, 0.0f, 1e-6f);

    // Constant DC bias (1650 mV)
    for (int i = 0; i < 200; ++i) {
        acc.addMillivoltSample(1650.0f);
    }
    const libmon::NoiseMeasurement dc = acc.finalize();
    EXPECT_EQ(dc.sampleCount, 200u);
    EXPECT_NEAR(dc.dcOffsetMv, 1650.0f, 1e-4f);
    EXPECT_NEAR(dc.peakToPeakMv, 0.0f, 1e-5f);
    EXPECT_NEAR(dc.rmsMv, 0.0f, 1e-5f);
    EXPECT_NEAR(dc.noiseIndex, 0.0f, 1e-5f);

    // Square wave: 1650 +/- A -> exact P2P = 2A, exact RMS = A
    acc.reset();
    const float ampSq = 80.0f;
    for (int i = 0; i < 200; ++i) {
        acc.addMillivoltSample((i % 2 == 0) ? (1650.0f + ampSq) : (1650.0f - ampSq));
    }
    const libmon::NoiseMeasurement sq = acc.finalize();
    EXPECT_EQ(sq.sampleCount, 200u);
    EXPECT_NEAR(sq.dcOffsetMv, 1650.0f, 1e-3f);
    EXPECT_NEAR(sq.peakToPeakMv, 2.0f * ampSq, 1e-3f);
    EXPECT_NEAR(sq.rmsMv, ampSq, 1e-3f);
    EXPECT_TRUE(sq.noiseIndex > 0.0f && sq.noiseIndex < 100.0f);

    // Multi-cycle sine wave: 1650 + A*sin(...) -> P2P ~= 2A, RMS ~= A/sqrt(2)
    acc.reset();
    const float ampSin = 120.0f;
    constexpr int kSamples = 2000;
    constexpr int kCycles = 10;
    constexpr double kTwoPi = 6.28318530717958647692;
    for (int i = 0; i < kSamples; ++i) {
        const double angle = kTwoPi * static_cast<double>(kCycles * i) / static_cast<double>(kSamples);
        const float mv = 1650.0f + ampSin * static_cast<float>(std::sin(angle));
        acc.addMillivoltSample(mv);
    }
    const libmon::NoiseMeasurement sine = acc.finalize();
    EXPECT_EQ(sine.sampleCount, static_cast<uint32_t>(kSamples));
    EXPECT_NEAR(sine.dcOffsetMv, 1650.0f, 0.05f);
    EXPECT_NEAR(sine.peakToPeakMv, 2.0f * ampSin, 0.5f);
    EXPECT_NEAR(sine.rmsMv, ampSin / std::sqrt(2.0f), 0.25f);
}

void testNoiseAdcMappingAndNaN() {
    libmon::NoiseWindowAccumulator acc;
    acc.addAdcSample(0);
    const libmon::NoiseMeasurement low = acc.finalize();
    EXPECT_NEAR(low.dcOffsetMv, 0.0f, 1e-5f);

    acc.reset();
    acc.addAdcSample(libmon::ADC_MAX_COUNTS);
    const libmon::NoiseMeasurement high = acc.finalize();
    EXPECT_NEAR(high.dcOffsetMv, libmon::ADC_VREF_MV, 1e-3f);

    // Out-of-range ADC count (> 4095) must clamp to 3300 mV
    acc.reset();
    acc.addAdcSample(5500);
    const libmon::NoiseMeasurement clamped = acc.finalize();
    EXPECT_NEAR(clamped.dcOffsetMv, libmon::ADC_VREF_MV, 1e-3f);

    // Full-scale two-point check + non-finite ignored
    acc.reset();
    acc.addAdcSample(0);
    acc.addAdcSample(4095);
    acc.addMillivoltSample(std::numeric_limits<float>::quiet_NaN());
    acc.addMillivoltSample(std::numeric_limits<float>::infinity());
    const libmon::NoiseMeasurement full = acc.finalize();
    EXPECT_EQ(full.sampleCount, 2u);
    EXPECT_NEAR(full.dcOffsetMv, 1650.0f, 1e-3f);
    EXPECT_NEAR(full.peakToPeakMv, 3300.0f, 1e-3f);
    EXPECT_NEAR(full.rmsMv, 1650.0f, 1e-3f);
    EXPECT_NEAR(full.noiseIndex, 100.0f, 1e-5f);
}

void testLogMapAndNoiseIndex() {
    const float qnan = std::numeric_limits<float>::quiet_NaN();

    // Boundaries & safety
    EXPECT_NEAR(libmon::logMapTo100(0.0f, 5.0f, 250.0f), 0.0f, 1e-6f);
    EXPECT_NEAR(libmon::logMapTo100(-10.0f, 5.0f, 250.0f), 0.0f, 1e-6f);
    EXPECT_NEAR(libmon::logMapTo100(5.0f, 5.0f, 250.0f), 0.0f, 1e-6f);
    EXPECT_NEAR(libmon::logMapTo100(250.0f, 5.0f, 250.0f), 100.0f, 1e-6f);
    EXPECT_NEAR(libmon::logMapTo100(500.0f, 5.0f, 250.0f), 100.0f, 1e-6f);
    EXPECT_NEAR(libmon::logMapTo100(qnan, 5.0f, 250.0f), 0.0f, 1e-6f);

    // Geometric mean sqrt(5 * 250) maps to exactly 50.0 on a log scale
    const float geomMid = std::sqrt(5.0f * 250.0f);
    EXPECT_NEAR(libmon::logMapTo100(geomMid, 5.0f, 250.0f), 50.0f, 1e-4f);

    // Strict monotonicity across (quiet, loud)
    float prev = libmon::logMapTo100(5.0f, 5.0f, 250.0f);
    for (float v = 10.0f; v <= 250.0f; v += 15.0f) {
        const float cur = libmon::logMapTo100(v, 5.0f, 250.0f);
        EXPECT_TRUE(cur > prev);
        EXPECT_TRUE(cur >= 0.0f && cur <= 100.0f);
        prev = cur;
    }

    // mapNoiseToIndex quiet floor, loud ceiling, blend check, NaN/negative safety
    EXPECT_NEAR(libmon::mapNoiseToIndex(libmon::NOISE_RMS_QUIET_MV, libmon::NOISE_P2P_QUIET_MV), 0.0f, 1e-6f);
    EXPECT_NEAR(libmon::mapNoiseToIndex(libmon::NOISE_RMS_LOUD_MV, libmon::NOISE_P2P_LOUD_MV), 100.0f, 1e-6f);
    EXPECT_NEAR(libmon::mapNoiseToIndex(-5.0f, -20.0f), 0.0f, 1e-6f);
    EXPECT_NEAR(libmon::mapNoiseToIndex(qnan, qnan), 0.0f, 1e-6f);

    // RMS at loud ceiling (100), P2P at quiet floor (0) -> 70.0
    EXPECT_NEAR(libmon::mapNoiseToIndex(libmon::NOISE_RMS_LOUD_MV, libmon::NOISE_P2P_QUIET_MV), 70.0f, 1e-4f);
    // RMS at quiet floor (0), P2P at loud ceiling (100) -> 30.0
    EXPECT_NEAR(libmon::mapNoiseToIndex(libmon::NOISE_RMS_QUIET_MV, libmon::NOISE_P2P_LOUD_MV), 30.0f, 1e-4f);
}

// =============================================================================
// 3. computeHeatIndexC (NOAA Steadman / Rothfusz) Tests
// =============================================================================
void testHeatIndex() {
    // Cool/mild library conditions (24 C, 55% RH) -> Steadman branch
    // tF = 75.2, hiF = 0.5*(75.2 + 61 + (75.2-68)*1.2 + 55*0.094) = 75.005 F -> 23.8917 C
    const float mild = libmon::computeHeatIndexC(24.0f, 55.0f);
    EXPECT_NEAR(mild, 23.8917f, 0.02f);

    // Hot/humid (32 C = 89.6 F, 70% RH) -> NOAA Rothfusz regression (104.7367 F = 40.4093 C)
    const float hotHumid = libmon::computeHeatIndexC(32.0f, 70.0f);
    EXPECT_NEAR(hotHumid, 40.4093f, 0.02f);

    // Low-RH NWS adjustment branch (35 C = 95 F, 10% RH: rh < 13, 80 <= tF <= 112)
    // Rothfusz = 90.1996 F, adj = -(3/4)*sqrt(1) = -0.7500 F -> 89.4496 F (31.9164 C)
    const float dryHot = libmon::computeHeatIndexC(35.0f, 10.0f);
    EXPECT_NEAR(dryHot, 31.9164f, 0.02f);

    // High-RH NWS adjustment branch (29 C = 84.2 F, 90% RH: rh > 85, 80 <= tF <= 87)
    // Rothfusz = 98.7361 F, adj = +((90-85)/10)*((87-84.2)/5) = +0.2800 F -> 99.0161 F (37.2312 C)
    const float humidWarm = libmon::computeHeatIndexC(29.0f, 90.0f);
    EXPECT_NEAR(humidWarm, 37.2312f, 0.02f);

    // Non-finite inputs -> NaN output
    const float qnan = std::numeric_limits<float>::quiet_NaN();
    EXPECT_TRUE(std::isnan(libmon::computeHeatIndexC(qnan, 55.0f)));
    EXPECT_TRUE(std::isnan(libmon::computeHeatIndexC(24.0f, qnan)));
    EXPECT_TRUE(std::isnan(libmon::computeHeatIndexC(std::numeric_limits<float>::infinity(), 55.0f)));
}

// =============================================================================
// 4. Scoring Engine & Warning Formatter Tests
// =============================================================================
void testScoringWeightsAndSubscores() {
    const float qnan = std::numeric_limits<float>::quiet_NaN();

    // Weights must sum to 1.0
    EXPECT_NEAR(
        libmon::WEIGHT_NOISE + libmon::WEIGHT_LIGHT + libmon::WEIGHT_THERMAL,
        1.0f,
        1e-6f);

    // scoreNoise: <=30 -> 100, 57.5 -> 50, >=85 -> 0, NaN -> 0
    EXPECT_NEAR(libmon::scoreNoise(0.0f), 100.0f, 1e-5f);
    EXPECT_NEAR(libmon::scoreNoise(30.0f), 100.0f, 1e-5f);
    EXPECT_NEAR(libmon::scoreNoise(57.5f), 50.0f, 1e-4f);
    EXPECT_NEAR(libmon::scoreNoise(85.0f), 0.0f, 1e-5f);
    EXPECT_NEAR(libmon::scoreNoise(100.0f), 0.0f, 1e-5f);
    EXPECT_NEAR(libmon::scoreNoise(qnan), 0.0f, 1e-5f);

    // scoreLight: <=0 -> 0, 150 -> 50, [300,500] -> 100, 1000 -> 50, >=1500 -> 0, NaN -> 0
    EXPECT_NEAR(libmon::scoreLight(-10.0f), 0.0f, 1e-5f);
    EXPECT_NEAR(libmon::scoreLight(0.0f), 0.0f, 1e-5f);
    EXPECT_NEAR(libmon::scoreLight(150.0f), 50.0f, 1e-4f);
    EXPECT_NEAR(libmon::scoreLight(300.0f), 100.0f, 1e-5f);
    EXPECT_NEAR(libmon::scoreLight(400.0f), 100.0f, 1e-5f);
    EXPECT_NEAR(libmon::scoreLight(500.0f), 100.0f, 1e-5f);
    EXPECT_NEAR(libmon::scoreLight(1000.0f), 50.0f, 1e-4f);
    EXPECT_NEAR(libmon::scoreLight(1500.0f), 0.0f, 1e-5f);
    EXPECT_NEAR(libmon::scoreLight(2000.0f), 0.0f, 1e-5f);
    EXPECT_NEAR(libmon::scoreLight(qnan), 0.0f, 1e-5f);

    // scoreTemperature: 14 -> 0, 18 -> 50, [22,26] -> 100, 30 -> 50, 34 -> 0, NaN -> 0
    EXPECT_NEAR(libmon::scoreTemperature(14.0f), 0.0f, 1e-5f);
    EXPECT_NEAR(libmon::scoreTemperature(18.0f), 50.0f, 1e-4f);
    EXPECT_NEAR(libmon::scoreTemperature(22.0f), 100.0f, 1e-5f);
    EXPECT_NEAR(libmon::scoreTemperature(24.0f), 100.0f, 1e-5f);
    EXPECT_NEAR(libmon::scoreTemperature(26.0f), 100.0f, 1e-5f);
    EXPECT_NEAR(libmon::scoreTemperature(30.0f), 50.0f, 1e-4f);
    EXPECT_NEAR(libmon::scoreTemperature(34.0f), 0.0f, 1e-5f);
    EXPECT_NEAR(libmon::scoreTemperature(qnan), 0.0f, 1e-5f);

    // scoreHumidity: 20 -> 0, 32.5 -> 50, [45,65] -> 100, 77.5 -> 50, 90 -> 0, NaN -> 0
    EXPECT_NEAR(libmon::scoreHumidity(20.0f), 0.0f, 1e-5f);
    EXPECT_NEAR(libmon::scoreHumidity(32.5f), 50.0f, 1e-4f);
    EXPECT_NEAR(libmon::scoreHumidity(45.0f), 100.0f, 1e-5f);
    EXPECT_NEAR(libmon::scoreHumidity(55.0f), 100.0f, 1e-5f);
    EXPECT_NEAR(libmon::scoreHumidity(65.0f), 100.0f, 1e-5f);
    EXPECT_NEAR(libmon::scoreHumidity(77.5f), 50.0f, 1e-4f);
    EXPECT_NEAR(libmon::scoreHumidity(90.0f), 0.0f, 1e-5f);
    EXPECT_NEAR(libmon::scoreHumidity(qnan), 0.0f, 1e-5f);

    // scoreThermal equal-weight average check
    EXPECT_NEAR(libmon::scoreThermal(24.0f, 55.0f), 100.0f, 1e-5f);
    EXPECT_NEAR(libmon::scoreThermal(18.0f, 55.0f), 75.0f, 1e-4f);
    EXPECT_NEAR(libmon::scoreThermal(30.0f, 77.5f), 50.0f, 1e-4f);
    EXPECT_NEAR(libmon::scoreThermal(14.0f, 90.0f), 0.0f, 1e-5f);
}

void testEvaluateEnvironmentAndGrades() {
    // Ideal library conditions
    const libmon::StudyScoreResult ideal =
        libmon::evaluateEnvironment(24.0f, 55.0f, 400.0f, 20.0f);
    EXPECT_NEAR(ideal.noiseScore, 100.0f, 1e-5f);
    EXPECT_NEAR(ideal.lightScore, 100.0f, 1e-5f);
    EXPECT_NEAR(ideal.thermalScore, 100.0f, 1e-5f);
    EXPECT_NEAR(ideal.totalScore, 100.0f, 1e-5f);
    EXPECT_STREQ(ideal.grade, "EXCELLENT");
    EXPECT_EQ(ideal.warningFlags, static_cast<uint8_t>(libmon::WARN_NONE));

    // Low light warning (< 150 Lux)
    const libmon::StudyScoreResult dim =
        libmon::evaluateEnvironment(24.0f, 55.0f, 149.9f, 20.0f);
    EXPECT_TRUE((dim.warningFlags & libmon::WARN_LOW_LIGHT) != 0);
    EXPECT_EQ(dim.warningFlags, static_cast<uint8_t>(libmon::WARN_LOW_LIGHT));

    // Exact boundary 150.0 Lux is NOT < 150 Lux
    const libmon::StudyScoreResult dimBoundary =
        libmon::evaluateEnvironment(24.0f, 55.0f, 150.0f, 20.0f);
    EXPECT_EQ(dimBoundary.warningFlags, static_cast<uint8_t>(libmon::WARN_NONE));

    // High noise warning (>= 65)
    const libmon::StudyScoreResult noisy =
        libmon::evaluateEnvironment(24.0f, 55.0f, 400.0f, 65.0f);
    EXPECT_EQ(noisy.warningFlags, static_cast<uint8_t>(libmon::WARN_HIGH_NOISE));

    const libmon::StudyScoreResult quietBoundary =
        libmon::evaluateEnvironment(24.0f, 55.0f, 400.0f, 64.9f);
    EXPECT_EQ(quietBoundary.warningFlags, static_cast<uint8_t>(libmon::WARN_NONE));

    // Combined degraded case exact weighted math:
    //   temp=31 -> (34-31)/8 * 100 = 37.5
    //   hum=80  -> (90-80)/25 * 100 = 40.0
    //   thermal -> (37.5 + 40.0)/2 = 38.75
    //   lux=120 -> 120/300 * 100 = 40.0 (WARN_LOW_LIGHT)
    //   noise=65 -> (85-65)/55 * 100 = 36.363636... (WARN_HIGH_NOISE)
    //   total = 0.40*36.363636 + 0.35*40.0 + 0.25*38.75 = 38.232955
    const libmon::StudyScoreResult degraded =
        libmon::evaluateEnvironment(31.0f, 80.0f, 120.0f, 65.0f);
    const float expectedNoise = 100.0f * (85.0f - 65.0f) / (85.0f - 30.0f);
    const float expectedTotal =
        0.40f * expectedNoise + 0.35f * 40.0f + 0.25f * 38.75f;
    EXPECT_NEAR(degraded.noiseScore, expectedNoise, 1e-4f);
    EXPECT_NEAR(degraded.lightScore, 40.0f, 1e-4f);
    EXPECT_NEAR(degraded.thermalScore, 38.75f, 1e-4f);
    EXPECT_NEAR(degraded.totalScore, expectedTotal, 1e-3f);
    EXPECT_STREQ(degraded.grade, "POOR");
    EXPECT_EQ(
        degraded.warningFlags,
        static_cast<uint8_t>(
            libmon::WARN_LOW_LIGHT | libmon::WARN_HIGH_NOISE |
            libmon::WARN_TEMP_OUT_OF_RANGE | libmon::WARN_HUM_OUT_OF_RANGE));

    // Grade boundary checks
    EXPECT_STREQ(libmon::gradeFromScore(100.0f), "EXCELLENT");
    EXPECT_STREQ(libmon::gradeFromScore(85.0f), "EXCELLENT");
    EXPECT_STREQ(libmon::gradeFromScore(84.99f), "GOOD");
    EXPECT_STREQ(libmon::gradeFromScore(70.0f), "GOOD");
    EXPECT_STREQ(libmon::gradeFromScore(69.99f), "FAIR");
    EXPECT_STREQ(libmon::gradeFromScore(50.0f), "FAIR");
    EXPECT_STREQ(libmon::gradeFromScore(49.9f), "POOR");
    EXPECT_STREQ(libmon::gradeFromScore(0.0f), "POOR");
    EXPECT_STREQ(libmon::gradeFromScore(std::numeric_limits<float>::quiet_NaN()), "POOR");
}

void testFormatWarnings() {
    char buf[128];

    // NONE
    libmon::formatWarnings(libmon::WARN_NONE, buf, sizeof(buf));
    EXPECT_STREQ(buf, "NONE");

    // Single flag
    libmon::formatWarnings(libmon::WARN_LOW_LIGHT, buf, sizeof(buf));
    EXPECT_STREQ(buf, "LOW_LIGHT");

    libmon::formatWarnings(libmon::WARN_HIGH_NOISE, buf, sizeof(buf));
    EXPECT_STREQ(buf, "HIGH_NOISE");

    // Multi-flag pipe-separated in canonical order
    libmon::formatWarnings(
        static_cast<uint8_t>(libmon::WARN_LOW_LIGHT | libmon::WARN_HIGH_NOISE),
        buf,
        sizeof(buf));
    EXPECT_STREQ(buf, "LOW_LIGHT|HIGH_NOISE");

    libmon::formatWarnings(
        static_cast<uint8_t>(
            libmon::WARN_LOW_LIGHT | libmon::WARN_HIGH_LIGHT |
            libmon::WARN_HIGH_NOISE | libmon::WARN_TEMP_OUT_OF_RANGE |
            libmon::WARN_HUM_OUT_OF_RANGE),
        buf,
        sizeof(buf));
    EXPECT_STREQ(
        buf,
        "LOW_LIGHT|HIGH_LIGHT|HIGH_NOISE|TEMP_OUT_OF_RANGE|HUM_OUT_OF_RANGE");

    // Small-buffer truncation safety with sentinel canary byte
    char smallBuf[7];
    smallBuf[6] = 'Z';  // sentinel beyond bufSize=6
    libmon::formatWarnings(
        static_cast<uint8_t>(libmon::WARN_LOW_LIGHT | libmon::WARN_HIGH_NOISE),
        smallBuf,
        6);
    EXPECT_STREQ(smallBuf, "LOW_L");
    EXPECT_EQ(smallBuf[6], 'Z');

    // Edge case bufSize == 1 -> empty null-terminated string
    char tinyBuf[2] = {'X', 'Y'};
    libmon::formatWarnings(libmon::WARN_HIGH_NOISE, tinyBuf, 1);
    EXPECT_STREQ(tinyBuf, "");
    EXPECT_EQ(tinyBuf[1], 'Y');

    // Null / zero-size safety (must not crash)
    libmon::formatWarnings(libmon::WARN_LOW_LIGHT, nullptr, 10);
    libmon::formatWarnings(libmon::WARN_LOW_LIGHT, buf, 0);

    // Unknown bit fallback -> "NONE"
    libmon::formatWarnings(static_cast<uint8_t>(1u << 7), buf, sizeof(buf));
    EXPECT_STREQ(buf, "NONE");
}

}  // namespace

int main() {
    std::cout << "=== Library Monitor Station — C++17 Math Verification Suite ===\n";

    runTest("MovingAverageFilter: empty, warm-up, sliding window", testMovingAverageBasicAndWarmup);
    runTest("MovingAverageFilter: step response & noise attenuation", testMovingAverageStepAndNoiseAttenuation);
    runTest("MovingAverageFilter: NaN/+Inf/-Inf immunity & reset", testMovingAverageNonFiniteAndReset);
    runTest("NoiseWindowAccumulator: DC, square & sine waveforms", testNoiseAccumulatorWaveforms);
    runTest("NoiseWindowAccumulator: ADC clamping & NaN safety", testNoiseAdcMappingAndNaN);
    runTest("NoiseMapping: logMapTo100 & mapNoiseToIndex", testLogMapAndNoiseIndex);
    runTest("HeatIndex: Steadman, Rothfusz, low/high RH & NaN", testHeatIndex);
    runTest("Scoring: weights & individual sub-score curves", testScoringWeightsAndSubscores);
    runTest("Scoring: evaluateEnvironment & grade boundaries", testEvaluateEnvironmentAndGrades);
    runTest("Scoring: formatWarnings & truncation safety", testFormatWarnings);

    std::cout << "---------------------------------------------------------------\n";
    std::cout << "Tests  : " << (g_testsRun - g_testsFailed) << "/" << g_testsRun << " passed\n";
    std::cout << "Checks : " << (g_checksRun - g_checksFailed) << "/" << g_checksRun << " passed\n";

    if (g_checksFailed > 0 || g_testsFailed > 0) {
        std::cerr << "RESULT : FAILED (" << g_checksFailed << " failed check(s))\n";
        return 1;
    }
    std::cout << "RESULT : ALL PASSED\n";
    return 0;
}
