# SPDX-License-Identifier: GPL-3.0-only
"""Per-stage latency export and a side-by-side compare of two exports.

The machine-readable files are ``latency-run.json`` (schema
``veyra-latency-run/1``) and ``latency-compare.json`` (schema
``veyra-latency-compare/1``). ``report.json`` from ``measure`` is a different
schema and this module does not write it.

present_return is the host-clock interval that ends when the application
Present call returns. It is not scanout and it is not screen latency.
"""

from __future__ import annotations

import csv
import json
import math
import re
import shutil
import time
import zipfile
from pathlib import Path

import metrics
import veyra_frame_analyzer as frames

SCHEMA_RUN = "veyra-latency-run/1"
SCHEMA_COMPARE = "veyra-latency-compare/1"
STAGE_ORDER = ("capture", "decode", "enhance", "present_return")
ACCOMPANYING_ORDER = ("present_call", "capture_callback_copy")
DIST_KEYS = ("samples", "min", "mean", "p50", "p95", "p99", "max", "timing_window_p95")
DELTA_KEYS = ("mean", "p50", "p95", "p99")
GPU_WINDOW_FIELDS = (
    "gpuColorP95Ms",
    "gpuSrP95Ms",
    "gpuFlowP95Ms",
    "gpuNrP95Ms",
    "gpuResidualP95Ms",
    "gpuFgBatchP95Ms",
    "gpuBlitP95Ms",
)
LOG_TAGS = ("capture-timing", "capture-callback", "capture-decode", "player-timing")
LOG_TAG_RE = re.compile(r"\[(" + "|".join(LOG_TAGS) + r")\]\s*(.*)")
TRACE_NAMES = ("trace.csv", "frames.csv", "trace.csv.partial")
LOG_NAMES = ("veyra-log.txt", "engine.log", "veyra.log", "veyra-log-head.txt")
TELEMETRY_NAMES = ("telemetry.csv",)
ZIP_MEMBERS = {
    "raw/trace.csv",
    "raw/trace.csv.partial",
    "raw/veyra-log.txt",
    "raw/telemetry.csv",
    "trace.csv",
    "frames.csv",
    "veyra-log.txt",
    "engine.log",
    "telemetry.csv",
}
MAX_ZIP_BYTES = 512 * 1024 * 1024

PRESENT_RETURN_CAVEAT = (
    "present_return stops when the application Present call returns. "
    "It is not scanout, not a DXGI vblank, and not screen or photon latency."
)
NOT_ADDITIVE = (
    "capture, decode, enhance, and present_return are not slices of one interval. "
    "Do not add them. enhance is merged GPU time; the others use the host clock."
)
HARDWARE_LIMIT = (
    "This file only reduces the files you passed in. "
    "It does not sample a capture card, a panel, HDMI, or a photon."
)

