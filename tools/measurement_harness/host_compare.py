# SPDX-License-Identifier: GPL-3.0-only
"""Side-by-side host report for the upstream app and this fork.

PresentMon, nvidia-smi, per-process CPU, and an optional phone-camera count
are app-agnostic. The upstream app has no diagnostics exporter, so capture,
decode, enhance, and present_return are filled only from a fork latency run.

None of these numbers are a photodetector measurement. present_return is not
screen latency. MsUntilDisplayed is PresentMon's display-time estimate.
"""

from __future__ import annotations

import csv
import json
import time
from pathlib import Path

import latency

SCHEMA = "veyra-host-compare/1"
COLLECT_SCHEMA = "veyra-host-collect/1"
DEFAULT_DISPLAY = {"width": 2560, "height": 1440, "refresh_hz": 200}

PRESENTMON_FILE = "presentmon.csv"
GPU_FILE = "gpu.csv"
CPU_FILE = "cpu.csv"
PHONE_FILE = "photon-camera.csv"
MANIFEST_FILE = "collect-manifest.json"
LATENCY_FILE = "latency-run.json"

GPU_COLUMNS = (
    "unix_s",
    "utilization_gpu_percent",
    "utilization_memory_percent",
    "clock_sm_mhz",
    "clock_mem_mhz",
    "memory_used_mib",
    "memory_total_mib",
    "power_w",
    "temperature_c",
)
CPU_COLUMNS = ("unix_s", "pid", "process_name", "cpu_percent_of_one_core", "working_set_mib")
PHONE_COLUMNS = ("trial", "camera_fps", "frames_from_marker_to_panel")

FRAME_TIME = (
    "PresentMon MsBetweenPresents: milliseconds between this Present call and the previous one. "
    "This is the CPU-side present interval. It is not the panel refresh, not scanout, and not screen latency."
)
PRESENT_API = (
    "PresentMon MsInPresentAPI: time inside the Present call. "
    "It is not scanout and not screen latency."
)
UNTIL_DISPLAYED = (
    "PresentMon MsUntilDisplayed: milliseconds from the Present call until PresentMon's display time for that frame, "
    "when the column has a number. NA samples are omitted. "
    "This is an operating-system estimate of when the frame was displayed, not a photodetector reading, "
    "not a phone-camera count, and not Veyra present_return."
)
PRESENTMON_CLICK = (
    "PresentMon MsClickToPhotonLatency: from the earliest mouse click PresentMon associated with the frame "
    "until its display time. Empty when input tracking produced no number. "
    "This is not a phone slow-motion count and not a lab photodetector."
)
PHONE_CAMERA = (
    "Phone slow-motion count: frames_from_marker_to_panel / camera_fps * 1000, from the press to the "
    "first screen change. Counted by the in-app Slow-motion delay test (Settings > Compare with original, "
    "only trials the user kept) or by hand. The collector does not watch the video. "
    "On a 2560x1440 200 Hz panel one refresh is 5 ms, which this count is not required to match. "
    "One camera frame of quantization applies. "
    "This is not PresentMon MsUntilDisplayed and not Veyra present_return."
)
GPU_UTIL = (
    "nvidia-smi utilization.gpu for the whole adapter, about one sample a second, while only one of the two apps was running. "
    "It is not a D3D12 stage time and not per-process GPU time. The collector does not set clocks."
)
GPU_SM_CLOCK = (
    "nvidia-smi clocks.sm in MHz at the sample. Query only. Not a stage time."
)
GPU_MEM_CLOCK = (
    "nvidia-smi clocks.mem in MHz at the sample. Query only. Not a stage time."
)
GPU_MEMORY = (
    "nvidia-smi memory.used in MiB for the whole adapter. Not process-private VRAM and not a stage time."
)
GPU_POWER = (
    "nvidia-smi power.draw in watts for the whole adapter at the sample. Query only. Not a stage time."
)
GPU_TEMPERATURE = (
    "nvidia-smi temperature.gpu in degrees Celsius at the sample. Query only. Not a stage time."
)
CPU_PERCENT = (
    "Percent of one logical core from the process processor-time delta over the sample wall time. "
    "100 means one core was busy for that sample. It can exceed 100. "
    "It is not the telemetry.csv cpu_veyra counter."
)
WORKING_SET = (
    "Process working set in MiB (bytes / 1048576) at the CPU sample. Not GPU VRAM."
)
PRESENT_MODE = (
    "PresentMon PresentMode counts. This says how the frame was handed to the desktop, "
    "not how many milliseconds it took and not whether a photon left the panel."
)
ORIGINAL_STAGES_REASON = (
    "The upstream Veyra build has no diagnostics exporter. "
    "Capture, decode, enhance, and present_return are not reconstructed from PresentMon."
)
FORK_STAGES_MISSING = (
    "No fork latency-run.json was provided. Export one with export-run from a fork trace. "
    "The upstream app cannot produce these stages."
)
DISPLAY_MEANING = (
    "Declared panel for this comparison. refresh_interval_ms is 1000/refresh_hz. "
    "The tool did not query Windows for the monitor, and this interval is not a measured frame time."
)

