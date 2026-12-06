#!/usr/bin/env python3
"""60 Hz fixed-refresh frame pacing & true scanout acceptance gate.

Enforces the permanent true-scanout invariant for 60 Hz Automatic sync live
frame generation (see AGENTS.md):
  1. DisplayLockedPacing active (`frames >= 100`, `anchored == True`)
  2. Zero true scanout drops (`trueDrops == 0`: counts BOTH `dP > dR` AND
     `(dP >= 2, dR >= 2)` repeat+drop pairs under 0.5 ms DXGI polling)
  3. Zero multi-refresh stalls (`multiRepeats (dR >= 3) == 0`)
  4. True scanout 1% low (10 s sliding p99) >= 55.0 fps

Submission FPS / submission 1% low are recorded and printed as informational
diagnostics only (they do not fail the gate; physical scanout is ground truth).

Modes:
  --mode real-60hz     Asserts the primary display is 60 Hz, runs
                       veyra_presentation_pacing_tests.exe in fullscreen
                       Automatic sync (VFG High 2X), and gates directly on
                       physical DXGI scanout.csv S/P records.
  --mode virtual-60hz  Sets VEYRA_TEST_VIRTUAL_REFRESH_HZ=60 so the gate can
                       run on high-Hz dev monitors (e.g. 240/320 Hz), projecting
                       P records onto the exact virtual 60 Hz grid logged by
                       PresentSink (`[display-lock] virtualGrid`).

Usage:
  py -3 -X utf8 scripts/acceptance/frame-pacing-60hz-gate.py ^
      --exe <path/to/veyra_presentation_pacing_tests.exe> ^
      --mode real-60hz --seconds 30 --warmup 4 --out <dir>
"""

from __future__ import annotations

import argparse
import ctypes
import json
import math
import os
import re
import shutil
import statistics
import subprocess
import sys
import time
from ctypes import wintypes
from pathlib import Path
from typing import Any


# ---------------------------------------------------------------------------
# Hard gate thresholds (mirrored in AGENTS.md permanent rule)
# ---------------------------------------------------------------------------
MIN_LOCK_FRAMES = 100
MAX_TRUE_DROPS = 0
MAX_MULTI_REPEATS = 0
MIN_SCANOUT_LOW1_FPS = 55.0
REAL_60HZ_MIN = 58.0
REAL_60HZ_MAX = 62.0
TAIL_TRIM_SECONDS = 0.5
SLIDING_WINDOW_SECONDS = 10.0
MIN_SLIDING_INTERVALS = 60

KV_RE = re.compile(r"([A-Za-z_][A-Za-z0-9_]*)=([^\s()]+)")
VIRTUAL_GRID_RE = re.compile(
    r"\[display-lock\]\s+virtualGrid\s+epoch=(-?\d+)\s+hz=([\d.]+)\s+phaseMs=([-\d.]+)\s+latchMs=([\d.]+)"
)


# ---------------------------------------------------------------------------
# Win32 primary display refresh rate query
# ---------------------------------------------------------------------------
def query_primary_refresh_hz() -> float | None:
    """Query current Win32 primary display refresh frequency (Hz)."""
    if sys.platform != "win32":
        return None
    try:
        class DEVMODEW(ctypes.Structure):
            _fields_ = [
                ("dmDeviceName", wintypes.WCHAR * 32),
                ("dmSpecVersion", wintypes.WORD),
                ("dmDriverVersion", wintypes.WORD),
                ("dmSize", wintypes.WORD),
                ("dmDriverExtra", wintypes.WORD),
                ("dmFields", wintypes.DWORD),
                ("dmPositionX", wintypes.LONG),
                ("dmPositionY", wintypes.LONG),
                ("dmDisplayOrientation", wintypes.DWORD),
                ("dmDisplayFixedOutput", wintypes.DWORD),
                ("dmColor", ctypes.c_short),
                ("dmDuplex", ctypes.c_short),
                ("dmYResolution", ctypes.c_short),
                ("dmTTOption", ctypes.c_short),
                ("dmCollate", ctypes.c_short),
                ("dmFormName", wintypes.WCHAR * 32),
                ("dmLogPixels", wintypes.WORD),
                ("dmBitsPerPel", wintypes.DWORD),
                ("dmPelsWidth", wintypes.DWORD),
                ("dmPelsHeight", wintypes.DWORD),
                ("dmDisplayFlags", wintypes.DWORD),
                ("dmDisplayFrequency", wintypes.DWORD),
                ("dmICMMethod", wintypes.DWORD),
                ("dmICMIntent", wintypes.DWORD),
                ("dmMediaType", wintypes.DWORD),
                ("dmDitherType", wintypes.DWORD),
                ("dmReserved1", wintypes.DWORD),
                ("dmReserved2", wintypes.DWORD),
                ("dmPanningWidth", wintypes.DWORD),
                ("dmPanningHeight", wintypes.DWORD),
            ]

        dm = DEVMODEW()
        dm.dmSize = ctypes.sizeof(DEVMODEW)
        ENUM_CURRENT_SETTINGS = 0xFFFFFFFF
        ok = ctypes.windll.user32.EnumDisplaySettingsW(None, ENUM_CURRENT_SETTINGS, ctypes.byref(dm))
        if ok and dm.dmDisplayFrequency > 0:
            return float(dm.dmDisplayFrequency)
    except Exception:
        return None
    return None


