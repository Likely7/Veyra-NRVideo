# SPDX-License-Identifier: GPL-3.0-only
"""Measurement contracts shared with the Windows product.

Stage names and the two GPU aggregates follow
include/veyra/diagnostics/FrameMetrics.h (graphExecutionSpanMs) and
include/veyra/diagnostics/EnhancementProcessingTime.h (enhancementProcessingMs).
Image error follows scripts/acceptance/sr-visual-metrics.py on coded BT.709 luma.
Nothing here talks to a driver, a capture device, or a user config file.
"""

from __future__ import annotations

import csv
import hashlib
import math
import os
import re
import shutil
import time
from collections import defaultdict
from pathlib import Path

import numpy as np

# EngineController.cpp gpuTraceStageNames. Order is the numeric `detail` id
# written today. static_assert ties that array to GpuStage::Count.
GPU_STAGES = (
    "Color", "Sr", "Flow", "Nr", "Residual", "Fg1", "Fg2", "Fg3", "Fg4", "Fg5", "Fg6", "Fg7",
    "FgBatch", "VideoDenoise", "Blit", "VideoHdr", "NrLayer0", "NrLayer1", "NrLayer2", "NrLayer3",
    "ColorNode0", "ColorNode1", "ColorNode2", "ColorNode3", "ColorNode4", "ColorNode5",
    "AaNode0", "AaNode1", "BeautyNode0", "BeautyNode1", "BeautyNode2", "BeautyNode3",
    "BeautyNode4", "BeautyNode5", "BeautyDetect", "HudMask", "HudRepair", "HudMotion",
    "HudCompose1", "HudCompose2", "HudCompose3", "HudCompose4", "HudCompose5", "HudCompose6",
    "HudCompose7",
)
# EnhancementProcessingTime.h: Color is the gate, not a summed interval.
# Nested NR layers are included; overlapping ticks are merged once.
ENHANCEMENT_STAGES = (
    "Flow", "Sr", "Nr", "NrLayer0", "NrLayer1", "NrLayer2", "NrLayer3", "Residual", "FgBatch",
    "AaNode0", "AaNode1", "BeautyNode0", "BeautyNode1", "BeautyNode2", "BeautyNode3",
    "BeautyNode4", "BeautyNode5", "BeautyDetect", "HudMask", "HudRepair", "HudMotion",
    "HudCompose1", "HudCompose2", "HudCompose3", "HudCompose4", "HudCompose5", "HudCompose6",
    "HudCompose7",
)
GRAPH_ENVELOPE_STAGES = GPU_STAGES[: GPU_STAGES.index("Blit")]

BT709_LUMA = np.array([0.2126, 0.7152, 0.0722], dtype=np.float64)
# (0.01*255)^2 and (0.03*255)^2, same constants as sr-visual-metrics.py.
SSIM_C1 = 6.5025
SSIM_C2 = 58.5225

LOG_TAGS = ("player-timing", "frame-rate", "display-latency", "display-stats", "gpu-stage-stall")
LOG_TAG_RE = re.compile(r"\[(" + "|".join(LOG_TAGS) + r")\]\s*(.*)")
KV_RE = re.compile(r"(\w+)=([^\s]+)")

