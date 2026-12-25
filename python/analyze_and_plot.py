#!/usr/bin/env python3
"""
Statistical Analysis & Visualization Suite for the ESP32
Library Study Environment Monitoring and Scoring Station.

Supports:
  - 19-column host-logged CSVs (with `host_timestamp` wall-clock axis)
  - 18-column raw ESP32 CSVs (using `uptime_ms / 1000.0` elapsed seconds)
  - `--generate-demo`: synthesizes a realistic ~180-sample (7.5 min) session
    applying exact Moving Average (N=5), NOAA Heat Index, and scoring formulas
    matching `firmware/library_monitor_station/{config,signal_processing,scoring}.h`.
"""

from __future__ import annotations

import argparse
import csv
import math
import sys
from datetime import datetime, timedelta
from pathlib import Path
from typing import Dict, List, Optional, Sequence, Tuple

import matplotlib

matplotlib.use("Agg")

import matplotlib.dates as mdates  # noqa: E402
import matplotlib.pyplot as plt  # noqa: E402
import numpy as np  # noqa: E402
import pandas as pd  # noqa: E402

# =============================================================================
# Constants Mirroring firmware/library_monitor_station/config.h
# =============================================================================
SAMPLE_INTERVAL_MS: int = 2500
MA_WINDOW_SIZE: int = 5

NOISE_RMS_QUIET_MV: float = 5.0
NOISE_RMS_LOUD_MV: float = 250.0
NOISE_P2P_QUIET_MV: float = 20.0
NOISE_P2P_LOUD_MV: float = 800.0
NOISE_BLEND_RMS_WEIGHT: float = 0.70
NOISE_BLEND_P2P_WEIGHT: float = 0.30

WEIGHT_NOISE: float = 0.40
WEIGHT_LIGHT: float = 0.35
WEIGHT_THERMAL: float = 0.25

LIGHT_MIN_ZERO_LUX: float = 0.0
LIGHT_WARN_LOW_LUX: float = 150.0
LIGHT_IDEAL_MIN_LUX: float = 300.0
LIGHT_IDEAL_MAX_LUX: float = 500.0
LIGHT_WARN_HIGH_LUX: float = 1000.0
LIGHT_MAX_ZERO_LUX: float = 1500.0

TEMP_MIN_ZERO_C: float = 14.0
TEMP_WARN_LOW_C: float = 18.0
TEMP_IDEAL_MIN_C: float = 22.0
TEMP_IDEAL_MAX_C: float = 26.0
TEMP_WARN_HIGH_C: float = 30.0
TEMP_MAX_ZERO_C: float = 34.0

HUM_MIN_ZERO_PCT: float = 20.0
HUM_WARN_LOW_PCT: float = 30.0
HUM_IDEAL_MIN_PCT: float = 45.0
HUM_IDEAL_MAX_PCT: float = 65.0
HUM_WARN_HIGH_PCT: float = 75.0
HUM_MAX_ZERO_PCT: float = 90.0

NOISE_IDEAL_MAX: float = 30.0
NOISE_WARN_HIGH: float = 65.0
NOISE_ZERO_POINT: float = 85.0

GRADE_EXCELLENT_MIN: float = 85.0
GRADE_GOOD_MIN: float = 70.0
GRADE_FAIR_MIN: float = 50.0

ESP32_CSV_COLUMNS: Tuple[str, ...] = (
    "uptime_ms",
    "temp_raw_c",
    "temp_filt_c",
    "hum_raw_pct",
    "hum_filt_pct",
    "heat_index_c",
    "lux_raw",
    "lux_filt",
    "noise_p2p_mv",
    "noise_rms_mv",
    "noise_raw",
    "noise_filt",
    "score_noise",
    "score_light",
    "score_thermal",
    "score_total",
    "grade",
    "warnings",
)
HOST_CSV_COLUMNS: Tuple[str, ...] = ("host_timestamp",) + ESP32_CSV_COLUMNS

NUMERIC_COLUMNS: Tuple[str, ...] = (
    "uptime_ms",
    "temp_raw_c",
    "temp_filt_c",
    "hum_raw_pct",
    "hum_filt_pct",
    "heat_index_c",
    "lux_raw",
    "lux_filt",
    "noise_p2p_mv",
    "noise_rms_mv",
    "noise_raw",
    "noise_filt",
    "score_noise",
    "score_light",
    "score_thermal",
    "score_total",
)

STAT_COLUMNS: Tuple[str, ...] = (
    "temp_raw_c",
    "temp_filt_c",
    "hum_raw_pct",
    "hum_filt_pct",
    "heat_index_c",
    "lux_raw",
    "lux_filt",
    "noise_p2p_mv",
    "noise_rms_mv",
    "noise_raw",
    "noise_filt",
    "score_noise",
    "score_light",
    "score_thermal",
    "score_total",
)

CORR_COLUMNS: Tuple[str, ...] = (
    "temp_filt_c",
    "hum_filt_pct",
    "heat_index_c",
    "lux_filt",
    "noise_filt",
    "score_noise",
    "score_light",
    "score_thermal",
    "score_total",
)

CORR_LABELS: Dict[str, str] = {
    "temp_filt_c": "Temp (°C)",
    "hum_filt_pct": "Hum (%)",
    "heat_index_c": "Heat Idx",
    "lux_filt": "Lux",
    "noise_filt": "Noise Idx",
    "score_noise": "Score Noise",
    "score_light": "Score Light",
    "score_thermal": "Score Therm",
    "score_total": "Score Total",
}

ALL_GRADES: Tuple[str, ...] = ("EXCELLENT", "GOOD", "FAIR", "POOR")
ALL_WARNING_FLAGS: Tuple[str, ...] = (
    "NONE",
    "LOW_LIGHT",
    "HIGH_LIGHT",
    "HIGH_NOISE",
    "TEMP_OUT_OF_RANGE",
    "HUM_OUT_OF_RANGE",
)


