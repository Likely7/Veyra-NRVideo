"""CPU-only cases for the physical-refresh scanout acceptance gate."""

from io import StringIO
from pathlib import Path
import runpy
import unittest


gate = runpy.run_path(str(Path(__file__).with_name("ps5-scanout-stress.py")))
FREQUENCY = 10_000_000
BEGIN = 100.0
CUT_SLOT = 360
CUT_PTS = CUT_SLOT * FREQUENCY // 60


def trial(hz, *, scene_change=False, reset=None, verified=False, generated=False,
          hidden=False, sparse=False, clock_disagrees=False, cut_ready=True,
          complete=True):
    scanout = gate["ScanoutLog"]()
    scanout.append(f"# qpcFrequency={FREQUENCY}\n".encode())
    cut = gate["CutEvidence"](frozenset({CUT_PTS}) if verified else frozenset(), complete)
    presents = []
    present_id = 100
    for slot in range(14 * 60):
        is_hidden_slot = slot == CUT_SLOT - 1
        if is_hidden_slot and not hidden:
            continue
        clock = round((BEGIN + slot / 60) * FREQUENCY)
        if clock_disagrees and slot == CUT_SLOT:
            clock -= round(.009 * FREQUENCY)
        call = clock - 20_000
        scanout.append(f"P,{present_id},{call},{call + 1000}\n".encode())
        role = "generated" if slot % 2 else "real"
        scene = (1, 2, 2 if scene_change and slot >= CUT_SLOT else 1)
        source = (slot + 1) // 2 + 1
        pts = round(slot * FREQUENCY / 60)
        presents.append(gate["Present"](call / FREQUENCY, None, None, scene, role,
                                        source, source - 1, source, slot % 2, pts))
        if not is_hidden_slot:
            refresh = 100 + slot * (hz // 60)
            polled = clock + 7_000
            max_gap = 200_000 if sparse and slot == CUT_SLOT else 13_000
            scanout.append(f"S,{present_id},{refresh},{refresh},{clock}\n".encode())
            scanout.append(f"D,{present_id},{refresh},{refresh},{polled},{polled - 4000},{max_gap}\n".encode())
        if slot == CUT_SLOT:
            for event, kind, detail, count in (("FrameReady", "real", 0, 1),
                                               ("Discarded", "generated", 1, 1),
                                               ("Reset", "", *(reset or (0, 0)))):
                if ((event == "FrameReady" and not cut_ready)
                        or (event == "Discarded" and not generated)
                        or (event == "Reset" and reset is None)):
                    continue
                cut.record(dict(event=event, session=scene[0], revision=scene[1], epoch=scene[2],
                                source=source, batch=source, pts=pts, frameKind=kind,
                                host=call - 1_000, detail=detail, count=count), FREQUENCY)
        present_id += 1
    return scanout, presents, cut


def audit(hz, clip, *, strict=True, fps=60):
    scanout, presents, cut = clip
    return gate["analyze_scanout"](scanout.chains, FREQUENCY, BEGIN, BEGIN + 14,
                                   hz, fps, presents, source_fps=59.94,
                                   cut_evidence=cut if strict else None)


class Fixed60GateTests(unittest.TestCase):
    def assert_gate(self, report, status, kind):
        self.assertEqual(report["strict60Cadence"]["verdict"], status)
        self.assertEqual(report["strict60Cadence"]["counts"], {kind: 1})

    def test_one_ordinary_33_ms_interval_fails_on_either_panel(self):
        for hz in (60, 120):
            with self.subTest(hz=hz):
                clip = trial(hz)
                previous = audit(hz, clip, strict=False)
                self.assertIsNone(previous["earlyFailure"])
                self.assertEqual(previous["p99VisibleCadence"]["verdict"], "pass")
                report = audit(hz, clip)
                self.assert_gate(report, "fail", "ordinary")
                self.assertEqual(report["gaps"][0]["refreshDelta"], 2 * (hz // 60))
                self.assertAlmostEqual(report["gaps"][0]["displayClockGapMs"], 33.333, places=2)
                self.assertIn("ordinary", report["earlyFailure"]["rule"])

    def test_verified_cut_requires_successful_reset_and_no_generated_frame(self):
        for hz in (60, 120):
            with self.subTest(hz=hz):
                report = audit(hz, trial(hz, scene_change=True, reset=(3, 1), verified=True))
                self.assert_gate(report, "pass", "proven_cut_omission")
                self.assertTrue(report["gaps"][0]["transition"])
                self.assertIsNone(report["earlyFailure"])
                self.assertAlmostEqual(report["shownIntervalMs"]["max"], 33.333, places=2)
        for mask in ({"reset": (3, 2)}, {"reset": (5, 1)}, {"generated": True}):
            clip = trial(60, **({"scene_change": True, "reset": (3, 1), "verified": True} | mask))
            self.assert_gate(audit(60, clip), "fail", "ordinary")

    def test_epoch_change_without_reset_does_not_exempt_a_hold(self):
        clip = trial(60, scene_change=True, verified=True)
        self.assertTrue(audit(60, clip, strict=False)["gaps"][0]["transition"])
        report = audit(60, clip)
        self.assert_gate(report, "fail", "ordinary")
        self.assertTrue(report["gaps"][0]["generationChanged"])
        self.assertFalse(report["gaps"][0]["transition"])

    def test_missing_cut_or_capture_evidence_does_not_pass(self):
        clip = trial(60, scene_change=True, reset=(3, 1))
        self.assert_gate(audit(60, clip), "inconclusive", "unverified_cut")
        clip = trial(60, scene_change=True, reset=(3, 1), verified=True, cut_ready=False)
        self.assert_gate(audit(60, clip), "inconclusive", "incomplete_trace")
        self.assert_gate(audit(60, trial(60, complete=False)), "inconclusive", "incomplete_trace")

    def test_fixed_120_with_hidden_present_needs_adequate_polling(self):
        report = audit(120, trial(120, hidden=True))
        self.assert_gate(report, "fail", "ordinary")
        self.assertEqual(report["gaps"][0]["presentIdDelta"], 2)
        report = audit(120, trial(120, hidden=True, sparse=True))
        self.assert_gate(report, "inconclusive", "incomplete_scanout")
        self.assertIsNone(report["earlyFailure"])

    def test_counter_and_qpc_must_agree_for_the_long_interval(self):
        report = audit(120, trial(120, clock_disagrees=True))
        self.assertEqual(report["strict60Cadence"]["verdict"], "inconclusive")
        self.assertEqual(report["strict60Cadence"]["counts"].get("ordinary", 0), 0)
        self.assertIn("incomplete_scanout", report["strict60Cadence"]["counts"])

    def test_120_fps_does_not_activate_strict_60(self):
        report = audit(120, trial(120), fps=120)
        self.assertNotIn("strict60Cadence", report)

    def test_fixed_mode_inherits_initial_driver_state_and_checks_in_window_changes(self):
        fixed = ("[display-vrr] known=true active=false displayInVrrMode=false simulated=false "
                 "driver=nvidia refreshHz=120.000")
        active = fixed.replace("active=false", "active=true")
        latency = "[display-latency] refreshHz=120.000 vrrActive=false"
        outside_window = [("10", active)]

        class Log:
            def __init__(self, rows):
                self.text = "".join(f"2026-12-06T13:00:{second}Z {line}\n" for second, line in rows)

            def open(self, **_):
                return StringIO(self.text)

        begin, end = (gate["utc_seconds"](f"2026-12-06T13:00:{s}Z") for s in ("02", "09"))
        case = [("01", fixed), ("03", latency)]
        self.assertTrue(gate["read_capture_log"](Log(case + outside_window), begin, end, 120)
                        ["fixedModeVerifiedForWindow"])
        for events in ([("01", latency)],
                       case + [("06", active), ("08", fixed)],
                       case + [("06", latency.replace("120.000", "60.000")), ("08", latency)]):
            self.assertFalse(gate["read_capture_log"](Log(events), begin, end, 120)
                             ["fixedModeVerifiedForWindow"])


if __name__ == "__main__":
    unittest.main()