CAPTURE_TRACE = (
    "Host-clock time from the CaptureCard arrival stamp to the engine process stamp, "
    "on steady accepted source frames that are not holds. "
    "This is the software wait after the arrival the trace recorded. "
    "It is not the capture card's internal queue, not HDMI, and not screen latency."
)
DECODE_TRACE = (
    "Wall milliseconds on Cpu events named Decode for steady accepted source frames that are not holds. "
    "This is the span the engine records as Decode, from source intake until process start. "
    "It is not a separate codec benchmark."
)
ENHANCE_TRACE = (
    "Merged GPU ticks of the enhancement stage list, one value per steady accepted source frame that is not a hold. "
    "Nested NR layers count once. Color must be Measured or that frame is omitted. "
    "0 means Color was measured and every enhancement stage was off. "
    "Blit, VideoHdr, and gaps inside the graph envelope stay out of this number."
)
PRESENT_RETURN_TRACE = (
    "Host-clock time from the arrival stamp on a real submitted Present to Present return. "
    "Steady frames only. Generated frames are omitted. "
    + PRESENT_RETURN_CAVEAT
)
PRESENT_CALL_TRACE = (
    "Host-clock time inside the application Present call, from presentBeginHost to presentEndHost, "
    "on real steady submits. This is the call itself, not the path from capture arrival. "
    "It is not scanout, not a DXGI vblank, and not screen or photon latency."
)
CAPTURE_READ_AGE = (
    "capture-timing readAgeMs is the published age of the capture frame at read, one number per log line. "
    "Quantiles describe those lines, not every callback. "
    "This is not the capture card's internal latency, not HDMI, and not screen latency."
)
DECODE_WINDOW_P95 = (
    "player-timing decodeP95Ms is already the engine TimingWindow P95 of the Decode wall sample. "
    "Frame mean, P50, and P99 are omitted. printed_window is the spread of those printed P95 lines."
)
DECODE_RUNNING_AVERAGE = (
    "capture-decode decodeMs is a running average printed by the capture decoder, not a per-frame sample. "
    "Frame quantiles are omitted."
)
ENHANCE_WINDOW_MEAN = (
    "player-timing enhancementProcessingMs is the dashboard window mean, already an average. "
    "Frame P50, P95, and P99 are omitted. Summing gpu*P95Ms is not this number."
)
PRESENT_RETURN_WINDOW_P95 = (
    "capture-timing callbackToPresentReturnP95Ms is already the engine TimingWindow P95 of "
    "callback-to-Present-return. That live-scheduler window includes generated presents. "
    "Frame mean, P50, and P99 are omitted. "
    + PRESENT_RETURN_CAVEAT
)
PRESENT_CALL_CAPTURE_P95 = (
    "capture-timing presentCpuP95Ms is already the engine TimingWindow P95 of the Present call. "
    "Frame mean, P50, and P99 are omitted. "
    "It is not scanout, not a DXGI vblank, and not screen or photon latency."
)
PRESENT_CALL_PLAYER_P95 = (
    "player-timing presentP95Ms is already the engine TimingWindow P95 of the Present call. "
    "Frame mean, P50, and P99 are omitted. "
    "It is not scanout, not a DXGI vblank, and not screen or photon latency."
)
CALLBACK_COPY = (
    "capture-callback entryToCopiedMs is the callback copy cost printed by the capture source. "
    "It is not the capture stage, not display latency, and not screen latency."
)
GPU_WINDOW_P95 = (
    "Printed TimingWindow P95 for that GPU stage, one number per log line. "
    "It is not the merged enhance number. Blit is outside enhance."
)

RUN_NOTES = (
    PRESENT_RETURN_CAVEAT,
    NOT_ADDITIVE,
    HARDWARE_LIMIT,
    "Per-frame trace samples are used wherever that stage has any. "
    "A log aggregate fills a stage only when the trace has no sample for it.",
)
COMPARE_NOTES = (
    PRESENT_RETURN_CAVEAT,
    NOT_ADDITIVE,
    "Delta is after minus before, in milliseconds. "
    "A null delta means that statistic is missing on one side, or the two sides are not the same kind of number.",
    "A smaller after value is only a smaller number in the two input files. It is not a hardware pass.",
)
LIMITS = (
    {"metric": "present_return", "status": "not_scanout", "meaning": PRESENT_RETURN_CAVEAT},
    {"metric": "stage_sum", "status": "not_additive", "meaning": NOT_ADDITIVE},
    {"metric": "hardware", "status": "not_measured", "meaning": HARDWARE_LIMIT},
)


def json_ready(value):
    if isinstance(value, float):
        if not math.isfinite(value):
            return None
        return round(value, 6)
    if isinstance(value, dict):
        return {key: json_ready(item) for key, item in value.items()}
    if isinstance(value, (list, tuple)):
        return [json_ready(item) for item in value]
    if hasattr(value, "item"):
        try:
            return json_ready(value.item())
        except (AttributeError, ValueError):
            return value
    return value


def write_json(path, payload):
    path = Path(path)
    temporary = path.with_suffix(path.suffix + ".tmp")
    text = json.dumps(json_ready(payload), ensure_ascii=False, indent=2, allow_nan=False) + "\n"
    temporary.write_text(text, encoding="utf-8")
    temporary.replace(path)
    return path