# ---------------------------------------------------------------------------
# Auto-generate a 4K 30.00 fps seamless motion clip via ffmpeg when --clip omitted
# ---------------------------------------------------------------------------
def find_ffmpeg(exe_path: Path | None) -> Path | None:
    found = shutil.which("ffmpeg")
    if found:
        return Path(found)
    candidates: list[Path] = []
    if exe_path is not None:
        candidates.append(exe_path.parent / "ffmpeg.exe")
    candidates.extend([
        Path(r"E:\Project\Veyra\deps\core\ffmpeg\bin\ffmpeg.exe"),
        Path(r"C:\veyra-deps\ffmpeg\bin\ffmpeg.exe"),
    ])
    for c in candidates:
        if c.is_file():
            return c
    return None


def generate_4k30_clip(out_dir: Path, seconds: int, exe_path: Path | None) -> Path:
    """Generate a seamless 3840x2160 30.00 fps continuous-motion MP4 clip."""
    ffmpeg = find_ffmpeg(exe_path)
    if ffmpeg is None:
        raise RuntimeError(
            "No --clip provided and `ffmpeg` was not found on PATH or standard deps locations."
        )
    clip_path = out_dir / "auto-4k30-seamless.mp4"
    duration = max(15, seconds + 15)
    # Render moving testsrc2 at 960x540 and scale to 3840x2160 with no B-frames
    # so generation is fast (~2-4 s) and software decoding has zero reorder jitter.
    cmd = [
        str(ffmpeg),
        "-y",
        "-hide_banner",
        "-loglevel",
        "error",
        "-f",
        "lavfi",
        "-i",
        f"testsrc2=size=960x540:rate=30:duration={duration}",
        "-vf",
        "scale=3840:2160:flags=fast_bilinear",
        "-r",
        "30",
        "-c:v",
        "libx264",
        "-preset",
        "ultrafast",
        "-tune",
        "zerolatency",
        "-crf",
        "24",
        "-g",
        "30",
        "-bf",
        "0",
        "-pix_fmt",
        "yuv420p",
        "-movflags",
        "+faststart",
        str(clip_path),
    ]
    res = subprocess.run(cmd, capture_output=True, text=True, timeout=120)
    if res.returncode != 0 or not clip_path.is_file():
        raise RuntimeError(f"ffmpeg failed (rc={res.returncode}): {res.stderr.strip()}")
    return clip_path


# ---------------------------------------------------------------------------
# Statistical helpers (matching Veyra FramePaceWindow semantics)
# ---------------------------------------------------------------------------
def percentile_p99(values: list[float]) -> float | None:
    """99th percentile matching FramePaceWindow: ceil(0.99 * N) - 1."""
    n = len(values)
    if n == 0:
        return None
    s = sorted(values)
    idx = max(0, min(n - 1, math.ceil(0.99 * n) - 1))
    return s[idx]


def percentile_q(values: list[float], q: float) -> float | None:
    n = len(values)
    if n == 0:
        return None
    s = sorted(values)
    idx = max(0, min(n - 1, int(q * (n - 1) + 0.5)))
    return s[idx]


def sliding_10s_low1_fps(
    timed_intervals: list[tuple[float, float]],
    window_sec: float = SLIDING_WINDOW_SECONDS,
) -> tuple[float | None, float | None]:
    """Compute (min_10s_window_low1_fps, full_window_low1_fps).

    `timed_intervals` is a list of `(timestamp_sec, interval_ms)`.
    If total span >= window_sec, slides a 10 s window in 0.5 s steps and takes
    the worst (lowest) 1% low FPS so transient mid-run stutter cannot hide in
    a longer run average.
    """
    if not timed_intervals:
        return None, None
    all_ms = [dt for _, dt in timed_intervals if dt > 0.0]
    p99_all = percentile_p99(all_ms)
    full_low1 = (1000.0 / p99_all) if (p99_all and p99_all > 0.0) else None

    t_start = timed_intervals[0][0]
    t_end = timed_intervals[-1][0]
    if t_end - t_start < window_sec:
        return full_low1, full_low1

    worst_low1: float | None = None
    t_cursor = t_start + window_sec
    lo = 0
    hi = 0
    n = len(timed_intervals)
    while t_cursor <= t_end + 1e-6:
        win_start = t_cursor - window_sec
        while hi < n and timed_intervals[hi][0] <= t_cursor:
            hi += 1
        while lo < hi and timed_intervals[lo][0] < win_start:
            lo += 1
        if hi - lo >= MIN_SLIDING_INTERVALS:
            chunk = [timed_intervals[k][1] for k in range(lo, hi) if timed_intervals[k][1] > 0.0]
            p99 = percentile_p99(chunk)
            if p99 and p99 > 0.0:
                fps = 1000.0 / p99
                if worst_low1 is None or fps < worst_low1:
                    worst_low1 = fps
        t_cursor += 0.5

    if worst_low1 is None:
        worst_low1 = full_low1
    return worst_low1, full_low1


# ---------------------------------------------------------------------------
# Log parsers
# ---------------------------------------------------------------------------
def _parse_scalar(val: str) -> Any:
    if val == "true":
        return True
    if val == "false":
        return False
    try:
        if "." in val or "e" in val.lower():
            return float(val)
        return int(val)
    except ValueError:
        return val