# =============================================================================
# Exact Firmware Math Mirror (for Synthetic Demo Generation)
# =============================================================================
class MovingAverageFilter:
    """Exact Python mirror of `libmon::MovingAverageFilter<N>`."""

    def __init__(self, window_size: int = MA_WINDOW_SIZE) -> None:
        self.n = window_size
        self.buffer: List[float] = [0.0] * window_size
        self.index = 0
        self.count = 0
        self.last_valid = 0.0
        self.has_valid = False

    def update(self, sample: float) -> float:
        if not math.isfinite(sample):
            return self.last_valid if self.has_valid else 0.0
        self.buffer[self.index] = sample
        self.index = (self.index + 1) % self.n
        if self.count < self.n:
            self.count += 1
        self.last_valid = sum(self.buffer[: self.count]) / float(self.count)
        self.has_valid = True
        return self.last_valid


def clampf(val: float, lo: float, hi: float) -> float:
    return max(lo, min(hi, val))


def log_map_to_100(val: float, quiet_val: float, loud_val: float) -> float:
    if not math.isfinite(val) or val <= quiet_val:
        return 0.0
    if val >= loud_val:
        return 100.0
    if quiet_val <= 0.0 or loud_val <= quiet_val:
        return 0.0
    num = math.log10(val / quiet_val)
    den = math.log10(loud_val / quiet_val)
    if den <= 0.0:
        return 0.0
    return clampf((num / den) * 100.0, 0.0, 100.0)


def map_noise_to_index(rms_mv: float, p2p_mv: float) -> float:
    rms_idx = log_map_to_100(rms_mv, NOISE_RMS_QUIET_MV, NOISE_RMS_LOUD_MV)
    p2p_idx = log_map_to_100(p2p_mv, NOISE_P2P_QUIET_MV, NOISE_P2P_LOUD_MV)
    return clampf(
        NOISE_BLEND_RMS_WEIGHT * rms_idx + NOISE_BLEND_P2P_WEIGHT * p2p_idx,
        0.0,
        100.0,
    )


def compute_heat_index_c(temp_c: float, hum_pct: float) -> float:
    if not math.isfinite(temp_c) or not math.isfinite(hum_pct):
        return float("nan")
    t_f = temp_c * 1.8 + 32.0
    rh = clampf(hum_pct, 0.0, 100.0)
    hi_f = 0.5 * (t_f + 61.0 + ((t_f - 68.0) * 1.2) + (rh * 0.094))
    if (hi_f + t_f) * 0.5 >= 80.0:
        hi_f = (
            -42.379
            + 2.04901523 * t_f
            + 10.14333127 * rh
            - 0.22475541 * t_f * rh
            - 0.00683783 * t_f * t_f
            - 0.05481717 * rh * rh
            + 0.00122874 * t_f * t_f * rh
            + 0.00085282 * t_f * rh * rh
            - 0.00000199 * t_f * t_f * rh * rh
        )
        if rh < 13.0 and 80.0 <= t_f <= 112.0:
            hi_f -= ((13.0 - rh) / 4.0) * math.sqrt((17.0 - abs(t_f - 95.0)) / 17.0)
        elif rh > 85.0 and 80.0 <= t_f <= 87.0:
            hi_f += ((rh - 85.0) / 10.0) * ((87.0 - t_f) / 5.0)
    return (hi_f - 32.0) * (5.0 / 9.0)


def score_noise(noise_level: float) -> float:
    if not math.isfinite(noise_level):
        return 0.0
    if noise_level <= NOISE_IDEAL_MAX:
        return 100.0
    if noise_level >= NOISE_ZERO_POINT:
        return 0.0
    return 100.0 * (NOISE_ZERO_POINT - noise_level) / (NOISE_ZERO_POINT - NOISE_IDEAL_MAX)


def score_light(lux: float) -> float:
    if not math.isfinite(lux) or lux <= LIGHT_MIN_ZERO_LUX:
        return 0.0
    if LIGHT_IDEAL_MIN_LUX <= lux <= LIGHT_IDEAL_MAX_LUX:
        return 100.0
    if lux < LIGHT_IDEAL_MIN_LUX:
        return 100.0 * (lux - LIGHT_MIN_ZERO_LUX) / (LIGHT_IDEAL_MIN_LUX - LIGHT_MIN_ZERO_LUX)
    if lux >= LIGHT_MAX_ZERO_LUX:
        return 0.0
    return 100.0 * (LIGHT_MAX_ZERO_LUX - lux) / (LIGHT_MAX_ZERO_LUX - LIGHT_IDEAL_MAX_LUX)


def score_temperature(temp_c: float) -> float:
    if not math.isfinite(temp_c):
        return 0.0
    if TEMP_IDEAL_MIN_C <= temp_c <= TEMP_IDEAL_MAX_C:
        return 100.0
    if temp_c <= TEMP_MIN_ZERO_C or temp_c >= TEMP_MAX_ZERO_C:
        return 0.0
    if temp_c < TEMP_IDEAL_MIN_C:
        return 100.0 * (temp_c - TEMP_MIN_ZERO_C) / (TEMP_IDEAL_MIN_C - TEMP_MIN_ZERO_C)
    return 100.0 * (TEMP_MAX_ZERO_C - temp_c) / (TEMP_MAX_ZERO_C - TEMP_IDEAL_MAX_C)


def score_humidity(hum_pct: float) -> float:
    if not math.isfinite(hum_pct):
        return 0.0
    if HUM_IDEAL_MIN_PCT <= hum_pct <= HUM_IDEAL_MAX_PCT:
        return 100.0
    if hum_pct <= HUM_MIN_ZERO_PCT or hum_pct >= HUM_MAX_ZERO_PCT:
        return 0.0
    if hum_pct < HUM_IDEAL_MIN_PCT:
        return 100.0 * (hum_pct - HUM_MIN_ZERO_PCT) / (HUM_IDEAL_MIN_PCT - HUM_MIN_ZERO_PCT)
    return 100.0 * (HUM_MAX_ZERO_PCT - hum_pct) / (HUM_MAX_ZERO_PCT - HUM_IDEAL_MAX_PCT)