def stable_distribution(values):
    raw = metrics.linear_distribution(values)
    out = {key: raw.get(key) for key in DIST_KEYS}
    out["samples"] = int(raw.get("samples") or 0)
    return out


def empty_distribution():
    return {"samples": 0, **{key: None for key in DIST_KEYS if key != "samples"}}


def _keep_number(text):
    try:
        value = float(text)
    except (TypeError, ValueError):
        return None
    if not math.isfinite(value) or value < 0:
        return None
    return value


def parse_latency_log(path):
    grouped = {tag: [] for tag in LOG_TAGS}
    for line in Path(path).read_text(encoding="utf-8-sig", errors="replace").splitlines():
        match = LOG_TAG_RE.search(line)
        if not match:
            continue
        tag, body = match.group(1), match.group(2)
        legend = body.find(" (")
        if legend != -1:
            body = body[:legend]
        fields = {}
        for key, raw in metrics.KV_RE.findall(body):
            number = _keep_number(raw)
            if number is not None:
                fields[key] = number
        if fields:
            grouped[tag].append(fields)
    return grouped


def _stage(definition, *, basis, source_field, distribution, printed_window, reason, present_flags):
    stage = {
        "available": basis != "unavailable",
        "basis": basis,
        "frame_quantiles": basis == "per_frame",
        "source_field": source_field,
        "definition": definition,
        "distribution": distribution,
        "printed_window": printed_window,
        "reason": reason,
    }
    if present_flags:
        stage["not_scanout"] = True
        stage["not_screen_latency"] = True
    return stage


def unavailable_stage(definition, reason, present_flags=False):
    return _stage(
        definition,
        basis="unavailable",
        source_field=None,
        distribution=empty_distribution(),
        printed_window=None,
        reason=reason,
        present_flags=present_flags,
    )


def per_frame_stage(values, definition, present_flags=False):
    if not values:
        return None
    return _stage(
        definition,
        basis="per_frame",
        source_field="trace",
        distribution=stable_distribution(values),
        printed_window=None,
        reason=None,
        present_flags=present_flags,
    )


def log_line_stage(values, definition, source_field, present_flags=False):
    if not values:
        return None
    return _stage(
        definition,
        basis="log_line",
        source_field=source_field,
        distribution=stable_distribution(values),
        printed_window=None,
        reason=None,
        present_flags=present_flags,
    )


def window_stage(values, definition, source_field, kind, present_flags=False):
    if not values:
        return None
    basis = "log_window_p95" if kind == "p95" else "log_window_mean"
    return _stage(
        definition,
        basis=basis,
        source_field=source_field,
        distribution=empty_distribution(),
        printed_window={"kind": kind, "distribution": stable_distribution(values)},
        reason=None,
        present_flags=present_flags,
    )


def _column(rows, key):
    return [row[key] for row in rows if key in row]


def _first_window(groups, tag, key, definition, kind, source_field, present_flags=False):
    return window_stage(_column(groups.get(tag, []), key), definition, source_field, kind, present_flags)


