#!/usr/bin/env python3
"""
Serial CSV Logger for ESP32 Library Study Environment Monitoring Station.

Captures 18-column CSV telemetry emitted by the ESP32 over UART (115200 8N1),
validates each row against docs/SERIAL_CSV_PROTOCOL.md, prepends an ISO-8601
local `host_timestamp`, and streams clean 19-column rows to disk.
"""

from __future__ import annotations

import argparse
import csv
import fnmatch
import math
import sys
import time
from datetime import datetime
from pathlib import Path
from typing import Any, List, Optional, Sequence, Tuple

# Exact 18-column schema defined in firmware/library_monitor_station/config.h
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
ESP32_CSV_HEADER: str = ",".join(ESP32_CSV_COLUMNS)
HOST_CSV_COLUMNS: Tuple[str, ...] = ("host_timestamp",) + ESP32_CSV_COLUMNS

DEFAULT_BAUD: int = 115200
CP2102_VID: int = 0x10C4
CP2102_PID: int = 0xEA60
ESP32_PORT_PATTERNS: Tuple[str, ...] = (
    "/dev/cu.SLAB_USBtoUART*",
    "/dev/cu.usbserial*",
    "/dev/ttyUSB*",
)

VALID_GRADES = frozenset({"EXCELLENT", "GOOD", "FAIR", "POOR"})
VALID_WARNINGS = frozenset(
    {
        "LOW_LIGHT",
        "HIGH_LIGHT",
        "HIGH_NOISE",
        "TEMP_OUT_OF_RANGE",
        "HUM_OUT_OF_RANGE",
    }
)


def _import_pyserial() -> Tuple[Any, Any]:
    """Import pyserial lazily so `--help` works before dependencies are installed."""
    try:
        import serial  # type: ignore
        import serial.tools.list_ports as list_ports  # type: ignore
    except ImportError as exc:
        print(
            "Error: pyserial is required to access serial ports.\n"
            "Install dependencies with: pip install -r python/requirements.txt",
            file=sys.stderr,
        )
        raise SystemExit(1) from exc
    return serial, list_ports


def format_host_timestamp() -> str:
    """Return current local time as ISO-8601 string with timezone and ms precision."""
    return datetime.now().astimezone().isoformat(timespec="milliseconds")


def default_output_path() -> Path:
    """Build default output CSV path: data/library_log_<YYYYMMDD_HHMMSS>.csv."""
    stamp = datetime.now().strftime("%Y%m%d_%H%M%S")
    return Path("data") / f"library_log_{stamp}.csv"


def _port_priority(port: Any) -> Tuple[int, int, str]:
    """Sort key preferring CP2102 VID/PID and macOS /dev/cu.* callout devices."""
    device = str(getattr(port, "device", ""))
    vid = getattr(port, "vid", None)
    pid = getattr(port, "pid", None)

    is_cp2102 = vid == CP2102_VID and pid == CP2102_PID
    matches_pattern = any(fnmatch.fnmatch(device, pat) for pat in ESP32_PORT_PATTERNS)

    if is_cp2102:
        tier = 0
    elif matches_pattern:
        tier = 1
    else:
        tier = 2

    # On macOS, prefer /dev/cu.* over /dev/tty.* to avoid DCD hang.
    callout_rank = 0 if device.startswith("/dev/cu.") else 1
    return (tier, callout_rank, device)


def is_esp32_candidate(port: Any) -> bool:
    """Return True if port matches CP2102 VID/PID (10C4:EA60) or known ESP32 paths."""
    device = str(getattr(port, "device", ""))
    vid = getattr(port, "vid", None)
    pid = getattr(port, "pid", None)
    if vid == CP2102_VID and pid == CP2102_PID:
        return True
    return any(fnmatch.fnmatch(device, pat) for pat in ESP32_PORT_PATTERNS)


def format_port_line(port: Any) -> str:
    """Format a serial port descriptor into a readable single-line summary."""
    device = getattr(port, "device", "unknown")
    desc = getattr(port, "description", "") or "n/a"
    vid = getattr(port, "vid", None)
    pid = getattr(port, "pid", None)
    vid_pid = f"{vid:04X}:{pid:04X}" if (vid is not None and pid is not None) else "----:----"
    tag = " [ESP32/CP2102 match]" if is_esp32_candidate(port) else ""
    return f"  - {device}  (VID:PID={vid_pid}, {desc}){tag}"


