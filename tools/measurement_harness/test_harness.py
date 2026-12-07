# SPDX-License-Identifier: GPL-3.0-only
"""Contract tests for the measurement harness. Synthetic data only."""

from __future__ import annotations

import json
import math
import subprocess
import sys
import tempfile
import unittest
import zipfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
sys.path.insert(0, str(HERE.parent / "frame_analyzer"))

import harness  # noqa: E402
import host_compare  # noqa: E402
import image_compare  # noqa: E402
import latency  # noqa: E402
import metrics  # noqa: E402
import numpy as np  # noqa: E402
import veyra_frame_analyzer as frames  # noqa: E402

TRACE_BASE = 10_000_000_000
TICKS_PER_MS = 10_000


def measured(stage, begin, end, frequency=1_000_000, ms=None):
    if ms is None:
        ms = (end - begin) * 1000.0 / frequency
    return {"state": "Measured", "milliseconds": ms, "begin": begin, "end": end, "frequency": frequency}


class ContractTests(unittest.TestCase):
    def test_overlapping_enhancement_intervals_merge_once(self):
        samples = {
            "Color": measured("Color", 1_000, 2_000),
            "Nr": measured("Nr", 2_000, 5_000),
            "NrLayer0": measured("NrLayer0", 2_000, 4_000),
            "Flow": measured("Flow", 5_000, 6_000),
            "Blit": measured("Blit", 9_000, 9_200),
        }
        # Summing the raw milliseconds would count NrLayer0 twice (3+2+1=6).
        self.assertEqual(metrics.enhancement_processing_ms(samples), 4.0)
        self.assertEqual(metrics.graph_execution_span_ms(samples), 5.0)
        gapped = dict(samples)
        gapped["Color"] = measured("Color", 0, 1_000)
        # The envelope keeps the idle gap between Color and Nr. Busy time stays 5 ms.
        self.assertEqual(metrics.graph_execution_span_ms(gapped), 6.0)

    def test_touching_intervals_merge_and_gaps_stay_open(self):
        frequency = 1000
        touching = {
            "Color": {"state": "Measured", "milliseconds": 1, "begin": 0, "end": 0, "frequency": frequency},
            "Nr": measured("Nr", 0, 10, frequency, ms=10),
            "Flow": measured("Flow", 10, 12, frequency, ms=2),
        }
        self.assertEqual(metrics.enhancement_processing_ms(touching), 12.0)
        gapped = {
            "Color": {"state": "Measured", "milliseconds": 1, "begin": 0, "end": 0, "frequency": frequency},
            "Nr": measured("Nr", 0, 10, frequency, ms=10),
            "Flow": measured("Flow", 12, 15, frequency, ms=3),
        }
        self.assertEqual(metrics.enhancement_processing_ms(gapped), 13.0)

    def test_color_gate_and_bad_samples(self):
        nr = measured("Nr", 0, 2_000)
        self.assertIsNone(metrics.enhancement_processing_ms({"Nr": nr}))
        self.assertEqual(metrics.enhancement_processing_ms({"Color": {"state": "Measured"}}), 0.0)
        self.assertIsNone(metrics.enhancement_processing_ms({
            "Color": {"state": "Measured"},
            "Nr": {**nr, "state": "Unavailable"},
        }))
        self.assertIsNone(metrics.enhancement_processing_ms({
            "Color": {"state": "Measured"},
            "Nr": measured("Nr", 0, 1000),
            "Flow": measured("Flow", 0, 1000, frequency=2_000_000),
        }))
        bad_color = {
            "Color": {"state": "Measured", "milliseconds": 1, "begin": 5, "end": 1, "frequency": 1_000_000},
            "Nr": measured("Nr", 0, 1_000),
        }
        self.assertEqual(metrics.enhancement_processing_ms(bad_color), 1.0)
        self.assertIsNone(metrics.graph_execution_span_ms(bad_color))

    def test_hud_extends_enhancement_and_not_the_graph_envelope(self):
        samples = {
            "Color": measured("Color", 0, 1_000),
            "HudCompose1": measured("HudCompose1", 0, 5_000),
        }
        self.assertEqual(metrics.enhancement_processing_ms(samples), 5.0)
        self.assertEqual(metrics.graph_execution_span_ms(samples), 1.0)

    def test_timing_window_rank_matches_the_product_index(self):
        self.assertIsNone(metrics.timing_window_p95([]))
        self.assertEqual(metrics.timing_window_p95(list(range(1, 101))), 95.0)
        self.assertEqual(metrics.timing_window_p95([-1, 10, 20]), 10.0)

    def test_legacy_numeric_stage_ids_are_shifted(self):
        legacy = frames.GPU_STAGES
        self.assertNotIn("VideoDenoise", legacy)
        self.assertNotIn("HudCompose7", legacy)
        self.assertEqual(metrics.GPU_STAGES.index("Blit"), legacy.index("Blit") + 1)
        self.assertEqual(metrics.GPU_STAGES.index("VideoDenoise"), metrics.GPU_STAGES.index("Blit") - 1)

    def test_coded_luma_ssim_and_psnr(self):
        reference = np.full((8, 8, 3), 10, np.uint8)
        candidate = np.full((8, 8, 3), 20, np.uint8)
        report = metrics.image_quality(reference, candidate)
        mse = 100.0
        expected = 10.0 * math.log10((255.0 * 255.0) / mse)
        self.assertAlmostEqual(report["psnr_rgb"], expected, places=6)
        self.assertAlmostEqual(report["psnr_y"], expected, places=6)
        expected_ssim = (2 * 10 * 20 + metrics.SSIM_C1) / (10 ** 2 + 20 ** 2 + metrics.SSIM_C1)
        self.assertAlmostEqual(report["ssim8x8"], expected_ssim, places=6)
        identical = metrics.image_quality(reference, reference)
        self.assertIsNone(identical["psnr_y"])
        self.assertEqual(identical["psnr_y_capped_100"], 100.0)
        self.assertEqual(identical["ssim8x8"], 1.0)
        self.assertIsNone(metrics.image_quality(np.zeros((4, 4, 3), np.uint8), np.zeros((4, 4, 3), np.uint8))["ssim8x8"])

    def test_ppm_roundtrip_rejects_png_without_pillow(self):
        image = np.zeros((8, 8, 3), np.uint8)
        image[1, 2] = (1, 2, 3)
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "frame.ppm"
            metrics.write_ppm(path, image)
            self.assertTrue(np.array_equal(metrics.read_ppm(path), image))
            png = Path(directory) / "frame.png"
            png.write_bytes(b"\x89PNG\r\n")
            try:
                import PIL  # noqa: F401
            except ImportError:
                with self.assertRaises(ValueError):
                    metrics.read_image(png)