def grade_from_score(total_score: float) -> str:
    if not math.isfinite(total_score):
        return "POOR"
    if total_score >= GRADE_EXCELLENT_MIN:
        return "EXCELLENT"
    if total_score >= GRADE_GOOD_MIN:
        return "GOOD"
    if total_score >= GRADE_FAIR_MIN:
        return "FAIR"
    return "POOR"


def evaluate_environment(
    temp_c: float, hum_pct: float, lux: float, noise_level: float
) -> Tuple[float, float, float, float, str, str]:
    s_noise = score_noise(noise_level)
    s_light = score_light(lux)
    s_thermal = 0.5 * (score_temperature(temp_c) + score_humidity(hum_pct))
    s_total = clampf(
        WEIGHT_NOISE * s_noise + WEIGHT_LIGHT * s_light + WEIGHT_THERMAL * s_thermal,
        0.0,
        100.0,
    )
    flags: List[str] = []
    if math.isfinite(lux) and lux < LIGHT_WARN_LOW_LUX:
        flags.append("LOW_LIGHT")
    if math.isfinite(lux) and lux > LIGHT_WARN_HIGH_LUX:
        flags.append("HIGH_LIGHT")
    if math.isfinite(noise_level) and noise_level >= NOISE_WARN_HIGH:
        flags.append("HIGH_NOISE")
    if math.isfinite(temp_c) and (temp_c < TEMP_WARN_LOW_C or temp_c > TEMP_WARN_HIGH_C):
        flags.append("TEMP_OUT_OF_RANGE")
    if math.isfinite(hum_pct) and (hum_pct < HUM_WARN_LOW_PCT or hum_pct > HUM_WARN_HIGH_PCT):
        flags.append("HUM_OUT_OF_RANGE")
    warn_str = "|".join(flags) if flags else "NONE"
    return s_noise, s_light, s_thermal, s_total, grade_from_score(s_total), warn_str


# =============================================================================
# Synthetic Demo Session Generator
# =============================================================================
def generate_demo_csv(output_csv: Path, num_samples: int = 180, seed: int = 42) -> Path:
    """
    Generate a realistic 19-column library study session CSV (~7.5 minutes at
    2.5 s cadence) covering:
      - Phase 1 (0-49): Quiet, ideal study environment (EXCELLENT)
      - Phase 2 (50-89): Loud group talking burst (HIGH_NOISE, peaks >= 85)
      - Phase 3 (90-124): Dim lighting (< 150 Lux, LOW_LIGHT) + moderate noise
      - Phase 4 (125-154): Warm/humid HVAC-off + noisy/dim combined degradation (POOR)
      - Phase 5 (155-167): Direct sunlight glare (> 1000 Lux, HIGH_LIGHT)
      - Phase 6 (168-179): Recovery back to comfortable library conditions (EXCELLENT/GOOD)
    Includes realistic sensor jitter and occasional DHT22 NaN dropouts handled
    by MovingAverageFilter (N=5).
    """
    output_csv.parent.mkdir(parents=True, exist_ok=True)
    rng = np.random.default_rng(seed)

    ma_temp = MovingAverageFilter(MA_WINDOW_SIZE)
    ma_hum = MovingAverageFilter(MA_WINDOW_SIZE)
    ma_lux = MovingAverageFilter(MA_WINDOW_SIZE)
    ma_noise = MovingAverageFilter(MA_WINDOW_SIZE)

    start_dt = datetime.now().astimezone().replace(microsecond=0) - timedelta(
        seconds=num_samples * (SAMPLE_INTERVAL_MS / 1000.0)
    )

    with output_csv.open("w", newline="", encoding="utf-8") as fh:
        writer = csv.writer(fh, lineterminator="\n")
        writer.writerow(HOST_CSV_COLUMNS)

        for i in range(num_samples):
            uptime_ms = (i + 1) * SAMPLE_INTERVAL_MS
            ts = (start_dt + timedelta(milliseconds=uptime_ms)).isoformat(
                timespec="milliseconds"
            )

            # Baseline environmental profiles per phase
            if i < 50:
                # Phase 1: Ideal quiet study
                base_temp = 24.0 + 0.3 * math.sin(i / 10.0)
                base_hum = 54.0 + 1.5 * math.cos(i / 12.0)
                base_lux = 415.0 + 15.0 * math.sin(i / 8.0)
                base_rms = 9.5 + 2.0 * math.sin(i / 5.0)
                crest = 3.4
            elif i < 90:
                # Phase 2: Loud talking / group discussion burst
                t = (i - 50) / 39.0
                burst = math.sin(math.pi * t)
                base_temp = 24.8 + 0.6 * t
                base_hum = 57.0 + 2.5 * t
                base_lux = 395.0
                base_rms = 25.0 + 175.0 * (burst ** 1.3)
                crest = 3.8
            elif i < 125:
                # Phase 3: Dim lighting (< 150 Lux) + moderate rustling/murmur
                base_temp = 25.6 + 0.5 * math.sin((i - 90) / 7.0)
                base_hum = 60.0 + 2.0 * math.sin((i - 90) / 9.0)
                base_lux = 108.0 + 16.0 * math.sin((i - 90) / 6.0)
                base_rms = 28.0 + 12.0 * math.sin((i - 90) / 4.0)
                crest = 3.5
            elif i < 155:
                # Phase 4: Warm/humid (AC off) + dim + noisy combined stress
                t = (i - 125) / 29.0
                base_temp = 30.2 + 2.1 * math.sin(math.pi * t)
                base_hum = 75.5 + 6.0 * math.sin(math.pi * t)
                base_lux = 128.0 + 12.0 * math.cos((i - 125) / 5.0)
                base_rms = 95.0 + 55.0 * math.sin(math.pi * t)
                crest = 3.6
            elif i < 168:
                # Phase 5: Afternoon sunlight glare (> 1000 Lux)
                base_temp = 27.2 - 0.15 * (i - 155)
                base_hum = 64.0 - 0.4 * (i - 155)
                base_lux = 1140.0 + 60.0 * math.sin((i - 155) / 3.0)
                base_rms = 14.0
                crest = 3.3
            else:
                # Phase 6: Recovery to ideal study room
                base_temp = 24.4
                base_hum = 55.5
                base_lux = 410.0
                base_rms = 10.0
                crest = 3.3

            # Realistic raw sensor measurement noise + occasional transient spikes
            temp_raw = base_temp + float(rng.normal(0.0, 0.45))
            hum_raw = clampf(base_hum + float(rng.normal(0.0, 1.8)), 5.0, 99.0)
            lux_raw = max(0.0, base_lux + float(rng.normal(0.0, 22.0)))
            rms_mv = max(2.0, base_rms * float(np.exp(rng.normal(0.0, 0.22))))
            p2p_mv = min(3300.0, max(rms_mv * 2.2, rms_mv * crest * float(rng.uniform(0.85, 1.25))))

            # Inject 2 realistic DHT22 dropout samples (NaN) to verify NaN immunity
            if i in (37, 112):
                temp_raw = float("nan")
                hum_raw = float("nan")

            noise_raw = map_noise_to_index(rms_mv, p2p_mv)

            temp_filt = ma_temp.update(temp_raw)
            hum_filt = ma_hum.update(hum_raw)
            lux_filt = ma_lux.update(lux_raw)
            noise_filt = ma_noise.update(noise_raw)

            heat_index = compute_heat_index_c(temp_filt, hum_filt)
            s_noise, s_light, s_thermal, s_total, grade, warnings = evaluate_environment(
                temp_filt, hum_filt, lux_filt, noise_filt
            )

            fmt_nan2 = lambda v: "nan" if not math.isfinite(v) else f"{v:.2f}"
            fmt_nan1 = lambda v: "nan" if not math.isfinite(v) else f"{v:.1f}"

            writer.writerow(
                [
                    ts,
                    str(uptime_ms),
                    fmt_nan2(temp_raw),
                    f"{temp_filt:.2f}",
                    fmt_nan2(hum_raw),
                    f"{hum_filt:.2f}",
                    fmt_nan2(heat_index),
                    fmt_nan1(lux_raw),
                    f"{lux_filt:.1f}",
                    f"{p2p_mv:.1f}",
                    f"{rms_mv:.1f}",
                    f"{noise_raw:.1f}",
                    f"{noise_filt:.1f}",
                    f"{s_noise:.1f}",
                    f"{s_light:.1f}",
                    f"{s_thermal:.1f}",
                    f"{s_total:.1f}",
                    grade,
                    warnings,
                ]
            )

    return output_csv


