#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Reproducible measurement harness for agents validating a Veyra change.

Reads private traces, logs, telemetry, and PPM pairs from paths you pass.
Writes only under --work-dir. Does not launch Veyra, touch a driver, or read
a user configuration directory.

    python3 tools/measurement_harness/test_harness.py
    python3 tools/measurement_harness/harness.py self-check --work-dir /tmp/veyra-measure-self-check
    python3 tools/measurement_harness/harness.py measure --work-dir /tmp/veyra-measure-run --trace D:/tests/frames.csv
    python3 tools/measurement_harness/harness.py export-run --work-dir /tmp/veyra-latency-run --trace D:/tests/frames.csv --warmup 0
    python3 tools/measurement_harness/harness.py compare-runs --work-dir /tmp/veyra-latency-compare --before /tmp/before/latency-run.json --after /tmp/after/latency-run.json
    python3 tools/measurement_harness/harness.py compare-hosts --work-dir /tmp/veyra-host-compare --original D:/tests/original --fork D:/tests/fork
"""

from __future__ import annotations

import argparse
import csv
import json
import platform
import sys
import time
import zipfile
from pathlib import Path

import numpy as np

HERE = Path(__file__).resolve().parent
REPO_ROOT = HERE.parents[1]
sys.path.insert(0, str(HERE))
sys.path.insert(0, str(REPO_ROOT / "tools" / "frame_analyzer"))

import host_compare  # noqa: E402
import image_compare  # noqa: E402
import latency  # noqa: E402
import metrics  # noqa: E402
import veyra_frame_analyzer as frames  # noqa: E402

SCHEMA = "veyra-measurement-harness/1"
LATENCY_KEYS = (
    "output/ingress_to_present_return",
    "output/process_to_present_return",
    "output/present_api",
    "output/observed_ready_to_present",
    "output/source_a_to_present_return",
    "output/present_entry_interval",
    "output/present_return_interval",
    "output/real_present_entry_interval",
    "source/ingress_interval",
    "source/ingress_to_process",
    "source/graph_submit",
    "source/decode_ready_to_process",
)
LATENCY_NOTES = {
    "output/ingress_to_present_return": "Host-clock time from the trace arrival stamp to Present return. Software latency, not HDMI-to-eye.",
    "output/process_to_present_return": "Host-clock time from the engine process stamp to Present return.",
    "output/present_api": "Wall time inside the application Present call (begin to return).",
    "output/observed_ready_to_present": "CPU observation of readiness until Present entry. The GPU may have finished earlier.",
    "output/source_a_to_present_return": "From the previous A/B endpoint's arrival to this Present return. Includes the pair wait. Not eye latency.",
    "output/present_entry_interval": "Interval between successive Present entries on the host clock.",
    "output/present_return_interval": "Interval between successive Present returns.",
    "output/real_present_entry_interval": "Present-entry interval of real frames only.",
    "source/ingress_interval": "Interval between accepted source arrivals.",
    "source/ingress_to_process": "Arrival to the engine process stamp.",
    "source/graph_submit": "Wall milliseconds recorded on the single Submitted event.",
    "source/decode_ready_to_process": "Decoded-host stamp to the process stamp, when both exist.",
}


def _json_ready(value):
    if isinstance(value, float):
        if not np.isfinite(value):
            return None
        return round(value, 6)
    if isinstance(value, dict):
        return {key: _json_ready(item) for key, item in value.items()}
    if isinstance(value, (list, tuple)):
        return [_json_ready(item) for item in value]
    if isinstance(value, np.generic):
        return _json_ready(value.item())
    return value


def write_report(work_dir, report):
    destination = work_dir / "report.json"
    temporary = work_dir / "report.json.tmp"
    text = json.dumps(_json_ready(report), ensure_ascii=False, indent=2, allow_nan=False) + "\n"
    temporary.write_text(text, encoding="utf-8")
    temporary.replace(destination)
    return destination


def analyze_trace(path, warmup, input_fps, output_fps):
    metadata, events = frames.read_trace(Path(path))
    report = frames.analyze(metadata, events, input_fps, output_fps, warmup, 0.0)
    per_stage, enhancements, envelopes = metrics.stage_records_from_events(events)
    return {
        "schema": metadata.get("schema"),
        "recorded_events": metadata.get("recorded"),
        "dropped_events": metadata.get("dropped", 0),
        "warmup_seconds": warmup,
        "analyzer_notes": frames.OBSERVATION_NOTES,
        "latency_ms": {key: report["timing_ms"][key] for key in LATENCY_KEYS if key in report["timing_ms"]},
        "latency_notes": {key: LATENCY_NOTES[key] for key in LATENCY_KEYS if key in report["timing_ms"]},
        "rate_fps": report.get("rate_fps", {}),
        "steady_output_counts": report.get("steady_output_counts", {}),
        "stage_ms_from_event_field": {stage: metrics.linear_distribution(values) for stage, values in sorted(per_stage.items())},
        "enhancement_processing_ms": metrics.linear_distribution(enhancements),
        "graph_execution_span_ms": metrics.linear_distribution(envelopes),
        "stage_contract": {
            "enhancement_processing_ms": "Merged GPU ticks of the enhancement stage list. Nested NR layers count once. Color must be Measured or the frame is omitted. 0 means Color was measured and every enhancement stage was off.",
            "graph_execution_span_ms": "Min begin to max end of measured stages strictly before Blit, one queue frequency. Blit, VideoHdr, layer, node, and HUD spans do not extend it.",
            "numeric_stage_ids": "Events with a stage name use that name. The frame analyzer's numeric fallback still uses its older list, which has no VideoDenoise and therefore shifts Blit. Pass stage names.",
        },
    }


def environment_block():
    pillow = None
    try:
        import PIL
        pillow = PIL.__version__
    except ImportError:
        pillow = None
    return {
        "platform": platform.platform(),
        "python": platform.python_version(),
        "machine": platform.machine(),
        "logical_cpus": os_cpu_count(),
        "numpy": np.__version__,
        "pillow": pillow,
    }


def os_cpu_count():
    import os
    return os.cpu_count()


def build_report(work_dir, args):
    gpu = metrics.probe_gpu()
    cpu = metrics.sample_cpu(args.cpu_pid, args.cpu_sample_ms / 1000.0, burn=args.cpu_burn)
    report = {
        "schema": SCHEMA,
        "generated_unix_s": time.time(),
        "work_dir": str(work_dir),
        "synthetic": bool(args.synthetic),
        "environment": environment_block(),
        "changed_driver_settings": False,
        "changed_user_config": False,
        "limits": metrics.static_limits(),
        "cpu": cpu,
        "gpu": gpu,
        "frame_latency": {"available": False, "reason": "No private frame trace was provided."},
        "stage_time": {"available": False, "reason": "No private frame trace was provided."},
        "image_quality": {"available": False, "reason": "No reference/candidate PPM pair was provided."},
        "engine_log": {"available": False, "reason": "No engine log was provided."},
        "telemetry": {"available": False, "reason": "No Windows telemetry.csv was provided."},
    }
    if args.trace:
        traced = analyze_trace(args.trace, args.warmup, args.input_fps, args.output_fps)
        report["frame_latency"] = {
            "available": True,
            "source": Path(args.trace).name,
            **{key: traced[key] for key in (
                "schema", "recorded_events", "dropped_events", "warmup_seconds", "analyzer_notes",
                "latency_ms", "latency_notes", "rate_fps", "steady_output_counts")},
        }
        report["stage_time"] = {
            "available": True,
            "source": Path(args.trace).name,
            "per_stage_ms": traced["stage_ms_from_event_field"],
            "enhancement_processing_ms": traced["enhancement_processing_ms"],
            "graph_execution_span_ms": traced["graph_execution_span_ms"],
            "contract": traced["stage_contract"],
        }
    if args.reference and args.candidate:
        report["image_quality"] = {"available": True, **metrics.compare_images(args.reference, args.candidate)}
    if args.log:
        report["engine_log"] = {"available": True, "source": Path(args.log).name, **metrics.parse_log(args.log)}
    if args.telemetry:
        report["telemetry"] = {"available": True, "source": Path(args.telemetry).name, **metrics.parse_telemetry(args.telemetry)}
    if not gpu.get("measurable"):
        report["limits"].append({
            "metric": "host_gpu_utilization",
            "status": "unavailable_on_this_host",
            "meaning": gpu.get("reason", "GPU probe returned no utilization."),
        })
    if not cpu.get("measurable"):
        report["limits"].append({
            "metric": "host_cpu_sample",
            "status": "unavailable_on_this_host",
            "meaning": cpu.get("reason", "CPU sample returned no reading."),
        })
    return report


def _trace_row(columns, **fields):
    return {column: "" if fields.get(column) is None else fields.get(column, "") for column in columns}


def write_synthetic_trace(path):
    """Three known frames. Enhancement merges to 4 ms; the graph envelope is 5 ms; Present return is 4.5 ms."""
    columns = list(frames.NATIVE_COLUMNS) + ["presentCallHost"]
    frequency = 1_000_000_000
    base = 10_000_000_000
    rows = []

    def add(**fields):
        fields.setdefault("session", 1)
        fields.setdefault("epoch", 1)
        fields.setdefault("revision", 1)
        rows.append(_trace_row(columns, **fields))

    for index in range(3):
        source = index + 1
        arrival = base + (index + 1) * 200_000
        process = arrival + 20_000
        ready = arrival + 35_000
        begin = arrival + 40_000
        end = arrival + 45_000
        add(event="Source", host=arrival + 5_000, source=source, frameKind="real", stage="File",
            arrivalHost=arrival, processHost=process)
        add(event="Submitted", host=process + 5_000, source=source, ms=1.5, processHost=process)
        add(event="Cpu", host=process + 6_000, source=source, stage="Decode", ms=0.4)
        spans = (
            ("Color", 0, 1_000_000, 2_000_000, 1.0),
            ("Nr", 3, 2_000_000, 5_000_000, 3.0),
            ("NrLayer0", 16, 2_000_000, 4_000_000, 2.0),
            ("Flow", 2, 5_000_000, 6_000_000, 1.0),
            ("Blit", 14, 9_000_000, 9_200_000, 0.2),
        )
        for stage, detail, gpu_begin, gpu_end, ms in spans:
            add(event="Gpu", host=process + 8_000, source=source, stage=stage, detail=detail, ms=ms,
                gpuBegin=gpu_begin, gpuEnd=gpu_end, gpuFrequency=frequency)
        add(event="Present", host=end, source=source, frameKind="real", arrivalHost=arrival,
            processHost=process, readyHost=ready, presentBeginHost=begin, presentEndHost=end)
    started, ended = base, rows[-1]["host"] + 1_000_000
    lines = [
        "# schema=veyra-frame-trace/1",
        "# pid=1",
        "# host_ticks_per_second=10000000",
        f"# started_host={started}",
        f"# ended_host={ended}",
        "# requested_ms=30000",
        "# termination=duration",
        f"# recorded={len(rows)}",
        "# dropped=0",
        "# capacity=262144",
    ]
    from io import StringIO
    buffer = StringIO()
    writer = csv.DictWriter(buffer, fieldnames=columns, lineterminator="\n")
    writer.writeheader()
    writer.writerows(rows)
    path.write_text("\n".join(lines) + "\n" + buffer.getvalue() + "# complete=1\n", encoding="utf-8")
    return path


def write_synthetic_images(directory):
    y, x = np.mgrid[0:16, 0:16]
    reference = np.dstack([
        (x * 255 // 15).astype(np.uint8),
        (y * 255 // 15).astype(np.uint8),
        np.full((16, 16), 128, np.uint8),
    ])
    candidate = reference.copy()
    candidate[0, 0] = (0, 0, 0)
    reference_path = directory / "reference.ppm"
    candidate_path = directory / "candidate.ppm"
    metrics.write_ppm(reference_path, reference)
    metrics.write_ppm(candidate_path, candidate)
    return reference_path, candidate_path


def write_synthetic_log(path):
    path.write_text(
        "2026-12-04T00:00:00.000Z t=1 [INFO ] [player-timing] "
        "vramMiB=100 budgetMiB=8000 revision=1 decodeP95Ms=1.000 graphSubmitP95Ms=1.500 "
        "gpuReadyP95Ms=2.000 presentP95Ms=0.500 gpuColorP95Ms=1.000 gpuSrP95Ms=0.000 "
        "gpuFlowP95Ms=1.000 gpuNrP95Ms=3.000 gpuResidualP95Ms=0.000 gpuFgBatchP95Ms=0.000 "
        "gpuBlitP95Ms=0.200 slotWaitMs=0.100 enhancementProcessingMs=4.000 "
        "entryAbsP95Ms=0.200 returnAbsP95Ms=0.200 pendingFrames=1\n"
        "2026-12-04T00:00:01.000Z t=1 [INFO ] [frame-rate] revision=1 gpuCompletedFps=50.00 "
        "presentSubmitFps=50.00 capture60To30=0 (not scanout FPS)\n"
        "2026-12-04T00:00:01.000Z t=1 [INFO ] [display-latency] presentToScanoutP50Ms=8.000 "
        "presentToScanoutP95Ms=9.000 presentToScanoutMaxMs=10.000 samples=60 replacedAtLeast=0 "
        "compositionMode=2 refreshHz=60.000 vrrCapable=true vrrActive=false "
        "(DXGI frame statistics: Present call to the vblank that showed it)\n",
        encoding="utf-8",
    )
    return path


def check_self_report(report):
    errors = []
    quality = report["image_quality"]
    if not quality.get("available"):
        errors.append("image quality missing")
    else:
        if quality["changed_pixels"] != 1:
            errors.append(f"changed_pixels={quality['changed_pixels']}")
        if quality["max_channel_diff"] != 128:
            errors.append(f"max_channel_diff={quality['max_channel_diff']}")
        if quality["identical_rgb"]:
            errors.append("synthetic pair was treated as identical")
    stage = report["stage_time"]
    if stage.get("enhancement_processing_ms", {}).get("mean") != 4.0:
        errors.append(f"enhancement={stage.get('enhancement_processing_ms')}")
    if stage.get("graph_execution_span_ms", {}).get("mean") != 5.0:
        errors.append(f"graph span={stage.get('graph_execution_span_ms')}")
    if stage.get("per_stage_ms", {}).get("Nr", {}).get("mean") != 3.0:
        errors.append("Nr stage mean is not 3 ms")
    latency = report["frame_latency"].get("latency_ms", {})
    present = latency.get("output/ingress_to_present_return", {})
    if present.get("mean") != 4.5:
        errors.append(f"ingress_to_present_return={present}")
    if report.get("changed_driver_settings") or report["gpu"].get("changed_driver_settings"):
        errors.append("driver settings were marked changed")
    if report["gpu"].get("d3d12_timestamps_measured"):
        errors.append("harness claimed it sampled D3D12 timestamps")
    log = report["engine_log"]
    if log.get("player_timing", {}).get("fields", {}).get("enhancementProcessingMs", {}).get("mean") != 4.0:
        errors.append("player-timing enhancement mean was not parsed")
    cpu = report["cpu"]
    if cpu.get("measurable") and cpu.get("synthetic_burn"):
        percent = cpu.get("process_cpu_percent_of_one_core")
        if percent is None or percent < 20:
            errors.append(f"cpu burn sample did not register work: {percent}")
    return errors


def prepare_work_dir(path):
    work = metrics.assert_work_dir(path, REPO_ROOT)
    work.mkdir(parents=True, exist_ok=True)
    work.chmod(0o700)
    return work


def command_measure(args):
    work = prepare_work_dir(args.work_dir)
    report = build_report(work, args)
    destination = write_report(work, report)
    print(destination)
    return 0


def command_self_check(args):
    work = prepare_work_dir(args.work_dir)
    fixtures = work / "fixtures"
    fixtures.mkdir(exist_ok=True)
    reference, candidate = write_synthetic_images(fixtures)
    trace = write_synthetic_trace(work / "synthetic-trace.csv")
    log = write_synthetic_log(work / "synthetic-log.txt")
    args.trace = str(trace)
    args.log = str(log)
    args.reference = str(reference)
    args.candidate = str(candidate)
    args.telemetry = None
    args.synthetic = True
    args.cpu_burn = True
    args.warmup = 0.0
    if args.cpu_sample_ms < 150:
        args.cpu_sample_ms = 150
    report = build_report(work, args)
    errors = check_self_report(report)
    report["self_check_errors"] = errors
    destination = write_report(work, report)
    print(destination)
    if errors:
        for error in errors:
            print(error, file=sys.stderr)
        return 1
    print("self-check passed")
    return 0


def command_export_run(args):
    work = prepare_work_dir(args.work_dir)
    try:
        trace, log, telemetry, diagnostic = latency.resolve_inputs(
            work, args.input, args.trace, args.log, args.telemetry)
        label = args.label or diagnostic or "run"
        report = latency.build_latency_run(
            label, work, trace, log, telemetry, args.warmup, args.input_fps, args.output_fps, diagnostic)
    except (ValueError, OSError, csv.Error, zipfile.BadZipFile):
        latency.remove_extracted_input(work)
        raise
    json_path, markdown_path = latency.write_run(work, report)
    print(json_path)
    print(markdown_path)
    return 0


def command_compare_runs(args):
    work = prepare_work_dir(args.work_dir)
    report = latency.compare_runs(latency.load_run(args.before), latency.load_run(args.after))
    json_path, markdown_path = latency.write_compare(work, report)
    print(json_path)
    print(markdown_path)
    return 0


def command_compare_hosts(args):
    work = prepare_work_dir(args.work_dir)
    # A session folder from compare-veyra.ps1 or Settings > Compare with original
    # holds original/ and fork/ itself, so --work-dir alone is enough.
    original = args.original if args.original is not None else work / "original"
    fork = args.fork if args.fork is not None else work / "fork"
    report = host_compare.build_host_compare(
        original, fork, args.fork_latency, args.display_width, args.display_height, args.display_hz)
    # Settings > Compare with original > Picture quality writes image-quality/ in
    # the same session. Optional: older sessions have no such key.
    quality = work / image_compare.FOLDER / image_compare.REPORT_FILE
    if quality.is_file():
        report["image_quality"] = json.loads(quality.read_text(encoding="utf-8"))
    json_path, markdown_path = host_compare.write_host_compare(work, report)
    print(json_path)
    print(markdown_path)
    return 0


def command_image_quality(args):
    work = prepare_work_dir(args.work_dir)
    folder = work / image_compare.FOLDER
    original = args.original if args.original is not None else folder / "original.png"
    fork = args.fork if args.fork is not None else folder / "fork.png"
    result = image_compare.compare_pair(metrics.read_image(original), metrics.read_image(fork))
    result["schema"] = image_compare.CHECK_SCHEMA
    result["original_file"] = {"name": Path(original).name, "sha256": metrics.file_sha256(original)}
    result["fork_file"] = {"name": Path(fork).name, "sha256": metrics.file_sha256(fork)}
    app = folder / image_compare.REPORT_FILE
    if args.original is None and args.fork is None and app.is_file():
        result["app_agreement"] = image_compare.agreement(json.loads(app.read_text(encoding="utf-8")), result)
    folder.mkdir(parents=True, exist_ok=True)
    destination = latency.write_json(folder / image_compare.CHECK_FILE, result)
    print(destination)
    return 0


def parser():
    tool = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = tool.add_subparsers(dest="command", required=True)

    def shared(command):
        command.add_argument("--work-dir", type=Path, required=True,
                             help="Absolute private directory outside the source tree. The report is written here.")
        command.add_argument("--cpu-sample-ms", type=float, default=200,
                             help="Length of the /proc CPU sample. Clamped to 50..2000 ms.")
        command.add_argument("--cpu-pid", type=int, default=None,
                             help="Process to sample. Default is this harness. Not the Veyra engine unless that pid is running here.")
        command.add_argument("--cpu-burn", action="store_true",
                             help="Busy-loop this process during the sample so the meter moves. The report marks synthetic_burn.")

    measure = sub.add_parser("measure", help="Write report.json for the inputs you pass.")
    shared(measure)
    measure.add_argument("--trace", type=Path, help="Private veyra-frame-trace/1 CSV.")
    measure.add_argument("--log", type=Path, help="Veyra engine log with player-timing / frame-rate / display-latency lines.")
    measure.add_argument("--telemetry", type=Path, help="Windows performance-diagnostics telemetry.csv.")
    measure.add_argument("--reference", type=Path, help="Reference image, binary P6 PPM (PNG only if Pillow is installed).")
    measure.add_argument("--candidate", type=Path, help="Candidate image, same extent and type rules as the reference.")
    measure.add_argument("--warmup", type=float, default=0.0,
                         help="Seconds dropped from the start of each trace session. The standalone frame analyzer defaults to 2.")
    measure.add_argument("--input-fps", type=float, default=None)
    measure.add_argument("--output-fps", type=float, default=None)
    measure.set_defaults(func=command_measure, synthetic=False, cpu_burn=False)

    check = sub.add_parser("self-check", help="Generate a private synthetic case and fail if the known numbers move.")
    shared(check)
    check.set_defaults(func=command_self_check, synthetic=True, cpu_burn=True, warmup=0.0,
                       trace=None, log=None, telemetry=None, reference=None, candidate=None,
                       input_fps=None, output_fps=None)

    export = sub.add_parser(
        "export-run",
        help="Write latency-run.json with capture, decode, enhance, and present_return.",
    )
    export.add_argument("--work-dir", type=Path, required=True,
                        help="Absolute private directory outside the source tree. The latency run is written here.")
    export.add_argument("--input", type=Path,
                        help="Diagnostic folder, zip, trace CSV, or engine log. Explicit --trace/--log/--telemetry win.")
    export.add_argument("--trace", type=Path, help="Private veyra-frame-trace/1 CSV.")
    export.add_argument("--log", type=Path, help="Veyra engine log. Capture-timing and player-timing lines are optional fallbacks.")
    export.add_argument("--telemetry", type=Path, help="Optional Windows telemetry.csv. Counted, not turned into a stage.")
    export.add_argument("--label", default="", help="Name stored in the run. Defaults to the input file or folder name.")
    export.add_argument("--warmup", type=float, default=2.0,
                        help="Seconds dropped from the start of each trace session. Short traces need 0. measure still defaults to 0.")
    export.add_argument("--input-fps", type=float, default=None)
    export.add_argument("--output-fps", type=float, default=None)
    export.set_defaults(func=command_export_run)

    compare = sub.add_parser("compare-runs", help="Write latency-compare.json for two latency-run.json files.")
    compare.add_argument("--work-dir", type=Path, required=True,
                         help="Absolute private directory outside the source tree. The comparison is written here.")
    compare.add_argument("--before", type=Path, required=True, help="Earlier latency-run.json, or a directory containing it.")
    compare.add_argument("--after", type=Path, required=True, help="Later latency-run.json, or a directory containing it.")
    compare.set_defaults(func=command_compare_runs)

    hosts = sub.add_parser(
        "compare-hosts",
        help="Write host-compare.json for an upstream collection and a fork collection.",
    )
    hosts.add_argument("--work-dir", type=Path, required=True,
                       help="Absolute private directory outside the source tree. The host comparison is written here.")
    hosts.add_argument("--original", type=Path, default=None,
                       help="Folder written by collect-compare.ps1 -App original. Defaults to <work-dir>/original.")
    hosts.add_argument("--fork", type=Path, default=None,
                       help="Folder written by collect-compare.ps1 -App fork. Defaults to <work-dir>/fork.")
    hosts.add_argument("--fork-latency", type=Path, default=None,
                       help="Fork latency-run.json. Defaults to latency-run.json inside the fork folder when that file exists.")
    hosts.add_argument("--display-width", type=int, default=2560)
    hosts.add_argument("--display-height", type=int, default=1440)
    hosts.add_argument("--display-hz", type=float, default=200,
                       help="Declared panel refresh. 1000/Hz is recorded as a refresh interval, not a measured frame time.")
    hosts.set_defaults(func=command_compare_hosts)

    quality = sub.add_parser(
        "image-quality",
        help="Recompute image-quality/image-quality.json of a Compare with original session (Pillow reads PNG).",
    )
    quality.add_argument("--work-dir", type=Path, required=True,
                         help="The session folder. image-quality-check.json is written in its image-quality/ folder.")
    quality.add_argument("--original", type=Path, default=None,
                         help="Original picture. Defaults to <work-dir>/image-quality/original.png. PPM needs no Pillow.")
    quality.add_argument("--fork", type=Path, default=None,
                         help="This build's picture. Defaults to <work-dir>/image-quality/fork.png.")
    quality.set_defaults(func=command_image_quality)
    return tool


def main(argv=None):
    args = parser().parse_args(argv)
    sample_ms = getattr(args, "cpu_sample_ms", None)
    if sample_ms is not None and not 50 <= sample_ms <= 2000:
        print("cpu-sample-ms must be between 50 and 2000", file=sys.stderr)
        return 2
    try:
        return args.func(args)
    except (metrics.IsolatedPathError, ValueError, OSError, csv.Error, json.JSONDecodeError, zipfile.BadZipFile) as error:
        print(f"measurement harness: {error}", file=sys.stderr)
        return 2


if __name__ == "__main__":
    sys.exit(main())