METRIC_ORDER = (
    "presentmon_frame_time_ms",
    "presentmon_present_api_ms",
    "presentmon_until_displayed_ms",
    "presentmon_click_to_photon_ms",
    "phone_camera_click_to_photon_ms",
    "gpu_utilization_percent",
    "gpu_sm_clock_mhz",
    "gpu_mem_clock_mhz",
    "gpu_memory_used_mib",
    "gpu_power_w",
    "gpu_temperature_c",
    "process_cpu_percent_of_one_core",
    "process_working_set_mib",
)
METRIC_UNITS = {
    "presentmon_frame_time_ms": "ms",
    "presentmon_present_api_ms": "ms",
    "presentmon_until_displayed_ms": "ms",
    "presentmon_click_to_photon_ms": "ms",
    "phone_camera_click_to_photon_ms": "ms",
    "gpu_utilization_percent": "percent",
    "gpu_sm_clock_mhz": "MHz",
    "gpu_mem_clock_mhz": "MHz",
    "gpu_memory_used_mib": "MiB",
    "gpu_power_w": "W",
    "gpu_temperature_c": "C",
    "process_cpu_percent_of_one_core": "percent_of_one_core",
    "process_working_set_mib": "MiB",
}
METRIC_DEFINITIONS = {
    "presentmon_frame_time_ms": FRAME_TIME,
    "presentmon_present_api_ms": PRESENT_API,
    "presentmon_until_displayed_ms": UNTIL_DISPLAYED,
    "presentmon_click_to_photon_ms": PRESENTMON_CLICK,
    "phone_camera_click_to_photon_ms": PHONE_CAMERA,
    "gpu_utilization_percent": GPU_UTIL,
    "gpu_sm_clock_mhz": GPU_SM_CLOCK,
    "gpu_mem_clock_mhz": GPU_MEM_CLOCK,
    "gpu_memory_used_mib": GPU_MEMORY,
    "gpu_power_w": GPU_POWER,
    "gpu_temperature_c": GPU_TEMPERATURE,
    "process_cpu_percent_of_one_core": CPU_PERCENT,
    "process_working_set_mib": WORKING_SET,
}

PRESENTMON_ALIASES = {
    "frame_time_ms": ("msbetweenpresents",),
    "present_api_ms": ("msinpresentapi", "msinpresent"),
    "until_displayed_ms": ("msuntildisplayed",),
    "click_to_photon_ms": ("msclicktophotonlatency", "clicktophotonlatency"),
    "present_mode": ("presentmode",),
    "dropped": ("dropped",),
}
HOST_NOTES = (
    latency.PRESENT_RETURN_CAVEAT,
    "MsUntilDisplayed and MsClickToPhotonLatency are PresentMon estimates of a display time. "
    "They are not a phone camera and not a photodetector.",
    PHONE_CAMERA,
    "GPU samples are the whole adapter. Run one of the two apps at a time.",
    "Delta is fork minus original. A smaller fork number is only a smaller number in the two input folders. "
    "It is not a hardware pass, and these tests do not supply a measured latency.",
    ORIGINAL_STAGES_REASON,
)