# =============================================================================
# CSV Loading & Validation (18-col ESP32 & 19-col Host-Logged)
# =============================================================================
def load_telemetry_csv(csv_path: Path) -> Tuple[pd.DataFrame, bool]:
    """
    Load either a 19-column host-logged CSV or an 18-column raw ESP32 CSV.
    Tolerates `#` diagnostic comment lines, duplicate header lines, and `nan`.
    Returns `(dataframe, has_wall_clock)`.
    """
    if not csv_path.exists():
        raise FileNotFoundError(f"Input CSV not found: {csv_path}")

    df = pd.read_csv(
        csv_path,
        comment="#",
        dtype=str,
        keep_default_na=False,
    )
    df.columns = [c.strip() for c in df.columns]

    missing_required = [c for c in ESP32_CSV_COLUMNS if c not in df.columns]
    if missing_required:
        raise ValueError(
            f"Input CSV is missing required ESP32 protocol columns: {missing_required}"
        )

    # Filter out any duplicate header rows from mid-session ESP32 resets
    df = df[df["uptime_ms"].str.strip() != "uptime_ms"].copy()
    if df.empty:
        raise ValueError(f"No telemetry data rows found in {csv_path}")

    for col in NUMERIC_COLUMNS:
        df[col] = pd.to_numeric(df[col].str.strip(), errors="coerce")

    df["grade"] = df["grade"].str.strip().replace("", "POOR")
    df["warnings"] = df["warnings"].str.strip().replace("", "NONE")

    has_wall_clock = False
    if "host_timestamp" in df.columns:
        parsed_ts = pd.to_datetime(df["host_timestamp"].str.strip(), errors="coerce")
        if parsed_ts.notna().sum() >= max(1, int(0.8 * len(df))):
            df["_time_dt"] = parsed_ts
            has_wall_clock = True

    df["_elapsed_s"] = df["uptime_ms"] / 1000.0
    if not has_wall_clock:
        # Normalize elapsed seconds relative to first row if uptime_ms is valid
        if df["_elapsed_s"].notna().any():
            first_t = float(df["_elapsed_s"].dropna().iloc[0])
            df["_elapsed_rel_s"] = df["_elapsed_s"] - first_t
        else:
            df["_elapsed_rel_s"] = np.arange(len(df), dtype=float) * (SAMPLE_INTERVAL_MS / 1000.0)

    df = df.reset_index(drop=True)
    return df, has_wall_clock


# =============================================================================
# Statistical Computations
# =============================================================================
def compute_descriptive_stats(df: pd.DataFrame) -> pd.DataFrame:
    rows = []
    for col in STAT_COLUMNS:
        s = df[col].dropna()
        if s.empty:
            rows.append(
                {
                    "metric": col,
                    "count": 0,
                    "mean": np.nan,
                    "std": np.nan,
                    "min": np.nan,
                    "max": np.nan,
                    "median": np.nan,
                }
            )
        else:
            rows.append(
                {
                    "metric": col,
                    "count": int(s.count()),
                    "mean": float(s.mean()),
                    "std": float(s.std(ddof=1)) if len(s) > 1 else 0.0,
                    "min": float(s.min()),
                    "max": float(s.max()),
                    "median": float(s.median()),
                }
            )
    return pd.DataFrame(rows)