def parse_engine_log(log_path: Path) -> dict[str, Any]:
    """Parse [display-lock] and [display-latency] entries from engine.log."""
    result: dict[str, Any] = {
        "exists": log_path.is_file(),
        "virtualGrid": None,
        "displayLockSamples": 0,
        "displayLockLast": None,
        "displayLockMaxFrames": 0,
        "displayLockAnchoredEver": False,
        "displayLatencySamples": 0,
        "displayLatencyLast": None,
        "displayLatencyP50MedianMs": None,
        "displayLatencyP95MaxMs": None,
        "displayLatencyScanoutDropsMax": 0,
        "displayLatencyScanoutRepeatsMax": 0,
    }
    if not log_path.is_file():
        return result

    p50s: list[float] = []
    p95s: list[float] = []
    for line in log_path.read_text(encoding="utf-8", errors="replace").splitlines():
        if "[display-lock]" in line:
            vm = VIRTUAL_GRID_RE.search(line)
            if vm:
                result["virtualGrid"] = {
                    "epoch100ns": int(vm.group(1)),
                    "hz": float(vm.group(2)),
                    "phaseMs": float(vm.group(3)),
                    "latchMs": float(vm.group(4)),
                }
                continue
            tail = line.split("[display-lock]", 1)[1]
            kv = {k: _parse_scalar(v) for k, v in KV_RE.findall(tail)}
            if "frames" in kv:
                result["displayLockSamples"] += 1
                result["displayLockLast"] = kv
                frames = int(kv.get("frames", 0))
                if frames > result["displayLockMaxFrames"]:
                    result["displayLockMaxFrames"] = frames
                if kv.get("anchored") is True:
                    result["displayLockAnchoredEver"] = True
        elif "[display-latency]" in line:
            tail = line.split("[display-latency]", 1)[1]
            kv = {k: _parse_scalar(v) for k, v in KV_RE.findall(tail)}
            if kv:
                result["displayLatencySamples"] += 1
                result["displayLatencyLast"] = kv
                if isinstance(kv.get("presentToScanoutP50Ms"), (int, float)) and int(kv.get("samples", 0)) > 0:
                    p50s.append(float(kv["presentToScanoutP50Ms"]))
                if isinstance(kv.get("presentToScanoutP95Ms"), (int, float)) and int(kv.get("samples", 0)) > 0:
                    p95s.append(float(kv["presentToScanoutP95Ms"]))
                drops = int(kv.get("scanoutDrops", 0)) if isinstance(kv.get("scanoutDrops"), int) else 0
                reps = int(kv.get("scanoutRepeats", 0)) if isinstance(kv.get("scanoutRepeats"), int) else 0
                result["displayLatencyScanoutDropsMax"] = max(result["displayLatencyScanoutDropsMax"], drops)
                result["displayLatencyScanoutRepeatsMax"] = max(result["displayLatencyScanoutRepeatsMax"], reps)

    if p50s:
        result["displayLatencyP50MedianMs"] = round(statistics.median(p50s), 3)
    if p95s:
        result["displayLatencyP95MaxMs"] = round(max(p95s), 3)
    return result


def parse_scanout_csv(csv_path: Path) -> tuple[float, list[tuple[int, int, int]], list[tuple[int, int, int, int]]]:
    """Read scanout.csv -> (qpc_freq, P_rows, S_rows).

    P row: (presentId, qpcBefore, qpcAfter)
    S row: (presentCount, presentRefreshCount, syncRefreshCount, syncQpc)
    """
    qpc_freq = 10_000_000.0
    p_rows: list[tuple[int, int, int]] = []
    s_rows: list[tuple[int, int, int, int]] = []
    if not csv_path.is_file():
        return qpc_freq, p_rows, s_rows

    for raw in csv_path.read_text(encoding="utf-8", errors="replace").splitlines():
        line = raw.strip()
        if not line:
            continue
        if line.startswith("#"):
            m = re.search(r"qpcFrequency=(\d+)", line)
            if m:
                qpc_freq = float(m.group(1))
            continue
        cols = line.split(",")
        if cols[0] == "P" and len(cols) >= 4:
            p_rows.append((int(cols[1]), int(cols[2]), int(cols[3])))
        elif cols[0] == "S" and len(cols) >= 5:
            s_rows.append((int(cols[1]), int(cols[2]), int(cols[3]), int(cols[4])))
    return qpc_freq, p_rows, s_rows


def analyze_submit(
    p_rows: list[tuple[int, int, int]],
    qpc_freq: float,
    warmup_sec: float,
    tail_trim_sec: float = TAIL_TRIM_SECONDS,
) -> dict[str, Any]:
    """Analyze CPU Present() submission intervals from P rows."""
    if len(p_rows) < 5:
        return {"count": len(p_rows), "submitFps": 0.0, "submitLow1Fps": None}
    t0 = p_rows[0][1] / qpc_freq
    t_end = p_rows[-1][1] / qpc_freq
    lo_t = t0 + warmup_sec
    hi_t = max(lo_t, t_end - tail_trim_sec)

    kept = [r for r in p_rows if lo_t <= (r[1] / qpc_freq) <= hi_t]
    if len(kept) < 5:
        return {"count": len(kept), "submitFps": 0.0, "submitLow1Fps": None}

    intervals_ms: list[float] = []
    for a, b in zip(kept, kept[1:]):
        dt_ms = (b[1] - a[1]) * 1000.0 / qpc_freq
        if dt_ms > 0.0:
            intervals_ms.append(dt_ms)

    span_sec = (kept[-1][1] - kept[0][1]) / qpc_freq
    submit_fps = ((len(kept) - 1) / span_sec) if span_sec > 0.0 else 0.0
    p50_ms = percentile_q(intervals_ms, 0.50)
    p99_ms = percentile_p99(intervals_ms)
    low1_fps = (1000.0 / p99_ms) if (p99_ms and p99_ms > 0.0) else None

    return {
        "count": len(kept),
        "spanSeconds": round(span_sec, 3),
        "submitFps": round(submit_fps, 3),
        "intervalP50Ms": round(p50_ms, 3) if p50_ms is not None else None,
        "intervalP99Ms": round(p99_ms, 3) if p99_ms is not None else None,
        "intervalMaxMs": round(max(intervals_ms), 3) if intervals_ms else None,
        "submitLow1Fps": round(low1_fps, 3) if low1_fps is not None else None,
    }