def display_block(width, height, refresh_hz):
    if width < 1 or height < 1 or refresh_hz <= 0:
        raise ValueError("display width, height, and refresh must be positive")
    return {
        "width": int(width),
        "height": int(height),
        "refresh_hz": refresh_hz,
        "refresh_interval_ms": round(1000.0 / float(refresh_hz), 6),
        "detected": False,
        "meaning": DISPLAY_MEANING,
    }


def _headers(fieldnames):
    return {name.casefold(): name for name in (fieldnames or [])}


def _column(header_map, aliases):
    for alias in aliases:
        if alias in header_map:
            return header_map[alias]
    return None


def _number(text):
    if text is None:
        return None
    raw = str(text).strip()
    if not raw or raw.casefold() in {"na", "n/a", "nan"}:
        return None
    try:
        value = float(raw)
    except ValueError:
        return None
    if value < 0 or value != value or value in (float("inf"), float("-inf")):
        return None
    return value


def read_rows(path):
    with Path(path).open(encoding="utf-8-sig", newline="") as handle:
        reader = csv.DictReader(handle)
        if not reader.fieldnames:
            raise ValueError(f"{path} has no CSV header")
        return reader.fieldnames, list(reader)


def parse_presentmon(path):
    fieldnames, rows = read_rows(path)
    header_map = _headers(fieldnames)
    resolved = {key: _column(header_map, aliases) for key, aliases in PRESENTMON_ALIASES.items()}
    series = {key: [] for key in ("frame_time_ms", "present_api_ms", "until_displayed_ms", "click_to_photon_ms")}
    modes = {}
    dropped = 0
    dropped_known = resolved["dropped"] is not None
    for row in rows:
        for key in series:
            column = resolved[key]
            if column is None:
                continue
            value = _number(row.get(column))
            if value is not None:
                series[key].append(value)
        if resolved["present_mode"]:
            mode = (row.get(resolved["present_mode"]) or "").strip() or "(blank)"
            modes[mode] = modes.get(mode, 0) + 1
        if dropped_known:
            flag = (row.get(resolved["dropped"]) or "").strip().casefold()
            if flag in {"1", "true", "yes"}:
                dropped += 1
    return {
        "rows": len(rows),
        "columns_present": {key: resolved[key] is not None for key in resolved},
        "series": series,
        "present_mode": modes,
        "dropped_presents": dropped if dropped_known else None,
    }


def numeric_column(path, column):
    if not Path(path).is_file():
        return []
    fieldnames, rows = read_rows(path)
    header_map = _headers(fieldnames)
    actual = header_map.get(column.casefold())
    if actual is None:
        return []
    values = []
    for row in rows:
        value = _number(row.get(actual))
        if value is not None:
            values.append(value)
    return values


def parse_phone_camera(path):
    fieldnames, rows = read_rows(path)
    header_map = _headers(fieldnames)
    fps_column = header_map.get("camera_fps")
    frames_column = header_map.get("frames_from_marker_to_panel")
    if fps_column is None or frames_column is None:
        raise ValueError(f"{path} must have camera_fps and frames_from_marker_to_panel columns")
    values = []
    for row in rows:
        fps = _number(row.get(fps_column))
        frames = _number(row.get(frames_column))
        if fps is None or frames is None or fps <= 0:
            continue
        values.append(frames / fps * 1000.0)
    return values


def _side(values, missing_reason):
    distribution = latency.stable_distribution(values)
    return {
        "available": distribution["samples"] > 0,
        "samples": distribution["samples"],
        "min": distribution["min"],
        "mean": distribution["mean"],
        "p50": distribution["p50"],
        "p95": distribution["p95"],
        "p99": distribution["p99"],
        "max": distribution["max"],
        "timing_window_p95": distribution["timing_window_p95"],
        "reason": None if distribution["samples"] else missing_reason,
    }


