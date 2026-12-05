# SPDX-License-Identifier: GPL-3.0-only
"""Contract tests for the measurement harness. Synthetic data only."""

from __future__ import annotations

import json
import math
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
sys.path.insert(0, str(HERE.parent / "frame_analyzer"))

import harness  # noqa: E402
import metrics  # noqa: E402
import numpy as np  # noqa: E402
import veyra_frame_analyzer as frames  # noqa: E402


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


if __name__ == "__main__":
    unittest.main(verbosity=2)