def analyze_real_scanout(
    p_rows: list[tuple[int, int, int]],
    s_rows: list[tuple[int, int, int, int]],
    qpc_freq: float,
    warmup_sec: float,
    tail_trim_sec: float = TAIL_TRIM_SECONDS,
) -> dict[str, Any]:
    """Analyze true physical DXGI scanout from S rows (0.5 ms polling)."""
    if len(s_rows) < 5:
        return {
            "source": "physical-dxgi",
            "samples": len(s_rows),
            "measuredRefreshHz": 0.0,
            "trueDrops": -1,
            "directDrops": 0,
            "repeatDropPairs": 0,
            "singleRepeats": 0,
            "multiRepeats": -1,
            "scanoutFps": 0.0,
            "scanoutLow1Fps": None,
            "scanoutLow1FpsFull": None,
            "presentToScanoutP50Ms": None,
            "presentToScanoutP95Ms": None,
        }

    # Estimate physical refresh period from consecutive S rows with advancing SyncRefreshCount.
    period_steps = [
        (b[3] - a[3]) / (b[2] - a[2])
        for a, b in zip(s_rows, s_rows[1:])
        if b[2] > a[2] and b[3] > a[3]
    ]
    period_qpc = statistics.median(period_steps) if period_steps else 0.0
    period_ms = (period_qpc * 1000.0 / qpc_freq) if period_qpc > 0.0 else 0.0
    measured_hz = (qpc_freq / period_qpc) if period_qpc > 0.0 else 0.0

    # Date each S row to its actual PresentRefreshCount vblank.
    dated: list[tuple[float, int, int, int, int]] = []
    for pc, prc, src, sqpc in s_rows:
        if period_qpc > 0.0 and src >= prc and (src - prc) <= 16:
            scanout_qpc = sqpc - (src - prc) * period_qpc
        else:
            scanout_qpc = float(sqpc)
        dated.append((scanout_qpc / qpc_freq, pc, prc, src, sqpc))

    t0 = dated[0][0]
    t_end = dated[-1][0]
    lo_t = t0 + warmup_sec
    hi_t = max(lo_t, t_end - tail_trim_sec)
    kept = [d for d in dated if lo_t <= d[0] <= hi_t]

    if len(kept) < 5 or period_ms <= 0.0:
        return {
            "source": "physical-dxgi",
            "samples": len(kept),
            "measuredRefreshHz": round(measured_hz, 3),
            "trueDrops": -1,
            "directDrops": 0,
            "repeatDropPairs": 0,
            "singleRepeats": 0,
            "multiRepeats": -1,
            "scanoutFps": 0.0,
            "scanoutLow1Fps": None,
            "scanoutLow1FpsFull": None,
            "presentToScanoutP50Ms": None,
            "presentToScanoutP95Ms": None,
        }

    direct_drops = 0
    repeat_drop_pairs = 0
    true_drops = 0
    single_repeats = 0
    multi_repeats = 0
    timed_intervals: list[tuple[float, float]] = []

    for a, b in zip(kept, kept[1:]):
        dp = b[1] - a[1]
        dr = b[2] - a[2]
        if dp <= 0 or dr < 0:
            continue
        # Under 0.5 ms polling on 60 Hz (16.67 ms refresh), ScanoutLogger emits
        # an S row on every PresentCount change. Therefore:
        #   - dP > dR: mathematically impossible to show all dP frames -> direct drop.
        #   - dP >= 2 and dR >= 2: intermediate refresh(es) repeated the prior frame
        #     while >= 1 intermediate present was overwritten unseen -> repeat+drop pair.
        if dp > dr:
            direct_drops += dp - dr
        if dp >= 2 and dr >= 2:
            repeat_drop_pairs += dp - 1
            true_drops += dp - 1
        elif dp > dr:
            true_drops += dp - dr

        if dr == 2:
            single_repeats += 1
        elif dr >= 3:
            multi_repeats += 1

        if dr > 0:
            timed_intervals.append((b[0], dr * period_ms))

    span_sec = kept[-1][0] - kept[0][0]
    scanout_fps = ((len(kept) - 1) / span_sec) if span_sec > 0.0 else 0.0
    low1_10s, low1_full = sliding_10s_low1_fps(timed_intervals)

    # Match P -> S for Present-to-Scanout latency.
    p_by_id = {pid: qbefore for pid, qbefore, _ in p_rows}
    latencies_ms: list[float] = []
    for scan_t, pc, _, _, _ in kept:
        qbefore = p_by_id.get(pc)
        if qbefore is not None:
            lat_ms = (scan_t - (qbefore / qpc_freq)) * 1000.0
            if 0.0 <= lat_ms <= 250.0:
                latencies_ms.append(lat_ms)

    return {
        "source": "physical-dxgi",
        "samples": len(kept),
        "spanSeconds": round(span_sec, 3),
        "measuredRefreshHz": round(measured_hz, 3),
        "trueDrops": true_drops,
        "directDrops": direct_drops,
        "repeatDropPairs": repeat_drop_pairs,
        "singleRepeats": single_repeats,
        "multiRepeats": multi_repeats,
        "scanoutFps": round(scanout_fps, 3),
        "scanoutLow1Fps": round(low1_10s, 3) if low1_10s is not None else None,
        "scanoutLow1FpsFull": round(low1_full, 3) if low1_full is not None else None,
        "presentToScanoutP50Ms": round(percentile_q(latencies_ms, 0.50), 3) if latencies_ms else None,
        "presentToScanoutP95Ms": round(percentile_q(latencies_ms, 0.95), 3) if latencies_ms else None,
    }