def collect_trace_samples(path, warmup, input_fps, output_fps):
    metadata, events = frames.read_trace(Path(path))
    report = frames.analyze(metadata, events, input_fps, output_fps, warmup, 0.0)
    capture, decode, enhance, present_return, present_call = [], [], [], [], []
    steady_sources = 0
    steady_real = 0
    for row in report["frames"]:
        if row.get("phase") != "steady" or not row.get("anchored"):
            continue
        if row.get("role") == "source":
            if row.get("frame_kind") == "hold":
                continue
            steady_sources += 1
            if row.get("input_kind") == "CaptureCard":
                value = row["metrics_ms"].get("ingress_to_process")
                if isinstance(value, (int, float)) and math.isfinite(value):
                    capture.append(float(value))
            gpu = {}
            for stage in row.get("stages", []):
                if stage.get("domain") == "cpu" and stage.get("stage") == "Decode":
                    ms = stage.get("ms")
                    if isinstance(ms, (int, float)) and math.isfinite(ms) and ms >= 0:
                        decode.append(float(ms))
                if stage.get("domain") != "gpu" or not stage.get("stage"):
                    continue
                gpu[stage["stage"]] = {
                    "state": "Measured" if stage.get("status") == "measured" else "Unavailable",
                    "milliseconds": stage.get("ms"),
                    "begin": stage.get("gpu_begin") or 0,
                    "end": stage.get("gpu_end") or 0,
                    "frequency": stage.get("gpu_ticks_per_second") or 0,
                }
            if gpu:
                merged = metrics.enhancement_processing_ms(gpu)
                if merged is not None:
                    enhance.append(float(merged))
        elif row.get("role") == "output" and row.get("status") == "submitted" and row.get("frame_kind") == "real":
            steady_real += 1
            value = row["metrics_ms"].get("ingress_to_present_return")
            if isinstance(value, (int, float)) and math.isfinite(value):
                present_return.append(float(value))
            value = row["metrics_ms"].get("present_api")
            if isinstance(value, (int, float)) and math.isfinite(value):
                present_call.append(float(value))
    return {
        "metadata": metadata,
        "capture": capture,
        "decode": decode,
        "enhance": enhance,
        "present_return": present_return,
        "present_call": present_call,
        "steady_sources": steady_sources,
        "steady_real_presents": steady_real,
    }


def _choose(frame_stage, fallbacks, definition, present_flags=False):
    if frame_stage is not None:
        return frame_stage
    for fallback in fallbacks:
        if fallback is not None:
            return fallback
    return unavailable_stage(definition, "No per-frame samples and no usable log aggregate.", present_flags)


def _gpu_windows(groups):
    windows = {}
    for field in GPU_WINDOW_FIELDS:
        capture_values = _column(groups.get("capture-timing", []), field)
        player_values = _column(groups.get("player-timing", []), field)
        if capture_values:
            chosen = window_stage(capture_values, GPU_WINDOW_P95, f"capture-timing {field}", "p95")
        elif player_values:
            chosen = window_stage(player_values, GPU_WINDOW_P95, f"player-timing {field}", "p95")
        else:
            chosen = unavailable_stage(GPU_WINDOW_P95, f"No {field} lines in the log.")
        windows[field] = chosen
    return windows


def _file_record(path, extra=None):
    if path is None:
        return None
    path = Path(path)
    record = {"name": path.name, "sha256": metrics.file_sha256(path)}
    if extra:
        record.update(extra)
    return record


def _telemetry_rows(path):
    with Path(path).open(encoding="utf-8-sig", newline="") as handle:
        reader = csv.reader(handle)
        header = next(reader, None)
        if not header:
            raise ValueError(f"{path} has no telemetry header")
        return sum(1 for row in reader if row)