def compute_filter_comparison(df: pd.DataFrame) -> pd.DataFrame:
    pairs = [
        ("Temperature (°C)", "temp_raw_c", "temp_filt_c"),
        ("Humidity (% RH)", "hum_raw_pct", "hum_filt_pct"),
        ("Illuminance (Lux)", "lux_raw", "lux_filt"),
        ("Noise Index (0-100)", "noise_raw", "noise_filt"),
    ]
    rows = []
    for label, raw_col, filt_col in pairs:
        raw_s = df[raw_col].dropna()
        filt_s = df[filt_col].dropna()
        raw_std = float(raw_s.std(ddof=1)) if len(raw_s) > 1 else 0.0
        filt_std = float(filt_s.std(ddof=1)) if len(filt_s) > 1 else 0.0
        std_red = ((raw_std - filt_std) / raw_std * 100.0) if raw_std > 1e-9 else 0.0

        raw_var = raw_std ** 2
        filt_var = filt_std ** 2
        var_red = ((raw_var - filt_var) / raw_var * 100.0) if raw_var > 1e-12 else 0.0

        # Step-to-step high-frequency jitter Std Dev reduction
        raw_diff_std = float(raw_s.diff().dropna().std(ddof=1)) if len(raw_s) > 2 else 0.0
        filt_diff_std = float(filt_s.diff().dropna().std(ddof=1)) if len(filt_s) > 2 else 0.0
        jitter_red = (
            ((raw_diff_std - filt_diff_std) / raw_diff_std * 100.0)
            if raw_diff_std > 1e-9
            else 0.0
        )

        rows.append(
            {
                "channel": label,
                "raw_std": raw_std,
                "filt_std": filt_std,
                "std_reduction_pct": std_red,
                "var_reduction_pct": var_red,
                "jitter_reduction_pct": jitter_red,
            }
        )
    return pd.DataFrame(rows)


def _pct(series_bool: pd.Series) -> Tuple[int, float]:
    total = int(len(series_bool))
    if total == 0:
        return 0, 0.0
    cnt = int(series_bool.sum())
    return cnt, (cnt / total) * 100.0


def compute_threshold_compliance(df: pd.DataFrame) -> List[Dict[str, object]]:
    lux = df["lux_filt"].dropna()
    noise = df["noise_filt"].dropna()
    temp = df["temp_filt_c"].dropna()
    hum = df["hum_filt_pct"].dropna()

    checks = [
        ("Light", "Low Light Warning (< 150 Lux)", lux < LIGHT_WARN_LOW_LUX),
        (
            "Light",
            "Ideal Range ([300, 500] Lux)",
            (lux >= LIGHT_IDEAL_MIN_LUX) & (lux <= LIGHT_IDEAL_MAX_LUX),
        ),
        ("Light", "Glare Warning (> 1000 Lux)", lux > LIGHT_WARN_HIGH_LUX),
        ("Noise", "Ideal Quiet (<= 30)", noise <= NOISE_IDEAL_MAX),
        ("Noise", "High Noise Warning (>= 65)", noise >= NOISE_WARN_HIGH),
        ("Noise", "Zero-Score Noise (>= 85)", noise >= NOISE_ZERO_POINT),
        (
            "Temperature",
            "Ideal Range ([22, 26] °C)",
            (temp >= TEMP_IDEAL_MIN_C) & (temp <= TEMP_IDEAL_MAX_C),
        ),
        (
            "Temperature",
            "Warning Outside [18, 30] °C",
            (temp < TEMP_WARN_LOW_C) | (temp > TEMP_WARN_HIGH_C),
        ),
        (
            "Humidity",
            "Ideal Range ([45, 65] % RH)",
            (hum >= HUM_IDEAL_MIN_PCT) & (hum <= HUM_IDEAL_MAX_PCT),
        ),
        (
            "Humidity",
            "Warning Outside [30, 75] % RH",
            (hum < HUM_WARN_LOW_PCT) | (hum > HUM_WARN_HIGH_PCT),
        ),
    ]

    results: List[Dict[str, object]] = []
    for channel, condition, mask in checks:
        cnt, pct = _pct(mask)
        results.append(
            {
                "channel": channel,
                "condition": condition,
                "count": cnt,
                "total": int(len(mask)),
                "pct": pct,
            }
        )
    return results


def compute_grade_distribution(df: pd.DataFrame) -> List[Dict[str, object]]:
    total = len(df)
    counts = df["grade"].value_counts()
    rows = []
    for g in ALL_GRADES:
        cnt = int(counts.get(g, 0))
        rows.append({"grade": g, "count": cnt, "pct": (cnt / total * 100.0) if total else 0.0})
    return rows


def compute_warning_distribution(df: pd.DataFrame) -> List[Dict[str, object]]:
    total = len(df)
    flag_counts: Dict[str, int] = {f: 0 for f in ALL_WARNING_FLAGS}
    for entry in df["warnings"].astype(str):
        entry = entry.strip()
        if not entry or entry == "NONE":
            flag_counts["NONE"] += 1
        else:
            seen = set(tok.strip() for tok in entry.split("|") if tok.strip())
            for tok in seen:
                flag_counts[tok] = flag_counts.get(tok, 0) + 1

    rows = []
    for flag in ALL_WARNING_FLAGS:
        cnt = flag_counts.get(flag, 0)
        rows.append({"warning": flag, "count": cnt, "pct": (cnt / total * 100.0) if total else 0.0})
    return rows