def _pair(original_values, fork_values, missing_reason):
    original = _side(original_values, missing_reason)
    fork = _side(fork_values, missing_reason)
    comparable = original["available"] and fork["available"]
    delta = latency._delta(
        {"mean": original["mean"], "p50": original["p50"], "p95": original["p95"], "p99": original["p99"]},
        {"mean": fork["mean"], "p50": fork["p50"], "p95": fork["p95"], "p99": fork["p99"]},
    ) if comparable else latency._null_delta()
    return {
        "comparable": comparable,
        "reason": None if comparable else "One side has no samples.",
        "delta_definition": "fork minus original, in this metric's unit",
        "original": original,
        "fork": fork,
        "delta": delta,
    }


def _load_manifest(directory):
    path = Path(directory) / MANIFEST_FILE
    if not path.is_file():
        return None
    payload = json.loads(path.read_text(encoding="utf-8-sig"))
    if payload.get("schema") != COLLECT_SCHEMA:
        return None
    exe = payload.get("exe_name") or payload.get("exe_path")
    return {
        "app": payload.get("app"),
        "exe_name": Path(str(exe)).name if exe else None,
        "seconds_requested": payload.get("seconds_requested"),
        "display": payload.get("display"),
        "changed_driver_settings": payload.get("changed_driver_settings", False),
        "presentmon": payload.get("presentmon_started", False),
        "notes": payload.get("notes") or [],
    }


def _presentmon_series(directory):
    path = Path(directory) / PRESENTMON_FILE
    if not path.is_file():
        empty = {key: [] for key in ("frame_time_ms", "present_api_ms", "until_displayed_ms", "click_to_photon_ms")}
        return empty, {}, None, "presentmon.csv is missing."
    parsed = parse_presentmon(path)
    reason = None
    if parsed["rows"] == 0:
        reason = "presentmon.csv has a header and no rows."
    return parsed["series"], parsed["present_mode"], parsed["dropped_presents"], reason


def _gpu_series(directory):
    path = Path(directory) / GPU_FILE
    mapping = {
        "gpu_utilization_percent": "utilization_gpu_percent",
        "gpu_sm_clock_mhz": "clock_sm_mhz",
        "gpu_mem_clock_mhz": "clock_mem_mhz",
        "gpu_memory_used_mib": "memory_used_mib",
        "gpu_power_w": "power_w",
        "gpu_temperature_c": "temperature_c",
    }
    if not path.is_file():
        return {key: [] for key in mapping}, "gpu.csv is missing."
    return {key: numeric_column(path, column) for key, column in mapping.items()}, None


def _cpu_series(directory):
    path = Path(directory) / CPU_FILE
    if not path.is_file():
        return [], [], "cpu.csv is missing."
    return (
        numeric_column(path, "cpu_percent_of_one_core"),
        numeric_column(path, "working_set_mib"),
        None,
    )


def _phone_series(directory):
    path = Path(directory) / PHONE_FILE
    if not path.is_file():
        return [], "photon-camera.csv is missing. The phone count is optional."
    values = parse_phone_camera(path)
    if not values:
        return [], "photon-camera.csv has no countable trials."
    return values, None


def _fork_stages(path):
    if path is None:
        return {
            "available": False,
            "reason": FORK_STAGES_MISSING,
            "label": None,
            "schema": None,
            "stages_ms": None,
        }
    report = latency.load_run(path)
    return {
        "available": True,
        "reason": None,
        "label": report.get("label"),
        "schema": latency.SCHEMA_RUN,
        "stages_ms": {key: report["stages_ms"][key] for key in latency.STAGE_ORDER},
    }