# player-timing prints these names. The notes say what the engine stored.
PLAYER_TIMING_NOTES = {
    "decodeP95Ms": "TimingWindow P95 of decode CPU time. Empty window in the app returns 0; this parser drops negative sentinels.",
    "graphSubmitP95Ms": "TimingWindow P95 of graph submit wall time.",
    "gpuReadyP95Ms": "TimingWindow P95 of the CPU wait until the frame was observed ready. Observation can be later than GPU completion.",
    "presentP95Ms": "TimingWindow P95 of the application Present path. This is not scanout and not eye latency.",
    "gpuColorP95Ms": "TimingWindow P95 of the Color GPU timestamp.",
    "gpuSrP95Ms": "TimingWindow P95 of the Sr GPU timestamp.",
    "gpuFlowP95Ms": "TimingWindow P95 of the Flow GPU timestamp, including that stage's GPU-side dependency wait.",
    "gpuNrP95Ms": "TimingWindow P95 of the shared Nr slot. That slot keeps the last NR layer, not the sum of layers.",
    "gpuResidualP95Ms": "TimingWindow P95 of Residual.",
    "gpuFgBatchP95Ms": "TimingWindow P95 of FgBatch. Individual Fg1..Fg7 stays in the trace, not in this field.",
    "gpuBlitP95Ms": "TimingWindow P95 of Blit. Blit is outside enhancementProcessingMs and outside the graph envelope.",
    "slotWaitMs": "Slot-wait figure printed on the player-timing line.",
    "enhancementProcessingMs": "Mean of enhancementProcessingMs for the dashboard window. -1 in the log means the mean was missing.",
    "entryAbsP95Ms": "P95 absolute media-clock deviation at Present entry. The engine comment calls this media-clock deviation, not scanout latency.",
    "returnAbsP95Ms": "P95 absolute media-clock deviation at Present return. Same caveat as entryAbsP95Ms.",
    "vramMiB": "Process video-memory usage in MiB reported by the device context.",
    "budgetMiB": "Video-memory budget in MiB reported beside vramMiB.",
}
FRAME_RATE_NOTES = {
    "gpuCompletedFps": "Completed graph frames per second over the log's 1000 ms window. The line says this is not scanout FPS.",
    "presentSubmitFps": "Application submit rate. Not a panel refresh rate.",
    "capture60To30": "Count of capture frames the 60-to-30 policy removed in that window.",
}
DISPLAY_LATENCY_NOTES = {
    "presentToScanoutP50Ms": "DXGI frame-statistics median from Present to the vblank that showed it. VSync and Automatic DXGI only. Not a photon measurement.",
    "presentToScanoutP95Ms": "DXGI frame-statistics P95 of the same Present-to-vblank interval.",
    "presentToScanoutMaxMs": "DXGI frame-statistics max of the same interval.",
    "samples": "Sample count behind that display-latency line.",
    "replacedAtLeast": "Lower bound of frames DXGI reported as replaced. Not a full drop count.",
    "refreshHz": "Reported display refresh. Not the application's submit rate.",
}

TELEMETRY_COLUMNS = (
    "cpu_total", "cpu_veyra", "gpu_busy_max", "gpu_3d_total", "gpu_compute_total",
    "gpu_veyra_max", "gpu_veyra_3d", "gpu_veyra_compute", "gpu_others_max",
    "nv_util", "nv_mem_util", "nv_clock_mhz", "nv_power_w", "nv_temp_c",
    "submit_fps", "low1_fps", "capture_fps", "late_ms", "late_p95_ms",
    "sched_wait_p95_ms", "process_cpu_p95_ms", "present_cpu_p95_ms", "ui_gap_ms",
    "gpu_veyra_dedicated_mib",
)

BLOCKED_PARTS = {
    "appdata", "program files", "program files (x86)", "veyravirtualcamera",
}
TEMP_ROOTS = {Path("/tmp"), Path("/var/tmp"), Path("/private/tmp")}
SYSTEM_ROOTS = (
    Path("/etc"), Path("/usr"), Path("/bin"), Path("/lib"), Path("/lib64"),
    Path("/proc"), Path("/sys"), Path("/dev"), Path("/boot"), Path("/opt"),
)


class IsolatedPathError(ValueError):
    """The requested directory is not a private measurement directory."""