# =============================================================================
# Report Formatting (Markdown + Console)
# =============================================================================
def build_markdown_report(
    input_label: str,
    df: pd.DataFrame,
    has_wall_clock: bool,
    desc_df: pd.DataFrame,
    filter_df: pd.DataFrame,
    compliance: List[Dict[str, object]],
    grades: List[Dict[str, object]],
    warnings: List[Dict[str, object]],
    corr_df: pd.DataFrame,
) -> str:
    lines: List[str] = []
    n_rows = len(df)
    if has_wall_clock:
        t_start = df["_time_dt"].dropna().iloc[0]
        t_end = df["_time_dt"].dropna().iloc[-1]
        duration_s = (t_end - t_start).total_seconds()
        time_span = f"{t_start.isoformat(timespec='seconds')} -> {t_end.isoformat(timespec='seconds')} ({duration_s:.1f} s)"
    else:
        duration_s = float(df["_elapsed_rel_s"].iloc[-1] - df["_elapsed_rel_s"].iloc[0])
        time_span = f"Elapsed uptime: {duration_s:.1f} s (18-column raw ESP32 CSV)"

    lines.append("# Library Study Environment Monitoring — Statistical Report")
    lines.append("")
    lines.append(f"- **Source CSV**: `{input_label}`")
    lines.append(f"- **Samples Analyzed**: `{n_rows}`")
    lines.append(f"- **Time Span**: {time_span}")
    lines.append(f"- **Mean Total Study Score**: `{df['score_total'].mean():.2f} / 100`")
    lines.append("")

    lines.append("## 1. Descriptive Statistics (Thống kê mô tả)")
    lines.append("")
    lines.append("| Metric | Count | Mean | Std Dev | Min | Median | Max |")
    lines.append("|---|---:|---:|---:|---:|---:|---:|")
    for _, r in desc_df.iterrows():
        lines.append(
            f"| `{r['metric']}` | {int(r['count'])} | {r['mean']:.2f} | "
            f"{r['std']:.2f} | {r['min']:.2f} | {r['median']:.2f} | {r['max']:.2f} |"
        )
    lines.append("")

    lines.append("## 2. Moving Average Filter (N=5) Noise-Reduction Comparison")
    lines.append("")
    lines.append(
        "| Channel | Raw Std Dev | Filtered Std Dev | Std Reduction (%) | Variance Reduction (%) | Step-Jitter Reduction (%) |"
    )
    lines.append("|---|---:|---:|---:|---:|---:|")
    for _, r in filter_df.iterrows():
        lines.append(
            f"| {r['channel']} | {r['raw_std']:.3f} | {r['filt_std']:.3f} | "
            f"{r['std_reduction_pct']:.1f}% | {r['var_reduction_pct']:.1f}% | "
            f"{r['jitter_reduction_pct']:.1f}% |"
        )
    lines.append("")

    lines.append("## 3. Threshold Exceedance & Compliance (% Vượt ngưỡng & Đạt chuẩn)")
    lines.append("")
    lines.append("| Channel | Criterion | Samples | Percentage |")
    lines.append("|---|---|---:|---:|")
    for item in compliance:
        lines.append(
            f"| {item['channel']} | {item['condition']} | "
            f"{item['count']}/{item['total']} | {item['pct']:.1f}% |"
        )
    lines.append("")

    lines.append("## 4. Grade & Warning Flag Distribution")
    lines.append("")
    lines.append("### Overall Grade Distribution")
    lines.append("")
    lines.append("| Grade | Count | Percentage |")
    lines.append("|---|---:|---:|")
    for g in grades:
        lines.append(f"| `{g['grade']}` | {g['count']} | {g['pct']:.1f}% |")
    lines.append("")

    lines.append("### Warning Flag Occurrences")
    lines.append("")
    lines.append("| Warning Flag | Occurrences | Percentage of Samples |")
    lines.append("|---|---:|---:|")
    for w in warnings:
        lines.append(f"| `{w['warning']}` | {w['count']} | {w['pct']:.1f}% |")
    lines.append("")

    lines.append("## 5. Pearson Correlation Matrix")
    lines.append("")
    cols = list(corr_df.columns)
    lines.append("| Variable | " + " | ".join(f"`{c}`" for c in cols) + " |")
    lines.append("|---|" + "|".join("---:" for _ in cols) + "|")
    for row_col in cols:
        vals = []
        for col in cols:
            v = corr_df.loc[row_col, col]
            vals.append("N/A" if pd.isna(v) else f"{v:.2f}")
        lines.append(f"| `{row_col}` | " + " | ".join(vals) + " |")
    lines.append("")
    return "\n".join(lines)


# =============================================================================
# Visualizations (160 DPI PNGs)
# =============================================================================
def _get_x_axis(df: pd.DataFrame, has_wall_clock: bool) -> Tuple[object, str]:
    if has_wall_clock:
        return df["_time_dt"], "Wall-Clock Time / Thời gian thực (HH:MM:SS)"
    return df["_elapsed_rel_s"], "Elapsed Time / Thời gian đo (seconds)"


def _format_x_axis(ax: plt.Axes, has_wall_clock: bool) -> None:
    if has_wall_clock:
        ax.xaxis.set_major_formatter(mdates.DateFormatter("%H:%M:%S"))
        plt.setp(ax.get_xticklabels(), rotation=20, ha="right")