def analyze_virtual_60hz_scanout(
    p_rows: list[tuple[int, int, int]],
    qpc_freq: float,
    virtual_grid: dict[str, Any] | None,
    warmup_sec: float,
    tail_trim_sec: float = TAIL_TRIM_SECONDS,
) -> dict[str, Any]:
    """Project P rows onto the exact PresentSink virtual 60 Hz refresh grid."""
    if not virtual_grid or len(p_rows) < 10:
        return {
            "source": "virtual-60hz-grid",
            "samples": len(p_rows),
            "measuredRefreshHz": 0.0,
            "trueDrops": -1,
            "directDrops": 0,
            "repeatDropPairs": 0,
            "singleRepeats": 0,
            "multiRepeats": -1,
            "scanoutFps": 0.0,
            "scanoutLow1Fps": None,
            "scanoutLow1FpsFull": None,
            "presentToScanoutP50Ms": None,
            "presentToScanoutP95Ms": None,
        }

    epoch_100ns = float(virtual_grid["epoch100ns"])
    hz = float(virtual_grid["hz"])
    latch_100ns = float(virtual_grid.get("latchMs", 0.5)) * 10_000.0
    period_100ns = 1e7 / hz
    period_ms = 1000.0 / hz
    # Match PresentSink/pace_project prepared flip completion (~0.25 ms after Present return).
    prepared_flip_100ns = 2500.0

    # Convert QPC ticks to 100 ns (same clock base as PresentSink virtualGrid epoch).
    scale = 1e7 / qpc_freq
    avail = [
        (pid, qbefore * scale, max(qafter * scale, qbefore * scale) + prepared_flip_100ns)
        for pid, qbefore, qafter in p_rows
    ]
    t0_100ns = avail[0][1]
    t_end_100ns = avail[-1][1]
    lo_100ns = t0_100ns + warmup_sec * 1e7
    hi_100ns = max(lo_100ns, t_end_100ns - tail_trim_sec * 1e7)

    # Simulate virtual fixed-refresh panel: each vblank scans out newest frame with flippable <= v - latch.
    k_start = math.ceil((avail[0][2] + period_100ns - epoch_100ns) / period_100ns)
    k = k_start
    idx = -1
    n = len(avail)
    shown_events: list[tuple[float, int, int, float]] = []  # (vblank_sec, present_idx, k, lat_ms)
    seen_indices: set[int] = set()
    last_idx = -1

    while True:
        v = epoch_100ns + k * period_100ns
        if v > t_end_100ns:
            break
        limit = v - latch_100ns
        while idx + 1 < n and avail[idx + 1][2] <= limit:
            idx += 1
        if idx >= 0 and idx != last_idx:
            seen_indices.add(idx)
            if lo_100ns <= v <= hi_100ns:
                lat_ms = (v - avail[idx][1]) / 1e4
                shown_events.append((v / 1e7, idx, k, lat_ms))
            last_idx = idx
        k += 1

    if len(shown_events) < 5:
        return {
            "source": "virtual-60hz-grid",
            "samples": len(shown_events),
            "measuredRefreshHz": round(hz, 3),
            "trueDrops": -1,
            "directDrops": 0,
            "repeatDropPairs": 0,
            "singleRepeats": 0,
            "multiRepeats": -1,
            "scanoutFps": 0.0,
            "scanoutLow1Fps": None,
            "scanoutLow1FpsFull": None,
            "presentToScanoutP50Ms": None,
            "presentToScanoutP95Ms": None,
        }

    # Count every post-warmup presented frame that was overwritten unseen on the virtual grid.
    first_shown_idx = shown_events[0][1]
    last_shown_idx = shown_events[-1][1]
    true_drops = sum(
        1
        for i in range(first_shown_idx, last_shown_idx + 1)
        if i not in seen_indices and lo_100ns <= avail[i][2] <= hi_100ns - 2.0 * period_100ns
    )

    single_repeats = 0
    multi_repeats = 0
    timed_intervals: list[tuple[float, float]] = []
    for a, b in zip(shown_events, shown_events[1:]):
        dr = b[2] - a[2]
        if dr == 2:
            single_repeats += 1
        elif dr >= 3:
            multi_repeats += 1
        if dr > 0:
            timed_intervals.append((b[0], dr * period_ms))

    span_sec = shown_events[-1][0] - shown_events[0][0]
    scanout_fps = ((len(shown_events) - 1) / span_sec) if span_sec > 0.0 else 0.0
    low1_10s, low1_full = sliding_10s_low1_fps(timed_intervals)
    latencies_ms = [e[3] for e in shown_events if 0.0 <= e[3] <= 250.0]

    return {
        "source": "virtual-60hz-grid",
        "samples": len(shown_events),
        "spanSeconds": round(span_sec, 3),
        "measuredRefreshHz": round(hz, 3),
        "trueDrops": true_drops,
        "directDrops": true_drops,
        "repeatDropPairs": 0,
        "singleRepeats": single_repeats,
        "multiRepeats": multi_repeats,
        "scanoutFps": round(scanout_fps, 3),
        "scanoutLow1Fps": round(low1_10s, 3) if low1_10s is not None else None,
        "scanoutLow1FpsFull": round(low1_full, 3) if low1_full is not None else None,
        "presentToScanoutP50Ms": round(percentile_q(latencies_ms, 0.50), 3) if latencies_ms else None,
        "presentToScanoutP95Ms": round(percentile_q(latencies_ms, 0.95), 3) if latencies_ms else None,
    }