def print_available_ports(ports: Sequence[Any], stream: Any = None) -> None:
    """Print detected serial ports in a user-friendly format."""
    out = stream or sys.stdout
    if not ports:
        print("No serial ports detected.", file=out)
        return
    print("Available serial ports:", file=out)
    for port in sorted(ports, key=_port_priority):
        print(format_port_line(port), file=out)


def detect_esp32_port(list_ports_mod: Any) -> Optional[str]:
    """Auto-detect the best matching ESP32 CP2102 serial port."""
    ports = list(list_ports_mod.comports())
    candidates = [p for p in ports if is_esp32_candidate(p)]
    if not candidates:
        return None
    candidates.sort(key=_port_priority)
    return str(candidates[0].device)


def validate_esp32_fields(fields: List[str]) -> bool:
    """
    Validate a split 18-column ESP32 CSV row.

    Rules (per docs/SERIAL_CSV_PROTOCOL.md):
      - Exactly 18 comma-separated fields.
      - Field 0 (`uptime_ms`) parses as non-negative int.
      - Fields 1..15 parse as float (finite or `nan`; rejects +/-inf and garbage).
      - Field 16 (`grade`) is a valid grade token.
      - Field 17 (`warnings`) is `NONE` or `|`-joined valid warning flags.
    """
    if len(fields) != len(ESP32_CSV_COLUMNS):
        return False

    try:
        uptime_ms = int(fields[0])
    except ValueError:
        return False
    if uptime_ms < 0:
        return False

    for raw_val in fields[1:16]:
        if not raw_val:
            return False
        try:
            num = float(raw_val)
        except ValueError:
            return False
        if math.isinf(num):
            return False

    grade = fields[16]
    if grade not in VALID_GRADES:
        return False

    warnings = fields[17]
    if not warnings:
        return False
    if warnings != "NONE":
        tokens = warnings.split("|")
        if not tokens or any(tok not in VALID_WARNINGS for tok in tokens):
            return False

    return True


def classify_line(raw_line: str) -> Tuple[str, Optional[List[str]], str]:
    """
    Classify a single stripped serial line.

    Returns a tuple `(kind, fields, text)` where `kind` is one of:
      - `"empty"`: blank line
      - `"comment"`: diagnostic line starting with `#`
      - `"header"`: exact match to ESP32 `CSV_HEADER`
      - `"data"`: valid 18-column telemetry row (`fields` is list of 18 strings)
      - `"malformed"`: corrupted or partial line
    """
    stripped = raw_line.strip()
    if not stripped:
        return ("empty", None, "")

    if stripped.startswith("#"):
        msg = stripped[2:] if stripped.startswith("# ") else stripped[1:].lstrip()
        return ("comment", None, msg)

    if stripped == ESP32_CSV_HEADER:
        return ("header", None, stripped)

    fields = [part.strip() for part in stripped.split(",")]
    if tuple(fields) == ESP32_CSV_COLUMNS:
        return ("header", None, stripped)

    if validate_esp32_fields(fields):
        return ("data", fields, stripped)

    return ("malformed", None, stripped)


def build_arg_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(
        description=(
            "Capture ESP32 Library Study Environment Monitoring Station CSV "
            "telemetry over Serial and save a 19-column timestamped CSV."
        )
    )
    parser.add_argument(
        "--port",
        default=None,
        help=(
            "Serial port path (e.g., /dev/cu.SLAB_USBtoUART or /dev/ttyUSB0). "
            "If omitted, auto-detects ESP32 CP2102 ports."
        ),
    )
    parser.add_argument(
        "--baud",
        type=int,
        default=DEFAULT_BAUD,
        help=f"Serial baud rate (default: {DEFAULT_BAUD}).",
    )
    parser.add_argument(
        "--output",
        type=Path,
        default=None,
        help="Output CSV file path (default: data/library_log_<YYYYMMDD_HHMMSS>.csv).",
    )
    parser.add_argument(
        "--duration",
        type=float,
        default=None,
        help="Optional capture duration in seconds (default: run until Ctrl+C).",
    )
    parser.add_argument(
        "--list-ports",
        action="store_true",
        help="List detected serial ports and exit.",
    )
    parser.add_argument(
        "--quiet-comments",
        action="store_true",
        help="Suppress printing '# ' ESP32 diagnostic log lines to the console.",
    )
    return parser