def build_latency_run(label, work_dir, trace_path, log_path, telemetry_path, warmup, input_fps, output_fps, diagnostic_name):
    groups = {tag: [] for tag in LOG_TAGS}
    log_error = None
    if log_path:
        try:
            groups = parse_latency_log(log_path)
        except OSError as error:
            log_error = str(error)
    samples = None
    trace_error = None
    if trace_path:
        try:
            samples = collect_trace_samples(trace_path, warmup, input_fps, output_fps)
        except (ValueError, OSError, csv.Error) as error:
            trace_error = str(error)
    captured = samples["capture"] if samples else []
    decoded = samples["decode"] if samples else []
    enhanced = samples["enhance"] if samples else []
    returned = samples["present_return"] if samples else []
    called = samples["present_call"] if samples else []
    stages = {
        "capture": _choose(
            per_frame_stage(captured, CAPTURE_TRACE),
            [log_line_stage(_column(groups["capture-timing"], "readAgeMs"), CAPTURE_READ_AGE, "capture-timing readAgeMs")],
            CAPTURE_TRACE,
        ),
        "decode": _choose(
            per_frame_stage(decoded, DECODE_TRACE),
            [
                _first_window(groups, "player-timing", "decodeP95Ms", DECODE_WINDOW_P95, "p95", "player-timing decodeP95Ms"),
                _first_window(groups, "capture-decode", "decodeMs", DECODE_RUNNING_AVERAGE, "mean", "capture-decode decodeMs"),
            ],
            DECODE_TRACE,
        ),
        "enhance": _choose(
            per_frame_stage(enhanced, ENHANCE_TRACE),
            [_first_window(groups, "player-timing", "enhancementProcessingMs", ENHANCE_WINDOW_MEAN, "mean", "player-timing enhancementProcessingMs")],
            ENHANCE_TRACE,
        ),
        "present_return": _choose(
            per_frame_stage(returned, PRESENT_RETURN_TRACE, present_flags=True),
            [_first_window(
                groups, "capture-timing", "callbackToPresentReturnP95Ms",
                PRESENT_RETURN_WINDOW_P95, "p95", "capture-timing callbackToPresentReturnP95Ms", True,
            )],
            PRESENT_RETURN_TRACE,
            present_flags=True,
        ),
    }
    present_call = _choose(
        per_frame_stage(called, PRESENT_CALL_TRACE, present_flags=True),
        [
            _first_window(groups, "capture-timing", "presentCpuP95Ms", PRESENT_CALL_CAPTURE_P95, "p95", "capture-timing presentCpuP95Ms", True),
            _first_window(groups, "player-timing", "presentP95Ms", PRESENT_CALL_PLAYER_P95, "p95", "player-timing presentP95Ms", True),
        ],
        PRESENT_CALL_TRACE,
        present_flags=True,
    )
    callback_copy = log_line_stage(
        _column(groups["capture-callback"], "entryToCopiedMs"), CALLBACK_COPY, "capture-callback entryToCopiedMs",
    ) or unavailable_stage(CALLBACK_COPY, "No capture-callback entryToCopiedMs lines.")
    notes = list(RUN_NOTES)
    if trace_error:
        notes.append(f"The trace was not used: {trace_error}")
    if log_error:
        notes.append(f"The log was not used: {log_error}")
    dropped = 0
    if samples and samples["metadata"].get("dropped", 0):
        dropped = int(samples["metadata"]["dropped"])
        notes.append("The trace dropped events. Distributions describe observed frames only.")
    if samples and samples["metadata"].get("recorded") and samples["steady_sources"] == 0:
        notes.append(
            "No steady source frame fell inside the analysis window. "
            "--warmup drops the start of each session; a short trace may need --warmup 0."
        )
    telemetry = None
    if telemetry_path:
        telemetry = _file_record(telemetry_path, {"rows": _telemetry_rows(telemetry_path)})
    trace_block = {
        "available": samples is not None,
        "error": trace_error,
        "schema": samples["metadata"].get("schema") if samples else None,
        "recorded_events": samples["metadata"].get("recorded") if samples else None,
        "dropped_events": samples["metadata"].get("dropped", 0) if samples else None,
        "steady_source_frames": samples["steady_sources"] if samples else 0,
        "steady_real_presents": samples["steady_real_presents"] if samples else 0,
    }
    return {
        "schema": SCHEMA_RUN,
        "label": label or "run",
        "generated_unix_s": time.time(),
        "work_dir": str(work_dir),
        "warmup_seconds": warmup,
        "inputs": {
            "diagnostic": diagnostic_name,
            "trace": _file_record(trace_path),
            "log": _file_record(log_path),
            "telemetry": telemetry,
        },
        "trace": trace_block,
        "stage_order": list(STAGE_ORDER),
        "stages_ms": stages,
        "accompanying_ms": {
            "present_call": present_call,
            "capture_callback_copy": callback_copy,
        },
        "log_gpu_window_p95": _gpu_windows(groups),
        "limits": [dict(item) for item in LIMITS],
        "notes": notes,
        "dropped_events": dropped,
    }