# ---------------------------------------------------------------------------
# Gate evaluation & reporting
# ---------------------------------------------------------------------------
def evaluate_gate(
    mode: str,
    run_rc: int,
    primary_hz: float | None,
    engine_info: dict[str, Any],
    scanout_info: dict[str, Any],
    submit_info: dict[str, Any],
) -> tuple[bool, list[dict[str, Any]]]:
    checks: list[dict[str, Any]] = []

    def add(name: str, passed: bool, actual: Any, expected: str) -> None:
        checks.append({"name": name, "passed": bool(passed), "actual": actual, "expected": expected})

    add("runner_exit_code", run_rc == 0, run_rc, "== 0")

    if mode == "real-60hz":
        hz = scanout_info.get("measuredRefreshHz") or primary_hz or 0.0
        add(
            "display_refresh_60hz",
            REAL_60HZ_MIN <= float(hz) <= REAL_60HZ_MAX,
            round(float(hz), 3),
            f"[{REAL_60HZ_MIN:.1f}, {REAL_60HZ_MAX:.1f}] Hz",
        )
    else:
        vg = engine_info.get("virtualGrid")
        vg_hz = float(vg["hz"]) if vg else 0.0
        add(
            "virtual_grid_60hz",
            vg is not None and REAL_60HZ_MIN <= vg_hz <= REAL_60HZ_MAX,
            vg_hz,
            f"[{REAL_60HZ_MIN:.1f}, {REAL_60HZ_MAX:.1f}] Hz",
        )

    lock_frames = int(engine_info.get("displayLockMaxFrames", 0))
    lock_last = engine_info.get("displayLockLast") or {}
    lock_anchored = bool(lock_last.get("anchored") is True)
    add("display_lock_frames", lock_frames >= MIN_LOCK_FRAMES, lock_frames, f">= {MIN_LOCK_FRAMES}")
    add("display_lock_anchored", lock_anchored, lock_anchored, "== true")

    true_drops = int(scanout_info.get("trueDrops", -1))
    add("true_scanout_drops", true_drops == MAX_TRUE_DROPS, true_drops, f"== {MAX_TRUE_DROPS}")

    multi_repeats = int(scanout_info.get("multiRepeats", -1))
    add("multi_repeats_dr_ge_3", multi_repeats == MAX_MULTI_REPEATS, multi_repeats, f"== {MAX_MULTI_REPEATS}")

    scan_low1 = scanout_info.get("scanoutLow1Fps")
    add(
        "scanout_low1_fps_10s_p99",
        scan_low1 is not None and float(scan_low1) >= MIN_SCANOUT_LOW1_FPS,
        scan_low1,
        f">= {MIN_SCANOUT_LOW1_FPS:.1f} fps",
    )

    all_passed = all(c["passed"] for c in checks)
    return all_passed, checks