def timing_window_p95(values):
    """Rank P95 used by veyra::engine::TimingWindow.

    Index is ``(n - 1) * 95 / 100`` on the sorted finite, non-negative samples.
    The live window also expires by age and caps at 1200 samples; a caller who
    passes a list is measuring that list only. An empty list is unmeasured
    (None). The live method returns 0 when it is empty, which is not a duration.
    """
    data = sorted(value for value in values if isinstance(value, (int, float)) and math.isfinite(value) and value >= 0)
    if not data:
        return None
    return float(data[(len(data) - 1) * 95 // 100])


def linear_distribution(values):
    """Same linear quantiles as tools/frame_analyzer/veyra_frame_analyzer.py."""
    data = sorted(value for value in values if isinstance(value, (int, float)) and math.isfinite(value))
    if not data:
        return {"samples": 0}

    def quantile(fraction):
        index = fraction * (len(data) - 1)
        lower, upper = math.floor(index), math.ceil(index)
        return data[lower] + (data[upper] - data[lower]) * (index - lower)

    mean = sum(data) / len(data)
    return {
        "samples": len(data),
        "min": round(data[0], 6),
        "mean": round(mean, 6),
        "p50": round(quantile(0.5), 6),
        "p95": round(quantile(0.95), 6),
        "p99": round(quantile(0.99), 6),
        "max": round(data[-1], 6),
        "timing_window_p95": None if any(value < 0 for value in data) else round(timing_window_p95(data), 6),
    }


def _sample_invalid(sample):
    ms = sample.get("milliseconds")
    return (sample.get("state") != "Measured" or ms is None or not isinstance(ms, (int, float))
            or not math.isfinite(ms) or ms < 0 or not sample.get("frequency")
            or sample.get("end", 0) < sample.get("begin", 0))


def enhancement_processing_ms(samples):
    """Merge enhancement intervals the way EnhancementProcessingTime.h does.

    ``samples`` maps a stage name to state/milliseconds/begin/end/frequency.
    Missing stages are NotExecuted. Returns None when the aggregate is undefined,
    and 0.0 when Color was measured and every enhancement stage was off.
    """
    color = samples.get("Color")
    if not color or color.get("state") != "Measured":
        return None
    intervals = []
    frequency = 0
    for stage in ENHANCEMENT_STAGES:
        sample = samples.get(stage)
        if sample is None or sample.get("state") == "NotExecuted":
            continue
        if _sample_invalid(sample):
            return None
        if frequency and frequency != sample["frequency"]:
            return None
        frequency = sample["frequency"]
        intervals.append((int(sample["begin"]), int(sample["end"])))
    if not intervals:
        return 0.0
    intervals.sort()
    begin, end = intervals[0]
    ticks = 0
    for next_begin, next_end in intervals[1:]:
        if next_begin <= end:
            end = max(end, next_end)
        else:
            ticks += end - begin
            begin, end = next_begin, next_end
    ticks += end - begin
    return ticks * 1000.0 / float(frequency)


def graph_execution_span_ms(samples):
    """Envelope of measured stages before Blit, one direct-queue clock.

    Later enum values (Blit, VideoHdr, NR layers, color nodes, HUD) are outside
    this envelope even when their ticks extend past it. A frequency mismatch or
    an inverted measured interval makes the envelope undefined.
    """
    begin = None
    end = 0
    frequency = 0
    for stage in GRAPH_ENVELOPE_STAGES:
        sample = samples.get(stage)
        if not sample or sample.get("state") != "Measured":
            continue
        if (not sample.get("frequency") or sample.get("end", 0) < sample.get("begin", 0)
                or (frequency and frequency != sample["frequency"])):
            return None
        frequency = sample["frequency"]
        begin = sample["begin"] if begin is None else min(begin, sample["begin"])
        end = max(end, sample["end"])
    if not frequency or begin is None or end < begin:
        return None
    return (end - begin) * 1000.0 / float(frequency)


def stage_records_from_events(events):
    """Group trace Gpu rows that already carry the current stage name."""
    grouped = defaultdict(dict)
    for event in events:
        kind = event.get("event")
        if kind not in ("Gpu", "GpuUnavailable"):
            continue
        stage = event.get("stage")
        if not stage:
            continue
        key = tuple(event.get(name, 0) for name in ("session", "epoch", "revision", "source"))
        grouped[key][stage] = {
            "state": "Unavailable" if kind == "GpuUnavailable" else "Measured",
            "milliseconds": event.get("ms"),
            "begin": event.get("gpuBegin", 0),
            "end": event.get("gpuEnd", 0),
            "frequency": event.get("gpuFrequency", 0),
        }
    per_stage = defaultdict(list)
    enhancements, envelopes = [], []
    for samples in grouped.values():
        for stage, sample in samples.items():
            ms = sample.get("milliseconds")
            if sample["state"] == "Measured" and isinstance(ms, (int, float)) and math.isfinite(ms) and ms >= 0:
                per_stage[stage].append(float(ms))
        enhancement = enhancement_processing_ms(samples)
        envelope = graph_execution_span_ms(samples)
        if enhancement is not None:
            enhancements.append(enhancement)
        if envelope is not None:
            envelopes.append(envelope)
    return per_stage, enhancements, envelopes


def read_ppm(path):
    """Read a binary P6 PPM with maxval 255 into a uint8 HxWx3 array."""
    data = Path(path).read_bytes()
    if not data.startswith(b"P6"):
        raise ValueError(f"{path} is not a binary P6 PPM")
    index = 2
    tokens = []
    length = len(data)
    while len(tokens) < 3:
        while index < length and data[index] in b" \t\r\n":
            index += 1
        if index >= length:
            raise ValueError(f"{path} has a truncated PPM header")
        if data[index] == ord("#"):
            while index < length and data[index] not in b"\r\n":
                index += 1
            continue
        start = index
        while index < length and data[index] not in b" \t\r\n":
            index += 1
        tokens.append(data[start:index])
    try:
        width, height, maxval = (int(token) for token in tokens)
    except ValueError as error:
        raise ValueError(f"{path} has a non-numeric PPM header") from error
    if width < 1 or height < 1 or width > 16384 or height > 16384:
        raise ValueError(f"{path} has an unsupported PPM extent {width}x{height}")
    if maxval != 255:
        raise ValueError(f"{path} maxval is {maxval}; only 255 is accepted")
    if index >= length or data[index] not in b" \t\r\n":
        raise ValueError(f"{path} is missing the PPM header terminator")
    index += 1
    expected = width * height * 3
    payload = data[index:]
    if len(payload) != expected:
        raise ValueError(f"{path} has {len(payload)} pixels bytes; expected {expected}")
    return np.frombuffer(payload, dtype=np.uint8).reshape(height, width, 3).copy()


def write_ppm(path, image):
    image = np.asarray(image)
    if image.dtype != np.uint8 or image.ndim != 3 or image.shape[2] != 3:
        raise ValueError("PPM writer expects uint8 HxWx3")
    height, width = image.shape[:2]
    header = f"P6\n{width} {height}\n255\n".encode("ascii")
    Path(path).write_bytes(header + np.ascontiguousarray(image).tobytes())


def read_image(path):
    path = Path(path)
    suffix = path.suffix.lower()
    if suffix == ".ppm":
        return read_ppm(path)
    if suffix == ".png":
        try:
            from PIL import Image
        except ImportError as error:
            raise ValueError(
                "PNG needs Pillow. This host can read binary P6 PPM (maxval 255); convert the pair before measuring."
            ) from error
        rgb = Image.open(path).convert("RGB")
        return np.asarray(rgb, dtype=np.uint8)
    raise ValueError(f"unsupported image {path.name}; use binary P6 PPM")


def _psnr(mse):
    if mse == 0:
        return None
    return 10.0 * math.log10((255.0 * 255.0) / mse)


def image_quality(reference, candidate):
    """Reconstruction error of one pair. Not a subjective quality score.

    ``psnr_y`` is None when the luma MSE is zero (identical luma). ``psnr_y_capped_100``
    is the number sr-visual-metrics.py prints in that case.
    """
    reference = np.asarray(reference)
    candidate = np.asarray(candidate)
    if reference.shape != candidate.shape or reference.ndim != 3 or reference.shape[2] != 3:
        raise ValueError(f"image extent mismatch: {reference.shape} vs {candidate.shape}")
    if reference.dtype != np.uint8 or candidate.dtype != np.uint8:
        raise ValueError("image quality expects uint8 RGB")
    difference = reference.astype(np.int16) - candidate.astype(np.int16)
    abs_diff = np.abs(difference)
    mse_rgb = float(np.mean(np.square(difference, dtype=np.float64)))
    luma_ref = reference.astype(np.float64) @ BT709_LUMA
    luma_cand = candidate.astype(np.float64) @ BT709_LUMA
    mse_y = float(np.mean(np.square(luma_ref - luma_cand)))
    height, width = luma_ref.shape
    if height >= 2 and width >= 2:
        gradient = (float(np.mean(np.abs(np.diff(luma_ref, axis=0) - np.diff(luma_cand, axis=0))))
                    + float(np.mean(np.abs(np.diff(luma_ref, axis=1) - np.diff(luma_cand, axis=1))))) / 2.0
    else:
        gradient = None
    ssim = None
    if height >= 8 and width >= 8:
        block_h, block_w = height // 8 * 8, width // 8 * 8
        ref_blocks = luma_ref[:block_h, :block_w].reshape(block_h // 8, 8, block_w // 8, 8).transpose(0, 2, 1, 3)
        cand_blocks = luma_cand[:block_h, :block_w].reshape(block_h // 8, 8, block_w // 8, 8).transpose(0, 2, 1, 3)
        mean_ref = ref_blocks.mean(axis=(2, 3))
        mean_cand = cand_blocks.mean(axis=(2, 3))
        var_ref = np.mean(np.square(ref_blocks - mean_ref[:, :, None, None]), axis=(2, 3))
        var_cand = np.mean(np.square(cand_blocks - mean_cand[:, :, None, None]), axis=(2, 3))
        cov = np.mean((ref_blocks - mean_ref[:, :, None, None]) * (cand_blocks - mean_cand[:, :, None, None]), axis=(2, 3))
        ssim_map = ((2 * mean_ref * mean_cand + SSIM_C1) * (2 * cov + SSIM_C2)) / (
            (mean_ref ** 2 + mean_cand ** 2 + SSIM_C1) * (var_ref + var_cand + SSIM_C2))
        ssim = float(ssim_map.mean())
    psnr_y = _psnr(mse_y)
    return {
        "width": int(width),
        "height": int(height),
        "identical_rgb": bool(np.array_equal(reference, candidate)),
        "changed_pixels": int(np.count_nonzero(np.any(difference != 0, axis=2))),
        "max_channel_diff": int(abs_diff.max()),
        "mae_rgb": float(abs_diff.mean()),
        "mse_rgb": mse_rgb,
        "psnr_rgb": _psnr(mse_rgb),
        "mse_y": mse_y,
        "psnr_y": psnr_y,
        "psnr_y_capped_100": 100.0 if mse_y == 0 else psnr_y,
        "mae_y": float(np.mean(np.abs(luma_ref - luma_cand))),
        "ssim8x8": ssim,
        "gradient_mae_y": gradient,
        "method": (
            "BT.709 coded luma; non-overlapping 8x8 population SSIM (not Gaussian SSIM); "
            "full-frame RGB8 MSE. Reconstruction error against the supplied reference, "
            "not a subjective quality percentage and not a product pass/fail."
        ),
    }


def file_sha256(path):
    digest = hashlib.sha256()
    with Path(path).open("rb") as handle:
        for chunk in iter(lambda: handle.read(1 << 20), b""):
            digest.update(chunk)
    return digest.hexdigest()


def compare_images(reference_path, candidate_path):
    reference = read_image(reference_path)
    candidate = read_image(candidate_path)
    report = image_quality(reference, candidate)
    report["reference"] = {"name": Path(reference_path).name, "sha256": file_sha256(reference_path)}
    report["candidate"] = {"name": Path(candidate_path).name, "sha256": file_sha256(candidate_path)}
    return report


def _proc_times(pid):
    text = Path(f"/proc/{pid}/stat").read_text(encoding="utf-8")
    rest = text.rsplit(")", 1)[1].split()
    return int(rest[11]), int(rest[12])


def _rss_kib(pid):
    for line in Path(f"/proc/{pid}/status").read_text(encoding="utf-8").splitlines():
        if line.startswith("VmRSS:"):
            return int(line.split()[1])
    return None


def _machine_cpu():
    parts = Path("/proc/stat").read_text(encoding="utf-8").splitlines()[0].split()[1:]
    numbers = [int(part) for part in parts[:8]]
    idle = numbers[3] + numbers[4]
    return sum(numbers), idle


def _burn(seconds):
    deadline = time.perf_counter() + seconds
    acc = 0
    while time.perf_counter() < deadline:
        acc += 1
    return acc


def sample_cpu(pid=None, seconds=0.2, burn=False):
    """One /proc sample of a process and of the machine.

    ``process_cpu_percent_of_one_core`` is 100 when that process occupied one
    logical core for the whole sample. It can exceed 100. It is not Veyra's
    ``cpu_veyra`` counter and it is not a GPU engine.
    """
    if not Path("/proc/stat").is_file():
        return {
            "measurable": False,
            "meter": None,
            "changed_driver_settings": False,
            "reason": "This host has no /proc/stat. Windows product CPU is the telemetry.csv cpu_total/cpu_veyra pair from the PDH sampler.",
        }
    pid = os.getpid() if pid is None else int(pid)
    if not Path(f"/proc/{pid}/stat").is_file():
        return {
            "measurable": False,
            "meter": "linux-proc",
            "pid": pid,
            "changed_driver_settings": False,
            "reason": f"/proc/{pid}/stat is not readable",
        }
    ticks = os.sysconf("SC_CLK_TCK")
    before_proc = _proc_times(pid)
    before_total, before_idle = _machine_cpu()
    rss_before = _rss_kib(pid)
    started = time.perf_counter()
    if burn and pid == os.getpid():
        _burn(seconds)
    else:
        time.sleep(seconds)
    elapsed = time.perf_counter() - started
    after_proc = _proc_times(pid)
    after_total, after_idle = _machine_cpu()
    proc_delta = (after_proc[0] + after_proc[1]) - (before_proc[0] + before_proc[1])
    total_delta = after_total - before_total
    idle_delta = after_idle - before_idle
    process_percent = None
    machine_percent = None
    if elapsed > 0 and ticks > 0 and proc_delta >= 0:
        process_percent = round(proc_delta / (elapsed * ticks) * 100.0, 3)
    if total_delta > 0 and idle_delta >= 0:
        machine_percent = round((total_delta - idle_delta) / total_delta * 100.0, 3)
    return {
        "measurable": True,
        "meter": "linux-proc",
        "pid": pid,
        "sample_seconds": round(elapsed, 6),
        "clock_ticks_per_second": int(ticks),
        "process_cpu_ticks": int(proc_delta),
        "process_cpu_percent_of_one_core": process_percent,
        "machine_cpu_percent": machine_percent,
        "machine_cpu_definition": "100 * (1 - (idle+iowait) / (user+nice+system+idle+iowait+irq+softirq+steal))",
        "rss_kib": _rss_kib(pid),
        "rss_kib_before": rss_before,
        "logical_cpus": os.cpu_count(),
        "synthetic_burn": bool(burn and pid == os.getpid()),
        "changed_driver_settings": False,
        "notes": [
            "100 process percent means one logical core was busy for the whole sample.",
            "A burn sample measures this Python process on purpose. It is not the Veyra engine.",
            "Short samples are quantized to the kernel tick (typically 10 ms).",
        ],
    }


def _numeric_or_none(text):
    try:
        value = float(text)
    except (TypeError, ValueError):
        return None
    return value if math.isfinite(value) else None


def parse_nvidia_smi_csv(text):
    rows = []
    for line in text.splitlines():
        parts = [part.strip() for part in line.split(",")]
        if len(parts) != 5:
            continue
        name, util, mem_util, used, total = parts
        rows.append({
            "name": name,
            "utilization_gpu_percent": _numeric_or_none(util),
            "utilization_memory_percent": _numeric_or_none(mem_util),
            "memory_used_mib": _numeric_or_none(used),
            "memory_total_mib": _numeric_or_none(total),
        })
    return rows


def probe_gpu():
    """Read-only GPU presence check. Never sets clocks, persistence, or power."""
    smi = shutil.which("nvidia-smi")
    dri = Path("/dev/dri")
    drm = Path("/sys/class/drm")
    base = {"changed_driver_settings": False, "d3d12_timestamps_measured": False}
    if smi:
        import subprocess
        command = [
            smi, "--query-gpu=name,utilization.gpu,utilization.memory,memory.used,memory.total",
            "--format=csv,noheader,nounits",
        ]
        try:
            completed = subprocess.run(command, check=False, capture_output=True, text=True, timeout=5)
        except (OSError, subprocess.TimeoutExpired) as error:
            return {**base, "measurable": False, "source": "nvidia-smi",
                    "reason": f"nvidia-smi query failed: {error}"}
        if completed.returncode != 0:
            detail = (completed.stderr or completed.stdout or "").strip()[:400]
            return {**base, "measurable": False, "source": "nvidia-smi",
                    "reason": f"nvidia-smi exited {completed.returncode}: {detail}"}
        devices = parse_nvidia_smi_csv(completed.stdout)
        if not devices:
            return {**base, "measurable": False, "source": "nvidia-smi",
                    "reason": "nvidia-smi returned no parseable GPU rows"}
        return {**base, "measurable": True, "source": "nvidia-smi", "devices": devices,
                "notes": ["Query-only. This is adapter utilization, not a D3D12 stage timestamp and not Veyra's PDH engine counter."]}
    if dri.exists() or drm.exists():
        return {**base, "measurable": False, "source": "drm-node",
                "reason": "A DRM node exists. This harness does not turn that into engine utilization. On Windows, pass telemetry.csv from the product sampler."}
    return {**base, "measurable": False, "source": None,
            "reason": "No nvidia-smi, /dev/dri, or /sys/class/drm. GPU utilization, VRAM, clocks, and D3D12 timestamps cannot be sampled on this host."}


def assert_work_dir(path, repo_root):
    """Require a dedicated absolute directory outside the source tree and system dirs."""
    raw = Path(path)
    if not raw.is_absolute():
        raise IsolatedPathError("work-dir must be an absolute path")
    resolved = raw.resolve()
    repo = Path(repo_root).resolve()
    if resolved == repo or repo in resolved.parents:
        raise IsolatedPathError("work-dir must be outside the source tree")
    home = Path.home().resolve()
    if resolved == home or resolved == Path(resolved.anchor):
        raise IsolatedPathError("work-dir must not be the home directory or the filesystem root")
    if resolved in TEMP_ROOTS:
        raise IsolatedPathError("work-dir must be a dedicated subdirectory, not the temp root")
    for root in SYSTEM_ROOTS:
        if resolved == root or root in resolved.parents:
            raise IsolatedPathError(f"work-dir is under {root}")
    folded = {part.casefold() for part in resolved.parts}
    if folded & BLOCKED_PARTS:
        raise IsolatedPathError("work-dir looks like a user config or an installed component path")
    return resolved


def _keep_number(text):
    value = _numeric_or_none(text)
    if value is None or value < 0:
        return None
    return value


def parse_log(path):
    """Pull known engine lines out of a Veyra log. Does not treat them as new samples."""
    grouped = {tag: [] for tag in LOG_TAGS}
    stall = 0
    for line in Path(path).read_text(encoding="utf-8-sig", errors="replace").splitlines():
        match = LOG_TAG_RE.search(line)
        if not match:
            continue
        tag, body = match.group(1), match.group(2)
        if tag == "gpu-stage-stall":
            stall += 1
        fields = {}
        for key, raw in KV_RE.findall(body):
            number = _keep_number(raw)
            if number is not None:
                fields[key] = number
            elif raw in ("true", "false"):
                fields[key] = raw == "true"
        if fields:
            grouped[tag].append(fields)
    def pack(tag, notes):
        rows = grouped[tag]
        keys = sorted({key for row in rows for key, value in row.items() if isinstance(value, (int, float))})
        return {
            "lines": len(rows),
            "fields": {key: linear_distribution([row[key] for row in rows if key in row]) for key in keys},
            "field_notes": {key: notes[key] for key in keys if key in notes},
        }
    return {
        "player_timing": pack("player-timing", PLAYER_TIMING_NOTES),
        "frame_rate": pack("frame-rate", FRAME_RATE_NOTES),
        "display_latency": pack("display-latency", DISPLAY_LATENCY_NOTES),
        "display_stats_lines": len(grouped["display-stats"]),
        "gpu_stage_stall_lines": stall,
        "notes": [
            "A player-timing line is already a window aggregate. The distribution here is across log lines, not across frames.",
            "display-latency is DXGI Present-to-vblank when a Windows log is supplied. It is not eye latency.",
        ],
    }


def parse_telemetry(path):
    """Summarize a Windows performance-diagnostics telemetry.csv. Read-only."""
    with Path(path).open(encoding="utf-8-sig", newline="") as handle:
        reader = csv.DictReader(handle)
        rows = list(reader)
        columns = reader.fieldnames or []
    present = [name for name in TELEMETRY_COLUMNS if name in columns]
    summary = {}
    for name in present:
        values = []
        for row in rows:
            value = _keep_number(row.get(name, ""))
            if value is not None:
                values.append(value)
        summary[name] = linear_distribution(values)
    return {
        "rows": len(rows),
        "columns_present": present,
        "fields": summary,
        "notes": [
            "cpu_total and cpu_veyra are the Windows sampler's system and Veyra process percents.",
            "gpu_* and nv_* come from PDH GPU Engine counters and NVML on Windows. They are not D3D12 stage times.",
            "submit_fps and low1_fps are software rates from that sampler, not scanout FPS.",
        ],
    }


def static_limits():
    """Facts about this harness, independent of the host."""
    return [
        {
            "metric": "d3d12_stage_timestamps",
            "status": "parsed_only",
            "meaning": "Gpu begin/end ticks are read from a private veyra-frame-trace if you pass one. This process never creates a D3D12 queue.",
        },
        {
            "metric": "photon_or_hdmi_latency",
            "status": "not_measured",
            "meaning": "No photodetector, capture card, or panel probe. ingress_to_present_return stops at Present return. display-latency, when a log supplies it, stops at the DXGI vblank.",
        },
        {
            "metric": "model_image_quality",
            "status": "not_measured",
            "meaning": "NR, SR, FG, and XeSS are not executed. Image numbers compare two images the caller supplies.",
        },
        {
            "metric": "driver_or_user_config",
            "status": "not_modified",
            "meaning": "No clock, persistence, power, capture-format, or settings write. changed_driver_settings is false.",
        },
    ]