def _app_block(directory, role):
    manifest = _load_manifest(directory)
    present, modes, dropped, present_reason = _presentmon_series(directory)
    gpu, gpu_reason = _gpu_series(directory)
    cpu, working_set, cpu_reason = _cpu_series(directory)
    phone, phone_reason = _phone_series(directory)
    return {
        "role": role,
        "directory_name": Path(directory).name,
        "exe_name": None if manifest is None else manifest.get("exe_name"),
        "seconds_requested": None if manifest is None else manifest.get("seconds_requested"),
        "changed_driver_settings": False if manifest is None else bool(manifest.get("changed_driver_settings")),
        "collect_notes": [] if manifest is None else list(manifest.get("notes") or []),
        "series": {
            "presentmon_frame_time_ms": present["frame_time_ms"],
            "presentmon_present_api_ms": present["present_api_ms"],
            "presentmon_until_displayed_ms": present["until_displayed_ms"],
            "presentmon_click_to_photon_ms": present["click_to_photon_ms"],
            "phone_camera_click_to_photon_ms": phone,
            **gpu,
            "process_cpu_percent_of_one_core": cpu,
            "process_working_set_mib": working_set,
        },
        "present_mode": modes,
        "dropped_presents": dropped,
        "missing": {
            "presentmon": present_reason,
            "gpu": gpu_reason,
            "cpu": cpu_reason,
            "phone_camera": phone_reason,
        },
    }


def build_host_compare(original_dir, fork_dir, fork_latency, width, height, refresh_hz):
    original_dir = Path(original_dir)
    fork_dir = Path(fork_dir)
    if not original_dir.is_dir():
        raise ValueError(f"original collection is not a directory: {original_dir}")
    if not fork_dir.is_dir():
        raise ValueError(f"fork collection is not a directory: {fork_dir}")
    if fork_latency is None:
        candidate = fork_dir / LATENCY_FILE
        fork_latency = candidate if candidate.is_file() else None
    original = _app_block(original_dir, "upstream")
    fork = _app_block(fork_dir, "fork")
    metrics = {}
    for key in METRIC_ORDER:
        reason = "No samples in this collection."
        metrics[key] = {
            "unit": METRIC_UNITS[key],
            "definition": METRIC_DEFINITIONS[key],
            **_pair(original["series"][key], fork["series"][key], reason),
        }
    notes = list(HOST_NOTES)
    if (original_dir / LATENCY_FILE).is_file():
        notes.append(
            "A latency-run.json in the original folder was ignored. "
            "Per-stage numbers are read only from the fork export."
        )
    return {
        "schema": SCHEMA,
        "generated_unix_s": time.time(),
        "display": display_block(width, height, refresh_hz),
        "changed_driver_settings": False,
        "delta_definition": "fork minus original, in the metric's unit",
        "metric_order": list(METRIC_ORDER),
        "metrics": metrics,
        "present_mode": {
            "definition": PRESENT_MODE,
            "original": original["present_mode"],
            "fork": fork["present_mode"],
        },
        "dropped_presents": {
            "definition": "PresentMon rows flagged Dropped. Not a latency and not a full count of frames the panel skipped.",
            "original": original["dropped_presents"],
            "fork": fork["dropped_presents"],
        },
        "apps": {
            "original": {key: value for key, value in original.items() if key != "series"},
            "fork": {key: value for key, value in fork.items() if key != "series"},
        },
        "original_stages_ms": {"available": False, "reason": ORIGINAL_STAGES_REASON, "stages_ms": None},
        "fork_stages_ms": _fork_stages(fork_latency),
        "limits": [dict(item) for item in latency.LIMITS],
        "notes": notes,
    }