class IsolationTests(unittest.TestCase):
    def test_work_dir_rules(self):
        with tempfile.TemporaryDirectory() as directory:
            allowed = metrics.assert_work_dir(directory, harness.REPO_ROOT)
            self.assertEqual(allowed, Path(directory).resolve())
        with self.assertRaises(metrics.IsolatedPathError):
            metrics.assert_work_dir(harness.REPO_ROOT / "tools" / "measurement_harness", harness.REPO_ROOT)
        with self.assertRaises(metrics.IsolatedPathError):
            metrics.assert_work_dir("relative/out", harness.REPO_ROOT)
        with self.assertRaises(metrics.IsolatedPathError):
            metrics.assert_work_dir(Path.home(), harness.REPO_ROOT)
        with self.assertRaises(metrics.IsolatedPathError):
            metrics.assert_work_dir(Path("/tmp"), harness.REPO_ROOT)
        with self.assertRaises(metrics.IsolatedPathError):
            metrics.assert_work_dir(Path("/tmp/AppData/Veyra"), harness.REPO_ROOT)
        with self.assertRaises(metrics.IsolatedPathError):
            metrics.assert_work_dir(Path("/etc/veyra-measure"), harness.REPO_ROOT)


class ReportTests(unittest.TestCase):
    def test_log_sentinel_and_telemetry(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            log = root / "engine.log"
            log.write_text(
                "2026-12-04T00:00:00.000Z t=1 [INFO ] [player-timing] enhancementProcessingMs=-1.000 presentP95Ms=1.000\n"
                "2026-12-04T00:00:01.000Z t=1 [INFO ] [player-timing] enhancementProcessingMs=4.000 presentP95Ms=3.000\n"
                "2026-12-04T00:00:01.000Z t=1 [INFO ] [frame-rate] gpuCompletedFps=60.00 presentSubmitFps=60.00 (not scanout FPS)\n"
                "2026-12-04T00:00:01.000Z t=1 [INFO ] [display-latency] presentToScanoutP95Ms=9.000 samples=60\n",
                encoding="utf-8",
            )
            parsed = metrics.parse_log(log)
            enhancement = parsed["player_timing"]["fields"]["enhancementProcessingMs"]
            self.assertEqual(enhancement["samples"], 1)
            self.assertEqual(enhancement["mean"], 4.0)
            self.assertIn("Mean of enhancementProcessingMs", parsed["player_timing"]["field_notes"]["enhancementProcessingMs"])
            self.assertEqual(parsed["display_latency"]["fields"]["presentToScanoutP95Ms"]["mean"], 9.0)
            telemetry = root / "telemetry.csv"
            telemetry.write_text("host,cpu_total,cpu_veyra,gpu_busy_max\n1,10,4,80\n2,30,6,90\n", encoding="utf-8")
            summary = metrics.parse_telemetry(telemetry)
            self.assertEqual(summary["fields"]["cpu_total"]["mean"], 20.0)
            self.assertNotIn("gpu_veyra_max", summary["fields"])

    def test_nvidia_query_parser_and_live_gpu_probe_is_read_only(self):
        rows = metrics.parse_nvidia_smi_csv("Example GPU, 12, [N/A], 100, 8000\n")
        self.assertEqual(rows[0]["utilization_gpu_percent"], 12.0)
        self.assertIsNone(rows[0]["utilization_memory_percent"])
        probe = metrics.probe_gpu()
        self.assertFalse(probe["changed_driver_settings"])
        self.assertFalse(probe["d3d12_timestamps_measured"])
        if not Path("/dev/dri").exists() and not Path("/sys/class/drm").exists() and not __import__("shutil").which("nvidia-smi"):
            self.assertFalse(probe["measurable"])
            self.assertIn("nvidia-smi", probe["reason"])

    def test_self_check_on_a_private_directory(self):
        with tempfile.TemporaryDirectory() as directory:
            completed = subprocess.run(
                [sys.executable, str(HERE / "harness.py"), "self-check", "--work-dir", directory, "--cpu-sample-ms", "150"],
                check=False, capture_output=True, text=True, timeout=60,
            )
            self.assertEqual(completed.returncode, 0, completed.stderr)
            report = json.loads((Path(directory) / "report.json").read_text(encoding="utf-8"))
            self.assertEqual(report["schema"], harness.SCHEMA)
            self.assertTrue(report["synthetic"])
            self.assertEqual(report["self_check_errors"], [])
            self.assertFalse(report["changed_user_config"])
            self.assertTrue(any(item["metric"] == "photon_or_hdmi_latency" for item in report["limits"]))
            if not report["gpu"]["measurable"]:
                self.assertTrue(any(item["metric"] == "host_gpu_utilization" for item in report["limits"]))


def write_latency_trace(path, sources):
    columns = list(frames.NATIVE_COLUMNS) + ["presentCallHost"]
    rows = []

    def add(**fields):
        fields.setdefault("session", 1)
        fields.setdefault("epoch", 1)
        fields.setdefault("revision", 1)
        rows.append(harness._trace_row(columns, **fields))

    for spec in sources:
        source = spec["source"]
        arrival = TRACE_BASE + int(spec["arrival_ms"] * TICKS_PER_MS)
        process = arrival + int(spec.get("process_ms", 1) * TICKS_PER_MS)
        add(event="Source", host=arrival, source=source, frameKind="real", stage=spec["kind"],
            arrivalHost=arrival, processHost=process, ms=spec.get("source_ms", 0),
            count=spec.get("count", 0))
        if "decode_ms" in spec:
            add(event="Cpu", host=process, source=source, stage="Decode", ms=spec["decode_ms"])
        for stage, begin, end, ms in spec.get("gpu", ()):
            add(event="Gpu", host=process, source=source, stage=stage, ms=ms,
                gpuBegin=begin, gpuEnd=end, gpuFrequency=1_000_000_000)
        if "present_ms" in spec:
            end = arrival + int(spec["present_ms"] * TICKS_PER_MS)
            begin = end - int(spec.get("present_call_ms", 0.5) * TICKS_PER_MS)
            add(event="Present", host=end, source=source, frameKind=spec.get("present_kind", "real"),
                detail=spec.get("detail", 0), arrivalHost=arrival, processHost=process,
                presentBeginHost=begin, presentEndHost=end)
        if spec.get("generated_present_ms") is not None:
            end = arrival + int(spec["generated_present_ms"] * TICKS_PER_MS)
            begin = end - int(0.5 * TICKS_PER_MS)
            add(event="Present", host=end, source=source, frameKind="generated", detail=1,
                arrivalHost=arrival, presentBeginHost=begin, presentEndHost=end)
    ended = max(int(row["host"]) for row in rows) + 1_000_000
    lines = [
        "# schema=veyra-frame-trace/1",
        "# pid=1",
        "# host_ticks_per_second=10000000",
        f"# started_host={TRACE_BASE}",
        f"# ended_host={ended}",
        "# requested_ms=30000",
        "# termination=duration",
        f"# recorded={len(rows)}",
        "# dropped=0",
        "# capacity=262144",
    ]
    from io import StringIO
    buffer = StringIO()
    writer = __import__("csv").DictWriter(buffer, fieldnames=columns, lineterminator="\n")
    writer.writeheader()
    writer.writerows(rows)
    path.write_text("\n".join(lines) + "\n" + buffer.getvalue() + "# complete=1\n", encoding="utf-8")
    return path


def capture_gpu(kind):
    color = ("Color", 0, 1_000_000, 1.0)
    if kind == "short":
        return (color, ("Nr", 2_000_000, 4_000_000, 2.0), ("Flow", 4_000_000, 5_000_000, 1.0),
                ("Blit", 9_000_000, 19_000_000, 10.0))
    if kind == "nested":
        return (color, ("Nr", 2_000_000, 5_000_000, 3.0), ("NrLayer0", 2_000_000, 4_000_000, 2.0),
                ("Flow", 5_000_000, 6_000_000, 1.0))
    return (color, ("Nr", 2_000_000, 6_000_000, 4.0), ("Flow", 6_000_000, 8_000_000, 2.0))


def three_capture_sources():
    specs = []
    for index, process_ms, decode_ms, present_ms, gpu in (
        (1, 1, 0.4, 8, "short"),
        (2, 2, 0.8, 10, "nested"),
        (3, 3, 1.2, 16, "long"),
    ):
        specs.append({
            "source": index, "arrival_ms": index * 100, "kind": "CaptureCard",
            "process_ms": process_ms, "decode_ms": decode_ms, "present_ms": present_ms,
            "source_ms": 99, "gpu": capture_gpu(gpu),
            "generated_present_ms": 100 if index == 1 else None,
        })
    specs.append({
        "source": 4, "arrival_ms": 500, "kind": "File", "process_ms": 50, "source_ms": 99,
    })
    specs.append({
        "source": 5, "arrival_ms": 600, "kind": "CaptureCard", "process_ms": 80,
        "count": 1, "decode_ms": 20,
    })
    return specs


def write_host_collection(directory, frame_times, until_displayed, gpu_utils, cpu_percents, phone_rows, modes):
    directory.mkdir(parents=True, exist_ok=True)
    lines = ["Application,ProcessID,PresentMode,Dropped,MsBetweenPresents,MsInPresentAPI,MsUntilDisplayed,MsClickToPhotonLatency"]
    for index, frame in enumerate(frame_times):
        displayed = until_displayed[index] if index < len(until_displayed) else "NA"
        click = "NA" if index == 0 else str(10 + index)
        mode = modes[index % len(modes)]
        lines.append(f"veyra_qml_ui.exe,10,{mode},0,{frame},0.5,{displayed},{click}")
    (directory / "presentmon.csv").write_text("\n".join(lines) + "\n", encoding="utf-8")
    gpu = ["unix_s,utilization_gpu_percent,utilization_memory_percent,clock_sm_mhz,clock_mem_mhz,memory_used_mib,memory_total_mib,power_w,temperature_c"]
    for index, util in enumerate(gpu_utils):
        gpu.append(f"{index}, {util}, 10, {1000 + util}, 8000, {3000 + util}, 8192, 50, 60")
    (directory / "gpu.csv").write_text("\n".join(gpu) + "\n", encoding="utf-8")
    cpu = ["unix_s,pid,process_name,cpu_percent_of_one_core,working_set_mib"]
    for index, percent in enumerate(cpu_percents):
        cpu.append(f"{index},10,veyra_qml_ui,{percent},400")
    (directory / "cpu.csv").write_text("\n".join(cpu) + "\n", encoding="utf-8")
    phone = ["trial,camera_fps,frames_from_marker_to_panel"]
    for trial, fps, frames in phone_rows:
        phone.append(f"{trial},{fps},{frames}")
    (directory / "photon-camera.csv").write_text("\n".join(phone) + "\n", encoding="utf-8")


class LatencyRunTests(unittest.TestCase):
    def test_schema_of_the_measure_report_stays_put(self):
        self.assertEqual(harness.SCHEMA, "veyra-measurement-harness/1")

    def test_per_frame_stages_and_the_present_return_boundary(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            trace = write_latency_trace(root / "frames.csv", three_capture_sources())
            report = latency.build_latency_run("synthetic", root, trace, None, None, 0.0, None, None, None)
        self.assertEqual(report["schema"], latency.SCHEMA_RUN)
        self.assertEqual(report["stage_order"], ["capture", "decode", "enhance", "present_return"])
        capture = report["stages_ms"]["capture"]
        decode = report["stages_ms"]["decode"]
        enhance = report["stages_ms"]["enhance"]
        present = report["stages_ms"]["present_return"]
        self.assertEqual(capture["basis"], "per_frame")
        self.assertEqual(capture["distribution"]["samples"], 3)
        self.assertEqual(capture["distribution"]["mean"], 2.0)
        self.assertEqual(capture["distribution"]["p50"], 2.0)
        self.assertEqual(capture["distribution"]["p95"], 2.9)
        self.assertEqual(capture["distribution"]["p99"], 2.98)
        self.assertEqual(capture["distribution"]["timing_window_p95"], 2.0)
        self.assertEqual(decode["distribution"]["mean"], 0.8)
        self.assertEqual(decode["distribution"]["p95"], 1.16)
        self.assertEqual(decode["distribution"]["p99"], 1.192)
        self.assertNotEqual(decode["distribution"]["mean"], 99)
        self.assertEqual(enhance["distribution"]["mean"], 4.333333)
        self.assertEqual(enhance["distribution"]["p50"], 4.0)
        self.assertEqual(enhance["distribution"]["p95"], 5.8)
        self.assertEqual(enhance["distribution"]["p99"], 5.96)
        self.assertEqual(present["distribution"]["samples"], 3)
        self.assertEqual(present["distribution"]["mean"], 11.333333)
        self.assertEqual(present["distribution"]["p50"], 10.0)
        self.assertEqual(present["distribution"]["p95"], 15.4)
        self.assertEqual(present["distribution"]["p99"], 15.88)
        self.assertTrue(present["not_scanout"])
        self.assertTrue(present["not_screen_latency"])
        self.assertIn(latency.PRESENT_RETURN_CAVEAT, present["definition"])
        self.assertEqual(report["accompanying_ms"]["present_call"]["distribution"]["mean"], 0.5)
        self.assertEqual(report["accompanying_ms"]["present_call"]["distribution"]["samples"], 3)
        self.assertEqual(report["trace"]["steady_source_frames"], 4)

    def test_warmup_drops_the_opening_capture_frame(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            trace = write_latency_trace(root / "frames.csv", (
                {"source": 1, "arrival_ms": 0, "kind": "CaptureCard", "process_ms": 5, "present_ms": 8, "decode_ms": 1},
                {"source": 2, "arrival_ms": 2000, "kind": "CaptureCard", "process_ms": 9, "present_ms": 12, "decode_ms": 2},
            ))
            report = latency.build_latency_run("warmup", root, trace, None, None, 1.0, None, None, None)
        self.assertEqual(report["stages_ms"]["capture"]["distribution"]["samples"], 1)
        self.assertEqual(report["stages_ms"]["capture"]["distribution"]["mean"], 9.0)
        self.assertEqual(report["stages_ms"]["present_return"]["distribution"]["samples"], 1)

    def test_log_fallback_does_not_invent_frame_quantiles(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            log = root / "engine.log"
            log.write_text(
                "2026-12-05T00:00:00.000Z t=1 [INFO ] [capture-timing] readAgeMs=1.000 callbackToPresentReturnP95Ms=8.000 presentCpuP95Ms=0.400\n"
                "2026-12-05T00:00:01.000Z t=1 [INFO ] [capture-timing] readAgeMs=2.000 callbackToPresentReturnP95Ms=10.000 presentCpuP95Ms=0.600\n"
                "2026-12-05T00:00:02.000Z t=1 [INFO ] [capture-timing] readAgeMs=3.000 callbackToPresentReturnP95Ms=12.000 presentCpuP95Ms=0.800\n"
                "2026-12-05T00:00:00.000Z t=1 [INFO ] [player-timing] decodeP95Ms=-1.000 enhancementProcessingMs=4.000\n"
                "2026-12-05T00:00:01.000Z t=1 [INFO ] [player-timing] decodeP95Ms=4.000 enhancementProcessingMs=6.000\n"
                "2026-12-05T00:00:02.000Z t=1 [INFO ] [capture-callback] entryToCopiedMs=0.200 (callback cost, not display latency)\n",
                encoding="utf-8",
            )
            report = latency.build_latency_run("log", root, None, log, None, 0.0, None, None, None)
        capture = report["stages_ms"]["capture"]
        decode = report["stages_ms"]["decode"]
        enhance = report["stages_ms"]["enhance"]
        present = report["stages_ms"]["present_return"]
        self.assertEqual(capture["basis"], "log_line")
        self.assertFalse(capture["frame_quantiles"])
        self.assertEqual(capture["distribution"]["mean"], 2.0)
        self.assertEqual(decode["basis"], "log_window_p95")
        self.assertIsNone(decode["distribution"]["mean"])
        self.assertIsNone(decode["distribution"]["p50"])
        self.assertIsNone(decode["distribution"]["p95"])
        self.assertEqual(decode["printed_window"]["kind"], "p95")
        self.assertEqual(decode["printed_window"]["distribution"]["samples"], 1)
        self.assertEqual(decode["printed_window"]["distribution"]["mean"], 4.0)
        self.assertEqual(enhance["basis"], "log_window_mean")
        self.assertIsNone(enhance["distribution"]["p95"])
        self.assertEqual(enhance["printed_window"]["distribution"]["mean"], 5.0)
        self.assertEqual(present["basis"], "log_window_p95")
        self.assertTrue(present["not_screen_latency"])
        self.assertIsNone(present["distribution"]["p99"])
        self.assertEqual(present["printed_window"]["distribution"]["mean"], 10.0)
        self.assertEqual(report["accompanying_ms"]["capture_callback_copy"]["distribution"]["mean"], 0.2)
        self.assertNotEqual(capture["source_field"], "capture-callback entryToCopiedMs")

    def test_trace_samples_win_over_a_log_aggregate(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            trace = write_latency_trace(root / "frames.csv", three_capture_sources())
            log = root / "engine.log"
            log.write_text(
                "2026-12-05T00:00:00.000Z t=1 [INFO ] [capture-timing] readAgeMs=100.000 callbackToPresentReturnP95Ms=80.000\n",
                encoding="utf-8",
            )
            report = latency.build_latency_run("both", root, trace, log, None, 0.0, None, None, None)
        self.assertEqual(report["stages_ms"]["capture"]["basis"], "per_frame")
        self.assertEqual(report["stages_ms"]["capture"]["distribution"]["mean"], 2.0)
        self.assertEqual(report["stages_ms"]["present_return"]["distribution"]["mean"], 11.333333)

    def test_file_trace_keeps_capture_on_the_log(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            trace = write_latency_trace(root / "frames.csv", (
                {"source": 1, "arrival_ms": 0, "kind": "File", "process_ms": 50, "decode_ms": 4,
                 "present_ms": 9, "gpu": capture_gpu("short")},
            ))
            log = root / "engine.log"
            log.write_text(
                "2026-12-05T00:00:00.000Z t=1 [INFO ] [capture-timing] readAgeMs=1.500\n",
                encoding="utf-8",
            )
            report = latency.build_latency_run("mixed", root, trace, log, None, 0.0, None, None, None)
        self.assertEqual(report["stages_ms"]["capture"]["basis"], "log_line")
        self.assertEqual(report["stages_ms"]["capture"]["distribution"]["mean"], 1.5)
        self.assertEqual(report["stages_ms"]["decode"]["basis"], "per_frame")
        self.assertEqual(report["stages_ms"]["decode"]["distribution"]["mean"], 4.0)
        self.assertEqual(report["stages_ms"]["enhance"]["basis"], "per_frame")
        self.assertEqual(report["stages_ms"]["enhance"]["distribution"]["mean"], 3.0)

    def test_compare_deltas_and_a_basis_mismatch(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            before_trace = write_latency_trace(root / "before.csv", three_capture_sources())
            after_specs = three_capture_sources()
            for spec in after_specs:
                if spec["kind"] == "CaptureCard" and spec.get("count", 0) == 0 and "present_ms" in spec:
                    spec["process_ms"] += 1
            after_trace = write_latency_trace(root / "after.csv", after_specs)
            before = latency.build_latency_run("before", root, before_trace, None, None, 0.0, None, None, None)
            after = latency.build_latency_run("after", root, after_trace, None, None, 0.0, None, None, None)
            compared = latency.compare_runs(before, after)
            log = root / "windows.log"
            log.write_text(
                "2026-12-05T00:00:00.000Z t=1 [INFO ] [capture-timing] callbackToPresentReturnP95Ms=8\n"
                "2026-12-05T00:00:01.000Z t=1 [INFO ] [capture-timing] callbackToPresentReturnP95Ms=10\n"
                "2026-12-05T00:00:02.000Z t=1 [INFO ] [capture-timing] callbackToPresentReturnP95Ms=12\n"
                "2026-12-05T00:00:03.000Z t=1 [INFO ] [capture-timing] callbackToPresentReturnP95Ms=9\n"
                "2026-12-05T00:00:04.000Z t=1 [INFO ] [capture-timing] callbackToPresentReturnP95Ms=11\n"
                "2026-12-05T00:00:05.000Z t=1 [INFO ] [capture-timing] callbackToPresentReturnP95Ms=13\n",
                encoding="utf-8",
            )
            # Split the six lines into two logs by rewriting after the first assertion path.
            first = "\n".join(log.read_text(encoding="utf-8").splitlines()[:3]) + "\n"
            second = "\n".join(log.read_text(encoding="utf-8").splitlines()[3:]) + "\n"
            (root / "p95-before.log").write_text(first, encoding="utf-8")
            (root / "p95-after.log").write_text(second, encoding="utf-8")
            window_before = latency.build_latency_run("window-before", root, None, root / "p95-before.log", None, 0.0, None, None, None)
            window_after = latency.build_latency_run("window-after", root, None, root / "p95-after.log", None, 0.0, None, None, None)
            windows = latency.compare_runs(window_before, window_after)
            mismatch = latency.compare_runs(before, window_after)
        self.assertEqual(compared["schema"], latency.SCHEMA_COMPARE)
        self.assertTrue(compared["stages_ms"]["capture"]["comparable"])
        self.assertEqual(compared["stages_ms"]["capture"]["delta"]["mean"], 1.0)
        self.assertIn(latency.PRESENT_RETURN_CAVEAT, compared["notes"])
        present = windows["stages_ms"]["present_return"]
        self.assertEqual(present["delta_source"], "printed_window")
        self.assertEqual(present["delta"]["mean"], 1.0)
        self.assertEqual(present["delta"]["p95"], 1.0)
        self.assertIsNone(present["before"]["mean"])
        self.assertFalse(mismatch["stages_ms"]["present_return"]["comparable"])
        self.assertIsNone(mismatch["stages_ms"]["present_return"]["delta"]["mean"])
        self.assertIn("basis differs", mismatch["stages_ms"]["present_return"]["reason"])

    def test_export_and_compare_commands_on_synthetic_files(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            trace = write_latency_trace(root / "frames.csv", three_capture_sources())
            exported = root / "run"
            compared = root / "cmp"
            zip_path = root / "diagnostic.zip"
            with zipfile.ZipFile(zip_path, "w") as archive:
                archive.write(trace, "raw/trace.csv")
            hostile = root / "hostile.zip"
            with zipfile.ZipFile(hostile, "w") as archive:
                archive.writestr("../outside.txt", "nope")
            completed = subprocess.run(
                [sys.executable, str(HERE / "harness.py"), "export-run", "--work-dir", str(exported),
                 "--input", str(zip_path), "--label", "zip", "--warmup", "0"],
                check=False, capture_output=True, text=True, timeout=60,
            )
            self.assertEqual(completed.returncode, 0, completed.stderr)
            report = json.loads((exported / "latency-run.json").read_text(encoding="utf-8"))
            self.assertEqual(report["stages_ms"]["present_return"]["distribution"]["p50"], 10.0)
            self.assertIn("not scanout", (exported / "latency-run.md").read_text(encoding="utf-8"))
            other = root / "other"
            second = subprocess.run(
                [sys.executable, str(HERE / "harness.py"), "export-run", "--work-dir", str(other),
                 "--trace", str(trace), "--warmup", "0", "--label", "again"],
                check=False, capture_output=True, text=True, timeout=60,
            )
            self.assertEqual(second.returncode, 0, second.stderr)
            side = subprocess.run(
                [sys.executable, str(HERE / "harness.py"), "compare-runs", "--work-dir", str(compared),
                 "--before", str(exported / "latency-run.json"), "--after", str(other / "latency-run.json")],
                check=False, capture_output=True, text=True, timeout=60,
            )
            self.assertEqual(side.returncode, 0, side.stderr)
            body = json.loads((compared / "latency-compare.json").read_text(encoding="utf-8"))
            self.assertEqual(body["stages_ms"]["capture"]["delta"]["mean"], 0.0)
            rejected = subprocess.run(
                [sys.executable, str(HERE / "harness.py"), "export-run", "--work-dir", str(exported),
                 "--input", str(hostile), "--warmup", "0"],
                check=False, capture_output=True, text=True, timeout=60,
            )
            self.assertEqual(rejected.returncode, 2, rejected.stderr)
            self.assertFalse((root / "outside.txt").exists())


class HostCompareTests(unittest.TestCase):
    def test_phone_camera_csv_from_the_in_app_slow_motion_test(self):
        # Settings > Compare with original > Slow-motion delay test writes the
        # harness columns first, then informational ones (SlowMoDelay.h
        # photonCsv). Only accepted trials are written. The extra columns,
        # a quoted file name and a manual row with blank frames must not change
        # the numbers.
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "photon-camera.csv"
            path.write_text(
                "trial,camera_fps,frames_from_marker_to_panel,delay_ms,method,video,press_frame,response_frame\n"
                "1,240,15,62.5,video-auto,IMG_0042.MOV,240,255\n"
                "2,240,16,66.667,video-adjusted,\"clip, take 2.mp4\",600,616\n"
                "3,120,9,75,manual,,,\n",
                encoding="utf-8",
            )
            values = host_compare.parse_phone_camera(path)
        self.assertEqual(len(values), 3)
        self.assertAlmostEqual(values[0], 62.5)
        self.assertAlmostEqual(values[1], 16 / 240 * 1000)
        self.assertAlmostEqual(values[2], 75.0)

    def test_presentmon_aliases_drop_na_and_keep_modes(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "presentmon.csv"
            path.write_text(
                "Application,msBetweenPresents,msInPresentAPI,msUntilDisplayed,PresentMode\n"
                "app,5,0.4,8,Hardware: Independent Flip\n"
                "app,9,0.8,NA,Composed: Flip\n",
                encoding="utf-8",
            )
            parsed = host_compare.parse_presentmon(path)
        self.assertEqual(parsed["series"]["frame_time_ms"], [5.0, 9.0])
        self.assertEqual(parsed["series"]["until_displayed_ms"], [8.0])
        self.assertEqual(parsed["present_mode"]["Composed: Flip"], 1)

    def test_side_by_side_quantiles_display_and_fork_stages(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            original = root / "original"
            fork = root / "fork"
            write_host_collection(
                original, [5, 7, 9], ["8", "10", "NA"], [10, 20, 30], [10, 20, 30],
                [(1, 240, 12), (2, 240, 24)], ["Hardware: Independent Flip", "Composed: Flip"],
            )
            write_host_collection(
                fork, [4, 6, 8], ["6", "8", "10"], [11, 21, 31], [12, 22, 32],
                [(1, 240, 12)], ["Hardware: Independent Flip"],
            )
            trace = write_latency_trace(root / "frames.csv", three_capture_sources())
            latency_report = latency.build_latency_run("fork-trace", root, trace, None, None, 0.0, None, None, None)
            latency.write_json(fork / "latency-run.json", latency_report)
            latency.write_json(original / "latency-run.json", latency_report)
            report = host_compare.build_host_compare(original, fork, None, 2560, 1440, 200)
        self.assertEqual(report["schema"], host_compare.SCHEMA)
        self.assertEqual(report["display"]["width"], 2560)
        self.assertEqual(report["display"]["height"], 1440)
        self.assertEqual(report["display"]["refresh_hz"], 200)
        self.assertEqual(report["display"]["refresh_interval_ms"], 5.0)
        self.assertFalse(report["display"]["detected"])
        self.assertFalse(report["changed_driver_settings"])
        frame = report["metrics"]["presentmon_frame_time_ms"]
        self.assertEqual(frame["original"]["mean"], 7.0)
        self.assertEqual(frame["original"]["p95"], 8.8)
        self.assertEqual(frame["original"]["p99"], 8.96)
        self.assertEqual(frame["fork"]["mean"], 6.0)
        self.assertEqual(frame["delta"]["mean"], -1.0)
        displayed = report["metrics"]["presentmon_until_displayed_ms"]
        self.assertEqual(displayed["original"]["samples"], 2)
        self.assertEqual(displayed["original"]["mean"], 9.0)
        self.assertEqual(displayed["original"]["p95"], 9.9)
        self.assertIn("not Veyra present_return", displayed["definition"])
        phone = report["metrics"]["phone_camera_click_to_photon_ms"]
        self.assertEqual(phone["original"]["mean"], 75.0)
        self.assertEqual(phone["original"]["p50"], 75.0)
        self.assertEqual(phone["fork"]["mean"], 50.0)
        self.assertEqual(report["metrics"]["gpu_utilization_percent"]["original"]["p95"], 29.0)
        self.assertEqual(report["metrics"]["process_cpu_percent_of_one_core"]["fork"]["mean"], 22.0)
        self.assertEqual(report["present_mode"]["original"]["Hardware: Independent Flip"], 2)
        self.assertFalse(report["original_stages_ms"]["available"])
        self.assertTrue(report["fork_stages_ms"]["available"])
        self.assertEqual(report["fork_stages_ms"]["stages_ms"]["present_return"]["distribution"]["p50"], 10.0)
        self.assertTrue(report["fork_stages_ms"]["stages_ms"]["present_return"]["not_screen_latency"])
        self.assertTrue(any("original folder was ignored" in note for note in report["notes"]))
        self.assertIn(latency.PRESENT_RETURN_CAVEAT, report["notes"])
        text = host_compare.render_host_markdown(report)
        self.assertIn("2560x1440 @ 200", text)
        self.assertIn("not scanout", text)
        self.assertIn("| delta |", text)

    def test_missing_presentmon_column_is_not_a_zero(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            for name in ("original", "fork"):
                folder = root / name
                folder.mkdir()
                (folder / "presentmon.csv").write_text(
                    "Application,MsBetweenPresents,PresentMode\napp,5,Composed: Flip\n",
                    encoding="utf-8",
                )
            report = host_compare.build_host_compare(root / "original", root / "fork", None, 2560, 1440, 200)
        self.assertEqual(report["metrics"]["presentmon_frame_time_ms"]["original"]["mean"], 5.0)
        self.assertFalse(report["metrics"]["presentmon_until_displayed_ms"]["comparable"])
        self.assertEqual(report["metrics"]["presentmon_until_displayed_ms"]["original"]["samples"], 0)
        self.assertIsNone(report["metrics"]["presentmon_until_displayed_ms"]["original"]["mean"])

    def test_compare_hosts_command(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            write_host_collection(
                root / "original", [5, 7, 9], ["8", "NA", "NA"], [10], [10], [], ["Composed: Flip"],
            )
            write_host_collection(
                root / "fork", [4, 6, 8], ["6", "NA", "NA"], [12], [14], [], ["Composed: Flip"],
            )
            work = root / "out"
            completed = subprocess.run(
                [sys.executable, str(HERE / "harness.py"), "compare-hosts", "--work-dir", str(work),
                 "--original", str(root / "original"), "--fork", str(root / "fork")],
                check=False, capture_output=True, text=True, timeout=60,
            )
            self.assertEqual(completed.returncode, 0, completed.stderr)
            report = json.loads((work / "host-compare.json").read_text(encoding="utf-8"))
            self.assertEqual(report["display"]["refresh_interval_ms"], 5.0)
            self.assertEqual(report["metrics"]["presentmon_frame_time_ms"]["delta"]["p50"], -1.0)
            self.assertFalse(report["fork_stages_ms"]["available"])


    def test_compare_hosts_reads_original_and_fork_inside_the_session_folder(self):
        # The layout compare-veyra.ps1 and Settings > Compare with original write.
        with tempfile.TemporaryDirectory() as directory:
            session = Path(directory) / "2026-12-06_10-00-00"
            write_host_collection(
                session / "original", [5, 7, 9], ["8", "NA", "NA"], [10], [10], [], ["Composed: Flip"],
            )
            write_host_collection(
                session / "fork", [4, 6, 8], ["6", "NA", "NA"], [12], [14], [], ["Composed: Flip"],
            )
            manifest = session / "fork" / host_compare.MANIFEST_FILE
            manifest.write_text(json.dumps({
                "schema": host_compare.COLLECT_SCHEMA, "collector": "veyra-in-app/1", "app": "fork",
                "exe_name": "veyra_qml_ui.exe", "seconds_requested": 60, "changed_driver_settings": False,
                "presentmon_started": True, "notes": ["in-app"],
            }), encoding="utf-8")
            completed = subprocess.run(
                [sys.executable, str(HERE / "harness.py"), "compare-hosts", "--work-dir", str(session)],
                check=False, capture_output=True, text=True, timeout=60,
            )
            self.assertEqual(completed.returncode, 0, completed.stderr)
            report = json.loads((session / "host-compare.json").read_text(encoding="utf-8"))
            self.assertEqual(report["metrics"]["presentmon_frame_time_ms"]["delta"]["p50"], -1.0)
            self.assertEqual(report["apps"]["fork"]["exe_name"], "veyra_qml_ui.exe")
            self.assertEqual(report["apps"]["fork"]["seconds_requested"], 60)
            self.assertTrue((session / "host-compare.md").is_file())

class Lcg:
    """The generator of tests/unit/ImageQualityTests.cpp."""

    def __init__(self, seed):
        self.state = seed & 0xFFFFFFFF

    def next(self):
        self.state = (self.state * 1103515245 + 12345) & 0xFFFFFFFF
        return (self.state >> 16) & 0x7FFF


def lcg_pattern(width, height, seed):
    generator = Lcg(seed)
    out = np.zeros((height, width, 3), np.uint8)
    for y in range(height):
        for x in range(width):
            n = generator.next() % 32
            out[y, x] = ((x * 9 + y * 4 + n) % 256, ((x * x) // 7 + y * 2 + n // 2) % 256, (x * y + 3 * n) % 256)
    return out


def lcg_perturb(image, seed, amplitude):
    generator = Lcg(seed)
    flat = image.astype(np.int32).reshape(-1).copy()
    for i in range(flat.size):
        flat[i] = min(255, max(0, flat[i] + generator.next() % (2 * amplitude + 1) - amplitude))
    return flat.reshape(image.shape).astype(np.uint8)


class ImageCompareTests(unittest.TestCase):
    """image_compare.py against the values ImageQualityTests.cpp checks in C++."""

    def test_same_numbers_as_the_cpp_header(self):
        a = lcg_pattern(64, 48, 7)
        b = lcg_perturb(a, 11, 6)
        s = image_compare.similarity(a, b)
        self.assertAlmostEqual(s["mse_y"], 7.709930584479166, places=9)
        self.assertAlmostEqual(s["ssim_y"], 0.9858394471280744, places=9)
        self.assertAlmostEqual(s["psnr_rgb"], 36.67248634042905, places=9)
        self.assertAlmostEqual(s["changed_percent"], 34.83072916666667, places=9)
        st = image_compare.stats(a)
        self.assertAlmostEqual(st["sharpness"], 6448.405840751625, places=6)
        self.assertAlmostEqual(st["noise"], 11.377683911894529, places=9)
        self.assertAlmostEqual(st["colourfulness"], 139.64544511935418, places=9)
        resized = image_compare.resize_area(a, 40, 30)
        self.assertEqual(int(resized.astype(np.int64).sum()), 437709)

    def test_identical_offset_and_alignment(self):
        a = lcg_pattern(64, 48, 7)
        same = image_compare.similarity(a, a)
        self.assertIsNone(same["psnr_y"])
        self.assertAlmostEqual(same["ssim_y"], 1.0, places=12)
        flat = np.full((32, 32, 3), 100, np.uint8)
        self.assertAlmostEqual(image_compare.similarity(flat, flat + 10)["psnr_y"], 10 * math.log10(65025 / 100), places=4)
        big = lcg_pattern(400, 340, 3)
        dx, dy, score = image_compare.find_shift(image_compare.luma(big[:300, :320]), image_compare.luma(big[5:305, 9:329]))
        self.assertEqual((dx, dy), (-9, -5))
        self.assertAlmostEqual(score, 1.0, places=9)
        pair = image_compare.compare_pair(big[:300, :320], image_compare.resize_area(big[:300, :320], 160, 150))
        self.assertTrue(pair["resized"] and pair["aligned"])
        self.assertEqual(pair["compared_size"], [160, 150])

    def test_verdict_floors(self):
        self.assertEqual(image_compare.verdict("higher", 1.0, 100, 110), -1)
        self.assertEqual(image_compare.verdict("higher", 1.0, 100, 101.5), 0)
        self.assertEqual(image_compare.verdict("higher", 1.0, 100, 110, 0.06, 0.06), 0)
        self.assertEqual(image_compare.verdict("lower", 0.05, 3.0, 2.0), -1)
        self.assertEqual(image_compare.verdict("neutral", 0.5, 100, 150), 0)

    def test_image_quality_command_and_compare_hosts_section(self):
        with tempfile.TemporaryDirectory() as directory:
            session = Path(directory) / "2026-12-07_10-00-00"
            folder = session / image_compare.FOLDER
            folder.mkdir(parents=True)
            base = lcg_pattern(96, 72, 5)
            metrics.write_ppm(folder / "original.ppm", base)
            metrics.write_ppm(folder / "fork.ppm", lcg_perturb(base, 2, 3))
            completed = subprocess.run(
                [sys.executable, str(HERE / "harness.py"), "image-quality", "--work-dir", str(session),
                 "--original", str(folder / "original.ppm"), "--fork", str(folder / "fork.ppm")],
                check=False, capture_output=True, text=True, timeout=60,
            )
            self.assertEqual(completed.returncode, 0, completed.stderr)
            check = json.loads((folder / image_compare.CHECK_FILE).read_text(encoding="utf-8"))
            self.assertEqual(check["schema"], image_compare.CHECK_SCHEMA)
            self.assertTrue(check["aligned"])
            self.assertEqual([row["key"] for row in check["metrics"]][:3], ["sharpness", "edges", "noise"])
            # The app's report, as ImageQualityCompare writes it, lands in host-compare.
            app = dict(check, schema=image_compare.REPORT_SCHEMA, notes=["synthetic"])
            (folder / image_compare.REPORT_FILE).write_text(json.dumps(app), encoding="utf-8")
            self.assertEqual(image_compare.agreement(app, check)["max_relative_difference"], 0.0)
            write_host_collection(session / "original", [5, 7, 9], ["8", "NA", "NA"], [10], [10], [], ["Composed: Flip"])
            write_host_collection(session / "fork", [4, 6, 8], ["6", "NA", "NA"], [12], [14], [], ["Composed: Flip"])
            completed = subprocess.run(
                [sys.executable, str(HERE / "harness.py"), "compare-hosts", "--work-dir", str(session)],
                check=False, capture_output=True, text=True, timeout=60,
            )
            self.assertEqual(completed.returncode, 0, completed.stderr)
            report = json.loads((session / "host-compare.json").read_text(encoding="utf-8"))
            self.assertEqual(report["image_quality"]["schema"], image_compare.REPORT_SCHEMA)
            self.assertIn("## image_quality", (session / "host-compare.md").read_text(encoding="utf-8"))


class CollectorScriptTests(unittest.TestCase):
    def test_windows_script_is_query_only_and_matches_the_csv_contract(self):
        text = (HERE / "collect-compare.ps1").read_text(encoding="utf-8")
        self.assertIn(",".join(host_compare.GPU_COLUMNS), text)
        self.assertIn(",".join(host_compare.CPU_COLUMNS), text)
        self.assertIn(",".join(host_compare.PHONE_COLUMNS), text)
        self.assertIn("--query-gpu=utilization.gpu,utilization.memory,clocks.sm,clocks.mem,memory.used,memory.total,power.draw,temperature.gpu", text)
        self.assertIn("VeyraHostCompare", text)
        self.assertIn("2560", text)
        self.assertIn("200", text)
        self.assertIn("slow-motion", text)
        self.assertIn("not screen latency", text)
        code = "\n".join(line for line in text.splitlines() if not line.lstrip().startswith("#"))
        self.assertNotIn("--restart_as_admin", code)
        self.assertNotIn("-lgc", code)
        self.assertNotIn("-lmc", code)
        self.assertNotIn("persistence-mode", code)
        readme = (HERE / "README.md").read_text(encoding="utf-8")
        self.assertIn(latency.PRESENT_RETURN_CAVEAT, readme)
        self.assertIn("veyra-latency-run/1", readme)
        self.assertIn("veyra-latency-compare/1", readme)
        self.assertIn("veyra-host-compare/1", readme)
        self.assertIn("export-run", readme)
        self.assertIn("compare-runs", readme)
        self.assertIn("compare-hosts", readme)
        self.assertIn("2560", readme)
        self.assertIn("200 Hz", readme)
        self.assertIn("collect-compare.ps1", readme)

    def test_one_command_wrapper_drives_the_collector_and_stays_query_only(self):
        text = (HERE / "compare-veyra.ps1").read_text(encoding="utf-8")
        self.assertIn("collect-compare.ps1", text)
        self.assertIn("Compare with original", text)
        code = "\n".join(line for line in text.splitlines() if not line.lstrip().startswith("#"))
        self.assertIn("App = $App", code)
        self.assertIn("Compare = $true", code)
        for forbidden in ("--restart_as_admin", "-lgc", "-lmc", "persistence-mode", "Stop-Process", "RunAs"):
            self.assertNotIn(forbidden, code)
        readme = (HERE / "README.md").read_text(encoding="utf-8")
        self.assertIn("compare-veyra.ps1", readme)
        self.assertIn("Settings > Compare with original", readme)


if __name__ == "__main__":
    unittest.main(verbosity=2)