def main(argv: Optional[Sequence[str]] = None) -> int:
    parser = build_arg_parser()
    args = parser.parse_args(argv)

    if args.duration is not None and args.duration <= 0:
        parser.error("--duration must be a positive number of seconds.")

    serial_mod, list_ports_mod = _import_pyserial()

    if args.list_ports:
        print_available_ports(list(list_ports_mod.comports()))
        return 0

    port_path: Optional[str] = args.port
    if port_path is None:
        port_path = detect_esp32_port(list_ports_mod)
        if port_path is None:
            print(
                "Error: Could not auto-detect an ESP32 CP2102 serial port "
                "(/dev/cu.SLAB_USBtoUART*, /dev/cu.usbserial*, /dev/ttyUSB*, "
                "or VID:PID 10C4:EA60).",
                file=sys.stderr,
            )
            print_available_ports(list(list_ports_mod.comports()), stream=sys.stderr)
            print(
                "Hint: Specify a port explicitly with --port <device>.",
                file=sys.stderr,
            )
            return 1
        print(f"[LOGGER] Auto-detected ESP32 port: {port_path}")

    output_path: Path = args.output if args.output is not None else default_output_path()
    output_path.parent.mkdir(parents=True, exist_ok=True)

    rows_saved = 0
    malformed_skipped = 0
    headers_seen = 0
    start_monotonic = time.monotonic()

    print(f"[LOGGER] Opening {port_path} @ {args.baud} baud -> {output_path}")
    if args.duration is not None:
        print(f"[LOGGER] Capture duration limit: {args.duration:.1f} s (Ctrl+C to stop early)")
    else:
        print("[LOGGER] Recording continuously... Press Ctrl+C to stop.")

    try:
        with serial_mod.Serial(port=port_path, baudrate=args.baud, timeout=1.0) as ser:
            with output_path.open("w", newline="", encoding="utf-8") as csv_file:
                writer = csv.writer(csv_file, lineterminator="\n")
                writer.writerow(HOST_CSV_COLUMNS)
                csv_file.flush()

                while True:
                    if args.duration is not None:
                        if (time.monotonic() - start_monotonic) >= args.duration:
                            break

                    raw_bytes = ser.readline()
                    if not raw_bytes:
                        continue

                    decoded = raw_bytes.decode("utf-8", errors="replace")
                    kind, fields, text = classify_line(decoded)

                    if kind == "empty":
                        continue
                    if kind == "comment":
                        if not args.quiet_comments:
                            print(f"[ESP32] {text}")
                        continue
                    if kind == "header":
                        headers_seen += 1
                        if headers_seen > 1:
                            print("[LOGGER] Skipped duplicate CSV header (ESP32 reset detected).")
                        continue
                    if kind == "malformed":
                        malformed_skipped += 1
                        continue

                    assert fields is not None
                    host_ts = format_host_timestamp()
                    writer.writerow([host_ts] + fields)
                    csv_file.flush()
                    rows_saved += 1

                    # Concise live telemetry status line
                    print(
                        f"[{rows_saved:04d}] {host_ts} | "
                        f"T={fields[2]}C H={fields[4]}% Lux={fields[7]} "
                        f"Noise={fields[11]} | Score={fields[15]} ({fields[16]}) "
                        f"Warn={fields[17]}"
                    )

    except KeyboardInterrupt:
        print("\n[LOGGER] Capture stopped by user (Ctrl+C).")
    except serial_mod.SerialException as exc:
        print(f"Error: Serial communication failed: {exc}", file=sys.stderr)
        return 1

    elapsed = time.monotonic() - start_monotonic
    print("\n=== Serial Capture Summary ===")
    print(f"Rows saved       : {rows_saved}")
    print(f"Malformed skipped: {malformed_skipped}")
    print(f"Elapsed time     : {elapsed:.2f} s")
    print(f"Output CSV       : {output_path.resolve()}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