def _view(stage):
    distribution = stage["distribution"]
    return {
        "available": stage["available"],
        "basis": stage["basis"],
        "frame_quantiles": stage["frame_quantiles"],
        "source_field": stage["source_field"],
        "samples": distribution["samples"],
        "mean": distribution["mean"],
        "p50": distribution["p50"],
        "p95": distribution["p95"],
        "p99": distribution["p99"],
        "printed_window": stage["printed_window"],
        "not_scanout": stage.get("not_scanout", False),
        "not_screen_latency": stage.get("not_screen_latency", False),
    }


def _delta(left, right):
    out = {}
    for key in DELTA_KEYS:
        before, after = left.get(key), right.get(key)
        if isinstance(before, (int, float)) and isinstance(after, (int, float)):
            out[key] = round(after - before, 6)
        else:
            out[key] = None
    return out


def _null_delta():
    return {key: None for key in DELTA_KEYS}


def compare_stage(before, after):
    view_before, view_after = _view(before), _view(after)
    delta_source = None
    delta = _null_delta()
    reason = None
    comparable = False
    if (before["basis"] == after["basis"] == "per_frame" and before["frame_quantiles"] and after["frame_quantiles"]):
        comparable = True
        delta_source = "distribution"
        delta = _delta(before["distribution"], after["distribution"])
    elif (before["basis"] == after["basis"] == "log_line" and before["available"] and after["available"]
          and before["source_field"] == after["source_field"]):
        comparable = True
        delta_source = "distribution"
        delta = _delta(before["distribution"], after["distribution"])
    elif (before["printed_window"] and after["printed_window"] and before["basis"] == after["basis"]
          and before["source_field"] == after["source_field"]
          and before["printed_window"]["kind"] == after["printed_window"]["kind"]):
        comparable = True
        delta_source = "printed_window"
        delta = _delta(before["printed_window"]["distribution"], after["printed_window"]["distribution"])
    elif not before["available"] or not after["available"]:
        reason = "One side has no samples for this stage."
    elif before["basis"] != after["basis"] or before["source_field"] != after["source_field"]:
        reason = (
            f"basis differs: {before['basis']} ({before['source_field']}) vs "
            f"{after['basis']} ({after['source_field']})"
        )
    else:
        reason = "The two sides do not share a quantile that can be subtracted."
    return {
        "comparable": comparable,
        "reason": reason,
        "delta_source": delta_source,
        "before": view_before,
        "after": view_after,
        "delta": delta,
    }


def load_run(path):
    path = Path(path)
    if path.is_dir():
        path = path / "latency-run.json"
    payload = json.loads(path.read_text(encoding="utf-8-sig"))
    if payload.get("schema") != SCHEMA_RUN:
        raise ValueError(f"{path} is not a {SCHEMA_RUN} file")
    for key in STAGE_ORDER:
        if key not in payload.get("stages_ms", {}):
            raise ValueError(f"{path} is missing stages_ms.{key}")
    payload["_path"] = str(path)
    return payload


def compare_runs(before, after):
    stages = {key: compare_stage(before["stages_ms"][key], after["stages_ms"][key]) for key in STAGE_ORDER}
    accompanying = {}
    for key in ACCOMPANYING_ORDER:
        if key in before.get("accompanying_ms", {}) and key in after.get("accompanying_ms", {}):
            accompanying[key] = compare_stage(before["accompanying_ms"][key], after["accompanying_ms"][key])
    return {
        "schema": SCHEMA_COMPARE,
        "generated_unix_s": time.time(),
        "delta_definition": COMPARE_NOTES[2],
        "before": {"label": before.get("label"), "schema": SCHEMA_RUN},
        "after": {"label": after.get("label"), "schema": SCHEMA_RUN},
        "stage_order": list(STAGE_ORDER),
        "stages_ms": stages,
        "accompanying_ms": accompanying,
        "limits": [dict(item) for item in LIMITS],
        "notes": list(COMPARE_NOTES),
    }


def _fmt(value):
    if value is None:
        return "n/a"
    if isinstance(value, float):
        return f"{value:.6f}"
    return str(value)