def plot_raw_vs_filtered(df: pd.DataFrame, has_wall_clock: bool, out_path: Path) -> None:
    x_vals, x_label = _get_x_axis(df, has_wall_clock)

    fig, axes = plt.subplots(4, 1, figsize=(13, 12.5), sharex=True, dpi=160)
    fig.suptitle(
        "Raw vs. Filtered (Moving Average N=5) Sensor Telemetry\n"
        "So sánh dữ liệu cảm biến thô (Raw) và sau lọc trung bình trượt (MA N=5)",
        fontsize=13,
        fontweight="bold",
        y=0.995,
    )

    # 1. Temperature
    ax = axes[0]
    ax.axhspan(TEMP_IDEAL_MIN_C, TEMP_IDEAL_MAX_C, color="#2ecc71", alpha=0.16, label="Ideal 22–26 °C")
    ax.axhline(TEMP_WARN_LOW_C, color="#e67e22", linestyle="--", linewidth=1.1, label="Warn 18 / 30 °C")
    ax.axhline(TEMP_WARN_HIGH_C, color="#e67e22", linestyle="--", linewidth=1.1)
    ax.plot(x_vals, df["temp_raw_c"], color="#e74c3c", alpha=0.38, marker=".", markersize=3.5, linewidth=1.0, label="Raw Temp")
    ax.plot(x_vals, df["temp_filt_c"], color="#c0392b", linewidth=2.1, label="Filtered Temp (MA N=5)")
    ax.set_ylabel("Temperature\nNhiệt độ (°C)", fontsize=9.5)
    ax.grid(True, linestyle=":", alpha=0.5)
    ax.legend(loc="upper right", ncol=4, fontsize=8, framealpha=0.88)

    # 2. Humidity
    ax = axes[1]
    ax.axhspan(HUM_IDEAL_MIN_PCT, HUM_IDEAL_MAX_PCT, color="#2ecc71", alpha=0.16, label="Ideal 45–65% RH")
    ax.axhline(HUM_WARN_LOW_PCT, color="#e67e22", linestyle="--", linewidth=1.1, label="Warn 30 / 75% RH")
    ax.axhline(HUM_WARN_HIGH_PCT, color="#e67e22", linestyle="--", linewidth=1.1)
    ax.plot(x_vals, df["hum_raw_pct"], color="#3498db", alpha=0.38, marker=".", markersize=3.5, linewidth=1.0, label="Raw Hum")
    ax.plot(x_vals, df["hum_filt_pct"], color="#1f618d", linewidth=2.1, label="Filtered Hum (MA N=5)")
    ax.set_ylabel("Humidity\nĐộ ẩm (% RH)", fontsize=9.5)
    ax.grid(True, linestyle=":", alpha=0.5)
    ax.legend(loc="upper right", ncol=4, fontsize=8, framealpha=0.88)

    # 3. Illuminance
    ax = axes[2]
    ax.axhspan(LIGHT_IDEAL_MIN_LUX, LIGHT_IDEAL_MAX_LUX, color="#2ecc71", alpha=0.16, label="Ideal 300–500 Lux")
    ax.axhline(LIGHT_WARN_LOW_LUX, color="#e74c3c", linestyle="--", linewidth=1.1, label="Low Light < 150 Lux")
    ax.axhline(LIGHT_WARN_HIGH_LUX, color="#8e44ad", linestyle="--", linewidth=1.1, label="Glare > 1000 Lux")
    ax.plot(x_vals, df["lux_raw"], color="#f39c12", alpha=0.40, marker=".", markersize=3.5, linewidth=1.0, label="Raw Lux")
    ax.plot(x_vals, df["lux_filt"], color="#b9770e", linewidth=2.1, label="Filtered Lux (MA N=5)")
    ax.set_ylabel("Illuminance\nĐộ rọi (Lux)", fontsize=9.5)
    ax.grid(True, linestyle=":", alpha=0.5)
    ax.legend(loc="upper right", ncol=5, fontsize=8, framealpha=0.88)

    # 4. Noise Index
    ax = axes[3]
    ax.axhspan(0.0, NOISE_IDEAL_MAX, color="#2ecc71", alpha=0.16, label="Ideal <= 30")
    ax.axhline(NOISE_WARN_HIGH, color="#e67e22", linestyle="--", linewidth=1.1, label="High Noise >= 65")
    ax.axhline(NOISE_ZERO_POINT, color="#c0392b", linestyle="--", linewidth=1.1, label="Zero-Score >= 85")
    ax.plot(x_vals, df["noise_raw"], color="#9b59b6", alpha=0.38, marker=".", markersize=3.5, linewidth=1.0, label="Raw Noise")
    ax.plot(x_vals, df["noise_filt"], color="#5b2c6f", linewidth=2.1, label="Filtered Noise (MA N=5)")
    ax.set_ylabel("Noise Index\nChỉ số ồn (0–100)", fontsize=9.5)
    ax.set_ylim(-2, 105)
    ax.set_xlabel(x_label, fontsize=10)
    ax.grid(True, linestyle=":", alpha=0.5)
    ax.legend(loc="upper right", ncol=5, fontsize=8, framealpha=0.88)

    _format_x_axis(axes[3], has_wall_clock)
    fig.tight_layout(rect=[0, 0, 1, 0.965])
    fig.savefig(out_path, dpi=160)
    plt.close(fig)


def plot_study_score_timeline(df: pd.DataFrame, has_wall_clock: bool, out_path: Path) -> None:
    x_vals, x_label = _get_x_axis(df, has_wall_clock)

    fig, ax = plt.subplots(figsize=(13, 6.2), dpi=160)

    # Grade zones background shading
    ax.axhspan(GRADE_EXCELLENT_MIN, 100.0, color="#2ecc71", alpha=0.12)
    ax.axhspan(GRADE_GOOD_MIN, GRADE_EXCELLENT_MIN, color="#3498db", alpha=0.10)
    ax.axhspan(GRADE_FAIR_MIN, GRADE_GOOD_MIN, color="#f39c12", alpha=0.10)
    ax.axhspan(0.0, GRADE_FAIR_MIN, color="#e74c3c", alpha=0.10)

    ax.axhline(GRADE_EXCELLENT_MIN, color="#27ae60", linestyle="--", linewidth=1.0, alpha=0.8)
    ax.axhline(GRADE_GOOD_MIN, color="#2980b9", linestyle="--", linewidth=1.0, alpha=0.8)
    ax.axhline(GRADE_FAIR_MIN, color="#d35400", linestyle="--", linewidth=1.0, alpha=0.8)

    ax.plot(x_vals, df["score_noise"], color="#8e44ad", linewidth=1.4, alpha=0.85, label="Noise Sub-score / Độ ồn (40%)")
    ax.plot(x_vals, df["score_light"], color="#f39c12", linewidth=1.4, alpha=0.85, label="Light Sub-score / Ánh sáng (35%)")
    ax.plot(x_vals, df["score_thermal"], color="#2980b9", linewidth=1.4, alpha=0.85, label="Thermal Sub-score / Nhiệt-Ẩm (25%)")
    ax.plot(x_vals, df["score_total"], color="#111111", linewidth=2.6, label="Total Study Score / Điểm tổng (100%)")

    # Zone labels pinned to right side of plot
    trans = ax.get_yaxis_transform()
    ax.text(0.992, 92.5, "EXCELLENT (>=85)", transform=trans, ha="right", va="center", fontsize=8.5, fontweight="bold", color="#1e8449")
    ax.text(0.992, 77.5, "GOOD (70–85)", transform=trans, ha="right", va="center", fontsize=8.5, fontweight="bold", color="#1f618d")
    ax.text(0.992, 60.0, "FAIR (50–70)", transform=trans, ha="right", va="center", fontsize=8.5, fontweight="bold", color="#a04000")
    ax.text(0.992, 25.0, "POOR (<50)", transform=trans, ha="right", va="center", fontsize=8.5, fontweight="bold", color="#922b21")

    ax.set_title(
        "Library Study Environment Score Timeline\n"
        "Biểu đồ điểm chất lượng môi trường học tập theo thời gian",
        fontsize=12.5,
        fontweight="bold",
    )
    ax.set_ylabel("Score / Điểm số (0–100)", fontsize=10)
    ax.set_xlabel(x_label, fontsize=10)
    ax.set_ylim(-2, 105)
    ax.grid(True, linestyle=":", alpha=0.5)
    ax.legend(loc="lower left", ncol=2, fontsize=9, framealpha=0.9)

    _format_x_axis(ax, has_wall_clock)
    fig.tight_layout()
    fig.savefig(out_path, dpi=160)
    plt.close(fig)