def print_summary_table(
    mode: str,
    out_dir: Path,
    all_passed: bool,
    checks: list[dict[str, Any]],
    engine_info: dict[str, Any],
    scanout_info: dict[str, Any],
    submit_info: dict[str, Any],
) -> None:
    print()
    print("=" * 78)
    print(f"Veyra 60 Hz Frame Pacing & True Scanout Gate  |  mode={mode}")
    print(f"Evidence dir : {out_dir}")
    print("=" * 78)
    print(f"{'Check':<28} {'Actual':<18} {'Requirement':<20} {'Status'}")
    print("-" * 78)
    for c in checks:
        status = "PASS" if c["passed"] else "FAIL"
        print(f"{c['name']:<28} {str(c['actual']):<18} {c['expected']:<20} {status}")
    print("-" * 78)
    print(
        f"Scanout : source={scanout_info.get('source')} hz={scanout_info.get('measuredRefreshHz')} "
        f"fps={scanout_info.get('scanoutFps')} low1_10s={scanout_info.get('scanoutLow1Fps')} "
        f"low1_full={scanout_info.get('scanoutLow1FpsFull')} "
        f"drops={scanout_info.get('trueDrops')} (dP>dR={scanout_info.get('directDrops')}, "
        f"rep+drop={scanout_info.get('repeatDropPairs')}) "
        f"singleRep={scanout_info.get('singleRepeats')} multiRep={scanout_info.get('multiRepeats')}"
    )
    print(
        f"Submit (diag): count={submit_info.get('count')} fps={submit_info.get('submitFps')} "
        f"p50={submit_info.get('intervalP50Ms')}ms p99={submit_info.get('intervalP99Ms')}ms "
        f"low1={submit_info.get('submitLow1Fps')} fps"
    )
    print(
        f"Latency : presentToScanout P50={scanout_info.get('presentToScanoutP50Ms')}ms "
        f"P95={scanout_info.get('presentToScanoutP95Ms')}ms | "
        f"log [display-latency] P50med={engine_info.get('displayLatencyP50MedianMs')}ms "
        f"P95max={engine_info.get('displayLatencyP95MaxMs')}ms"
    )
    lock_last = engine_info.get("displayLockLast")
    if lock_last:
        print(
            f"Lock    : frames={lock_last.get('frames')} anchored={lock_last.get('anchored')} "
            f"nearInt={lock_last.get('nearInt')} latchMs={lock_last.get('latchMs')} "
            f"allowanceMs={lock_last.get('allowanceMs')} meanAdvanceMs={lock_last.get('meanAdvanceMs')} "
            f"held={lock_last.get('held')} repeat={lock_last.get('repeat')} "
            f"behind={lock_last.get('behind')} tooLate={lock_last.get('tooLate')} "
            f"dropped={lock_last.get('dropped')} missed={lock_last.get('missed')}"
        )
    print("=" * 78)
    if all_passed:
        print("RESULT: PASS (all 60 Hz frame pacing & true scanout invariants satisfied)")
    else:
        failed_names = [f"{c['name']} (actual={c['actual']}, expected {c['expected']})" for c in checks if not c["passed"]]
        print("RESULT: FAIL -> " + "; ".join(failed_names))
    print("=" * 78)


# ---------------------------------------------------------------------------
# Main entrypoint
# ---------------------------------------------------------------------------
def parse_args(argv: list[str]) -> argparse.Namespace:
    p = argparse.ArgumentParser(
        description="Veyra 60 Hz fixed-refresh frame pacing & true scanout acceptance gate."
    )
    p.add_argument("--exe", type=Path, help="Path to veyra_presentation_pacing_tests.exe")
    p.add_argument(
        "--clip",
        type=Path,
        default=None,
        help="Path to 30 fps / 29.97 fps video clip (auto-generates 4K 30.00 fps clip via ffmpeg if omitted)",
    )
    p.add_argument(
        "--mode",
        choices=("real-60hz", "virtual-60hz"),
        default="real-60hz",
        help="real-60hz: assert physical 60 Hz panel; virtual-60hz: use VEYRA_TEST_VIRTUAL_REFRESH_HZ=60",
    )
    p.add_argument("--seconds", type=int, default=30, help="Run duration in seconds (default: 30)")
    p.add_argument("--warmup", type=float, default=4.0, help="Warmup seconds excluded from analysis (default: 4.0)")
    p.add_argument("--out", type=Path, default=None, help="Output directory for logs, scanout.csv, and gate-result.json")
    p.add_argument(
        "--content",
        choices=("auto", "transport", "60to30"),
        default="auto",
        help="VEYRA_TEST_PACING_CONTENT mode (default: auto)",
    )
    p.add_argument(
        "--virtual-phase-ms",
        type=float,
        default=0.0,
        help="VEYRA_TEST_VIRTUAL_REFRESH_PHASE_MS in virtual-60hz mode (default: 0.0)",
    )
    p.add_argument(
        "--analyze-only",
        action="store_true",
        help="Skip running --exe and re-evaluate existing scanout.csv + engine.log inside --out",
    )
    return p.parse_args(argv)