def _quantile_table(rows):
    header = "| side | basis | samples | mean | p50 | p95 | p99 |"
    rule = "| --- | --- | ---: | ---: | ---: | ---: | ---: |"
    lines = [header, rule]
    for label, stage in rows:
        if "distribution" in stage:
            source = stage
            basis = stage["basis"]
            samples = stage["distribution"]["samples"]
            mean, p50, p95, p99 = (stage["distribution"][key] for key in DELTA_KEYS)
            if stage.get("printed_window") and not stage["frame_quantiles"]:
                printed = stage["printed_window"]["distribution"]
                samples = printed["samples"]
                mean, p50, p95, p99 = (printed[key] for key in DELTA_KEYS)
                basis = f"{basis} printed_{stage['printed_window']['kind']}"
        else:
            source = stage
            basis = stage["basis"]
            samples = stage["samples"]
            mean, p50, p95, p99 = (stage[key] for key in DELTA_KEYS)
            if stage.get("printed_window") and stage["basis"] not in ("per_frame", "log_line"):
                printed = stage["printed_window"]["distribution"]
                samples = printed["samples"]
                mean, p50, p95, p99 = (printed[key] for key in DELTA_KEYS)
                basis = f"{basis} printed_{stage['printed_window']['kind']}"
        lines.append(
            f"| {label} | {basis} | {_fmt(samples)} | {_fmt(mean)} | {_fmt(p50)} | {_fmt(p95)} | {_fmt(p99)} |"
        )
        del source
    return lines


def render_run_markdown(report):
    lines = [
        "# Veyra latency run",
        "",
        f"schema: {report['schema']}",
        f"label: {report['label']}",
        f"warmup_seconds: {report['warmup_seconds']}",
        "",
        PRESENT_RETURN_CAVEAT,
        "",
        NOT_ADDITIVE,
        "",
        "The table below is mean, P50, P95, and P99. "
        "For a per-frame or log-line basis those are quantiles of that list. "
        "For a window basis the frame quantiles are n/a in the JSON and this table shows the printed window values instead. "
        "min, max, and timing_window_p95 stay in the JSON.",
        "",
    ]
    lines.extend(_quantile_table((key, report["stages_ms"][key]) for key in STAGE_ORDER))
    lines.append("")
    lines.append("## Accompanying")
    lines.append("")
    lines.extend(_quantile_table((key, report["accompanying_ms"][key]) for key in ACCOMPANYING_ORDER))
    lines.append("")
    for note in report["notes"]:
        lines.append(f"- {note}")
    lines.append("")
    return "\n".join(lines)


def render_compare_markdown(report):
    lines = [
        "# Veyra latency compare",
        "",
        f"schema: {report['schema']}",
        f"before: {report['before']['label']}",
        f"after: {report['after']['label']}",
        "",
        PRESENT_RETURN_CAVEAT,
        "",
        "Delta is after minus before. A blank delta means the two sides are not the same kind of number.",
        "",
    ]
    for key in STAGE_ORDER:
        stage = report["stages_ms"][key]
        lines.append(f"## {key}")
        lines.append("")
        if stage["reason"]:
            lines.append(stage["reason"])
            lines.append("")
        lines.extend(_quantile_table((
            ("before", stage["before"]),
            ("after", stage["after"]),
            ("delta", {
                "basis": stage["delta_source"] or "n/a",
                "samples": None,
                "mean": stage["delta"]["mean"],
                "p50": stage["delta"]["p50"],
                "p95": stage["delta"]["p95"],
                "p99": stage["delta"]["p99"],
                "printed_window": None,
            }),
        )))
        lines.append("")
    for note in report["notes"]:
        lines.append(f"- {note}")
    lines.append("")
    return "\n".join(lines)


def write_run(work_dir, report):
    json_path = write_json(Path(work_dir) / "latency-run.json", report)
    markdown = Path(work_dir) / "latency-run.md"
    temporary = markdown.with_suffix(".md.tmp")
    temporary.write_text(render_run_markdown(report), encoding="utf-8")
    temporary.replace(markdown)
    return json_path, markdown