def plot_correlation_heatmap(corr_df: pd.DataFrame, out_path: Path) -> None:
    matrix = corr_df.to_numpy(dtype=float)
    labels = [CORR_LABELS.get(c, c) for c in corr_df.columns]
    n = len(labels)

    fig, ax = plt.subplots(figsize=(9.5, 8.2), dpi=160)
    masked = np.ma.masked_invalid(matrix)
    cmap = plt.get_cmap("coolwarm").copy()
    cmap.set_bad(color="#dddddd")

    im = ax.imshow(masked, cmap=cmap, vmin=-1.0, vmax=1.0, aspect="equal")
    cbar = fig.colorbar(im, ax=ax, fraction=0.046, pad=0.04)
    cbar.set_label("Pearson r", fontsize=10)

    ax.set_xticks(range(n))
    ax.set_yticks(range(n))
    ax.set_xticklabels(labels, rotation=35, ha="right", fontsize=9.5)
    ax.set_yticklabels(labels, fontsize=9.5)

    for i in range(n):
        for j in range(n):
            val = matrix[i, j]
            if np.isnan(val):
                txt, color = "N/A", "#444444"
            else:
                txt = f"{val:.2f}"
                color = "white" if abs(val) > 0.55 else "#111111"
            ax.text(j, i, txt, ha="center", va="center", color=color, fontsize=8.5, fontweight="bold")

    ax.set_title(
        "Pearson Correlation Matrix — Sensors & Study Scores\n"
        "Ma trận tương quan Pearson giữa các thông số môi trường và điểm học tập",
        fontsize=11.5,
        fontweight="bold",
        pad=14,
    )
    fig.tight_layout()
    fig.savefig(out_path, dpi=160)
    plt.close(fig)


# =============================================================================
# CLI Entry Point
# =============================================================================
def build_arg_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(
        description=(
            "Compute statistical reports and generate raw-vs-filtered, score "
            "timeline, and correlation heatmap PNGs from ESP32 library telemetry CSV."
        )
    )
    parser.add_argument(
        "--input",
        type=Path,
        default=None,
        help="Path to logged CSV (19-col host CSV or 18-col raw ESP32 CSV).",
    )
    parser.add_argument(
        "--generate-demo",
        action="store_true",
        help=(
            "Generate a realistic synthetic 19-column library session CSV "
            "(<output-dir>/demo_session.csv) and run full analysis & plotting."
        ),
    )
    parser.add_argument(
        "--output-dir",
        type=Path,
        default=Path("data/report"),
        help="Output directory for report_summary.md, summary_stats.csv, and PNG charts (default: data/report).",
    )
    return parser


def main(argv: Optional[Sequence[str]] = None) -> int:
    parser = build_arg_parser()
    args = parser.parse_args(argv)

    if args.input is None and not args.generate_demo:
        parser.error("Provide --input <path.csv> or use --generate-demo.")

    output_dir: Path = args.output_dir
    output_dir.mkdir(parents=True, exist_ok=True)

    if args.generate_demo:
        input_csv = output_dir / "demo_session.csv"
        generate_demo_csv(input_csv)
        print(f"[DEMO] Generated synthetic 19-column session CSV: {input_csv}")
    else:
        input_csv = args.input

    df, has_wall_clock = load_telemetry_csv(input_csv)

    desc_df = compute_descriptive_stats(df)
    filter_df = compute_filter_comparison(df)
    compliance = compute_threshold_compliance(df)
    grades = compute_grade_distribution(df)
    warnings = compute_warning_distribution(df)
    corr_df = df[list(CORR_COLUMNS)].corr(method="pearson")

    # Save tabular stats & Markdown report
    stats_csv_path = output_dir / "summary_stats.csv"
    desc_df.to_csv(stats_csv_path, index=False, float_format="%.4f")

    report_md = build_markdown_report(
        input_label=str(input_csv),
        df=df,
        has_wall_clock=has_wall_clock,
        desc_df=desc_df,
        filter_df=filter_df,
        compliance=compliance,
        grades=grades,
        warnings=warnings,
        corr_df=corr_df,
    )
    report_md_path = output_dir / "report_summary.md"
    report_md_path.write_text(report_md, encoding="utf-8")

    # Generate high-DPI PNG visualizations
    raw_vs_filt_png = output_dir / "raw_vs_filtered.png"
    score_png = output_dir / "study_score_timeline.png"
    heatmap_png = output_dir / "correlation_heatmap.png"

    plot_raw_vs_filtered(df, has_wall_clock, raw_vs_filt_png)
    plot_study_score_timeline(df, has_wall_clock, score_png)
    plot_correlation_heatmap(corr_df, heatmap_png)

    # Print full report neatly to stdout
    print(report_md)
    print("=== Generated Artifacts ===")
    print(f"  Summary Report : {report_md_path}")
    print(f"  Stats CSV      : {stats_csv_path}")
    print(f"  Chart 1        : {raw_vs_filt_png}")
    print(f"  Chart 2        : {score_png}")
    print(f"  Chart 3        : {heatmap_png}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