def render_host_markdown(report):
    display = report["display"]
    lines = [
        "# Veyra host compare",
        "",
        f"schema: {report['schema']}",
        (
            f"display: {display['width']}x{display['height']} @ {display['refresh_hz']} Hz "
            f"(declared, not detected). One refresh is {latency._fmt(display['refresh_interval_ms'])} ms. "
            "That interval is not a measured frame time."
        ),
        "",
        latency.PRESENT_RETURN_CAVEAT,
        "",
        "Delta is fork minus original. n/a means that side has no samples.",
        "",
    ]
    for key in METRIC_ORDER:
        metric = report["metrics"][key]
        lines.append(f"## {key}")
        lines.append("")
        lines.append(f"unit: {metric['unit']}")
        lines.append("")
        lines.append(metric["definition"])
        lines.append("")
        lines.append("| side | samples | mean | p50 | p95 | p99 |")
        lines.append("| --- | ---: | ---: | ---: | ---: | ---: |")
        for side in ("original", "fork"):
            block = metric[side]
            lines.append(
                f"| {side} | {latency._fmt(block['samples'])} | {latency._fmt(block['mean'])} | "
                f"{latency._fmt(block['p50'])} | {latency._fmt(block['p95'])} | {latency._fmt(block['p99'])} |"
            )
        delta = metric["delta"]
        lines.append(
            f"| delta | n/a | {latency._fmt(delta['mean'])} | {latency._fmt(delta['p50'])} | "
            f"{latency._fmt(delta['p95'])} | {latency._fmt(delta['p99'])} |"
        )
        lines.append("")
    lines.append("## present_mode")
    lines.append("")
    lines.append(PRESENT_MODE)
    lines.append("")
    lines.append("| mode | original | fork |")
    lines.append("| --- | ---: | ---: |")
    modes = sorted(set(report["present_mode"]["original"]) | set(report["present_mode"]["fork"]))
    for mode in modes:
        lines.append(
            f"| {mode} | {report['present_mode']['original'].get(mode, 0)} | "
            f"{report['present_mode']['fork'].get(mode, 0)} |"
        )
    if not modes:
        lines.append("| n/a | 0 | 0 |")
    lines.append("")
    lines.append("## fork stages")
    lines.append("")
    lines.append(ORIGINAL_STAGES_REASON)
    lines.append("")
    fork_stages = report["fork_stages_ms"]
    if not fork_stages["available"]:
        lines.append(fork_stages["reason"])
        lines.append("")
    else:
        lines.extend(latency._quantile_table(
            (key, fork_stages["stages_ms"][key]) for key in latency.STAGE_ORDER
        ))
        lines.append("")
    for note in report["notes"]:
        lines.append(f"- {note}")
    lines.append("")
    quality = report.get("image_quality")
    if quality:
        lines.extend(_image_quality_lines(quality))
    return "\n".join(lines)


def _image_quality_lines(quality):
    """The picture-quality section, from image-quality/image-quality.json."""
    similarity = quality.get("similarity", {})

    def show(value, digits):
        return "identical" if value is None else f"{value:.{digits}f}"

    lines = [
        "## image_quality",
        "",
        quality.get("method", ""),
        "",
        f"- compared size: {quality.get('compared_size')}, aligned: {quality.get('aligned')}, shift: {quality.get('shift')}",
        f"- SSIM (luma): {show(similarity.get('ssim_y'), 4)}",
        f"- PSNR (luma): {show(similarity.get('psnr_y'), 2)} dB",
        f"- changed pixels: {similarity.get('changed_percent', 0):.2f}%",
        "",
        "| metric | unit | original | fork | delta | verdict |",
        "| --- | --- | ---: | ---: | ---: | --- |",
    ]
    for row in quality.get("metrics", []):
        verdict = {-1: "better", 1: "worse"}.get(row.get("verdict"), "same")
        lines.append(f"| {row.get('key')} | {row.get('unit')} | {row.get('original', 0):.3f} | {row.get('fork', 0):.3f} | "
                     f"{row.get('delta', 0):.3f} | {verdict} |")
    lines.append("")
    for note in quality.get("notes", []):
        lines.append(f"- {note}")
    lines.append("")
    return lines


def write_host_compare(work_dir, report):
    json_path = latency.write_json(Path(work_dir) / "host-compare.json", report)
    markdown = Path(work_dir) / "host-compare.md"
    temporary = markdown.with_suffix(".md.tmp")
    temporary.write_text(render_host_markdown(report), encoding="utf-8")
    temporary.replace(markdown)
    return json_path, markdown