def write_compare(work_dir, report):
    json_path = write_json(Path(work_dir) / "latency-compare.json", report)
    markdown = Path(work_dir) / "latency-compare.md"
    temporary = markdown.with_suffix(".md.tmp")
    temporary.write_text(render_compare_markdown(report), encoding="utf-8")
    temporary.replace(markdown)
    return json_path, markdown


def _find_named(root, names):
    raw = root / "raw" if (root / "raw").is_dir() else root
    for name in names:
        candidate = raw / name
        if candidate.is_file():
            return candidate
    return None


def _zip_member_name(name):
    text = name.replace("\\", "/").lstrip("/")
    while text.startswith("./"):
        text = text[2:]
    pure = Path(text)
    if pure.is_absolute() or ".." in pure.parts or not text:
        raise ValueError(f"diagnostic zip member is not a relative path: {name}")
    return text


def extract_diagnostic_zip(zip_path, destination):
    destination.mkdir(parents=True, exist_ok=True)
    remaining = MAX_ZIP_BYTES
    with zipfile.ZipFile(zip_path) as archive:
        for info in archive.infolist():
            if info.is_dir():
                continue
            name = _zip_member_name(info.filename)
            if name not in ZIP_MEMBERS:
                continue
            target = destination / name
            if destination.resolve() not in target.resolve().parents:
                raise ValueError(f"diagnostic zip member escapes the work directory: {info.filename}")
            target.parent.mkdir(parents=True, exist_ok=True)
            with archive.open(info) as source, target.open("wb") as output:
                while True:
                    chunk = source.read(1 << 20)
                    if not chunk:
                        break
                    remaining -= len(chunk)
                    if remaining < 0:
                        raise ValueError("diagnostic zip member exceeds 512 MiB")
                    output.write(chunk)
    return destination


def _looks_like_trace(path):
    with Path(path).open(encoding="utf-8-sig", newline="") as handle:
        first = handle.readline()
    return first.startswith("#") and "schema=veyra-frame-trace" in first


def resolve_inputs(work_dir, input_path, trace_path, log_path, telemetry_path):
    diagnostic_name = None
    trace_path = Path(trace_path) if trace_path else None
    log_path = Path(log_path) if log_path else None
    telemetry_path = Path(telemetry_path) if telemetry_path else None
    if input_path:
        path = Path(input_path)
        if not path.exists():
            raise ValueError(f"input does not exist: {path}")
        diagnostic_name = path.name
        if path.is_dir():
            trace_path = trace_path or _find_named(path, TRACE_NAMES)
            log_path = log_path or _find_named(path, LOG_NAMES)
            telemetry_path = telemetry_path or _find_named(path, TELEMETRY_NAMES)
        elif path.suffix.lower() == ".zip":
            extracted = extract_diagnostic_zip(path, Path(work_dir) / "diagnostic-input")
            trace_path = trace_path or _find_named(extracted, TRACE_NAMES)
            log_path = log_path or _find_named(extracted, LOG_NAMES)
            telemetry_path = telemetry_path or _find_named(extracted, TELEMETRY_NAMES)
        elif path.name.casefold() == "telemetry.csv":
            telemetry_path = telemetry_path or path
        elif path.suffix.lower() == ".csv" and _looks_like_trace(path):
            trace_path = trace_path or path
        elif path.suffix.lower() == ".csv":
            telemetry_path = telemetry_path or path
        else:
            log_path = log_path or path
    if trace_path is None and log_path is None and telemetry_path is None:
        raise ValueError("pass --input, --trace, --log, or --telemetry")
    for label, candidate in (("trace", trace_path), ("log", log_path), ("telemetry", telemetry_path)):
        if candidate is not None and not Path(candidate).is_file():
            raise ValueError(f"{label} does not exist: {candidate}")
    return trace_path, log_path, telemetry_path, diagnostic_name


def remove_extracted_input(work_dir):
    extracted = Path(work_dir) / "diagnostic-input"
    if extracted.exists():
        shutil.rmtree(extracted)