def main(argv: list[str] | None = None) -> int:
    args = parse_args(sys.argv[1:] if argv is None else argv)

    if args.seconds < 6 or args.seconds > 120:
        print(f"ERROR: --seconds must be in [6, 120] (got {args.seconds})", file=sys.stderr)
        return 2
    if args.warmup < 0.0 or args.warmup >= args.seconds - 2:
        print(f"ERROR: --warmup ({args.warmup}) must be in [0, seconds - 2)", file=sys.stderr)
        return 2

    out_dir = (
        args.out.resolve()
        if args.out is not None
        else Path.cwd() / f"frame-pacing-60hz-gate-{time.strftime('%Y%m%d-%H%M%S')}"
    )
    out_dir.mkdir(parents=True, exist_ok=True)

    primary_hz = query_primary_refresh_hz()
    run_rc = 0
    clip_path: Path | None = args.clip.resolve() if args.clip is not None else None

    if not args.analyze_only:
        if args.exe is None or not args.exe.is_file():
            print(f"ERROR: --exe must point to an existing veyra_presentation_pacing_tests.exe (got {args.exe})", file=sys.stderr)
            return 2
        exe_path = args.exe.resolve()

        if args.mode == "real-60hz":
            if primary_hz is None:
                print("ERROR: --mode real-60hz requires Windows primary display refresh query (got None).", file=sys.stderr)
                return 2
            if not (REAL_60HZ_MIN <= primary_hz <= REAL_60HZ_MAX):
                print(
                    f"ERROR: --mode real-60hz requires primary display at ~60 Hz, "
                    f"but current primary refresh is {primary_hz:.2f} Hz. "
                    f"Switch monitor to 60 Hz or re-run with --mode virtual-60hz.",
                    file=sys.stderr,
                )
                return 2

        if clip_path is None:
            print(f"[gate] No --clip given; generating seamless 4K 30.00 fps clip in {out_dir} ...")
            clip_path = generate_4k30_clip(out_dir, args.seconds, exe_path)
            print(f"[gate] Generated clip: {clip_path}")
        elif not clip_path.is_file():
            print(f"ERROR: --clip file not found: {clip_path}", file=sys.stderr)
            return 2

        tmp_dir = out_dir / "_tmp"
        profile_dir = tmp_dir / "profile"
        cuda_dir = tmp_dir / "cuda-cache"
        profile_dir.mkdir(parents=True, exist_ok=True)
        cuda_dir.mkdir(parents=True, exist_ok=True)

        scanout_csv = out_dir / "scanout.csv"
        if scanout_csv.exists():
            scanout_csv.unlink()

        env = {
            k: v
            for k, v in os.environ.items()
            if not k.upper().startswith(("VEYRA_", "QT_", "QSG_", "QML_"))
        }
        env.update(
            TEMP=str(tmp_dir),
            TMP=str(tmp_dir),
            CUDA_CACHE_PATH=str(cuda_dir),
            VEYRA_LOCAL_DATA_DIR=str(profile_dir),
            VEYRA_TEST_REPLAY_AS_CARD="1",
            VEYRA_TEST_PACING_SOFTWARE_DECODE="1",
            VEYRA_TEST_PACING_GPU_PRIORITY="high",
            VEYRA_TEST_PACING_FULLSCREEN="1",
            VEYRA_TEST_PACING_CONTENT=args.content,
            VEYRA_TEST_SCANOUT_LOG=str(scanout_csv),
        )
        if args.mode == "virtual-60hz":
            env["VEYRA_TEST_VIRTUAL_REFRESH_HZ"] = "60"
            env["VEYRA_TEST_VIRTUAL_REFRESH_PHASE_MS"] = f"{args.virtual_phase_ms:.3f}"

        # Args: media, evidence_dir, mode(-1=off), display(2=Automatic), multiplier(2), seconds, scenario
        cmd = [
            str(exe_path),
            str(clip_path),
            str(out_dir),
            "-1",
            "2",
            "2",
            str(args.seconds),
            "replay-vfg-high",
        ]
        (out_dir / "command.txt").write_text(
            " ".join(cmd)
            + "\n"
            + "\n".join(f"{k}={v}" for k, v in sorted(env.items()) if k.startswith("VEYRA_"))
            + f"\nprimaryRefreshHz={primary_hz}\n",
            encoding="utf-8",
        )

        print(f"[gate] Launching ({args.mode}, {args.seconds}s): {' '.join(cmd)}")
        timeout_sec = min(300, args.seconds + 90)
        t_start = time.monotonic()
        with (out_dir / "stdout.txt").open("wb") as out_f:
            try:
                proc = subprocess.run(
                    cmd,
                    cwd=exe_path.parent,
                    env=env,
                    stdout=out_f,
                    stderr=subprocess.STDOUT,
                    timeout=timeout_sec,
                )
                run_rc = proc.returncode
            except subprocess.TimeoutExpired:
                run_rc = 124
        elapsed = time.monotonic() - t_start
        print(f"[gate] Finished in {elapsed:.1f}s (rc={run_rc})")

    # Parse outputs
    engine_log = out_dir / "engine.log"
    scanout_csv = out_dir / "scanout.csv"
    engine_info = parse_engine_log(engine_log)
    qpc_freq, p_rows, s_rows = parse_scanout_csv(scanout_csv)
    submit_info = analyze_submit(p_rows, qpc_freq, args.warmup)
    if args.mode == "real-60hz":
        scanout_info = analyze_real_scanout(p_rows, s_rows, qpc_freq, args.warmup)
    else:
        scanout_info = analyze_virtual_60hz_scanout(
            p_rows, qpc_freq, engine_info.get("virtualGrid"), args.warmup
        )

    all_passed, checks = evaluate_gate(
        args.mode, run_rc, primary_hz, engine_info, scanout_info, submit_info
    )

    report = {
        "mode": args.mode,
        "passed": all_passed,
        "seconds": args.seconds,
        "warmupSeconds": args.warmup,
        "primaryRefreshHz": primary_hz,
        "clip": str(clip_path) if clip_path is not None else None,
        "thresholds": {
            "minLockFrames": MIN_LOCK_FRAMES,
            "maxTrueDrops": MAX_TRUE_DROPS,
            "maxMultiRepeats": MAX_MULTI_REPEATS,
            "minScanoutLow1Fps": MIN_SCANOUT_LOW1_FPS,
        },
        "checks": checks,
        "failures": [c for c in checks if not c["passed"]],
        "scanout": scanout_info,
        "submit": submit_info,
        "displayLock": engine_info,
        "evidence": {
            "dir": str(out_dir),
            "scanoutCsv": str(scanout_csv),
            "engineLog": str(engine_log),
            "stdout": str(out_dir / "stdout.txt"),
        },
    }
    result_path = out_dir / "gate-result.json"
    result_path.write_text(json.dumps(report, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")

    print_summary_table(args.mode, out_dir, all_passed, checks, engine_info, scanout_info, submit_info)
    print(f"Wrote: {result_path}")
    return 0 if all_passed else 1


if __name__ == "__main__":
    raise SystemExit(main())
