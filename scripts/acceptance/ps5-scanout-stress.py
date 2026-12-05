#!/usr/bin/env python3
"""Verify fixed-refresh PS5 stress runs from DXGI P/S records and the Veyra trace."""

import argparse
from bisect import bisect_left, bisect_right
from collections import Counter, deque
import csv
from dataclasses import dataclass, field
from datetime import datetime
import json
import math
from pathlib import Path
import re
from statistics import median
import sys
import time

from frame_pacing_percentiles import (
    SLIDING_WINDOW_SECONDS,
    SLIDING_WINDOW_STEP_SECONDS,
    sliding_10s_low1_fps,
)


@dataclass(frozen=True, slots=True)
class Shown:
    present_id: int
    refresh: int
    sync_refresh: int
    sync_qpc: int

    def seconds(self, frequency, refresh_hz):
        return self.sync_qpc / frequency - (self.sync_refresh - self.refresh) / refresh_hz


@dataclass(frozen=True, slots=True)
class RefreshObservation:
    shown: Shown
    poll_qpc: int


@dataclass(slots=True)
class Swapchain:
    submits: dict = field(default_factory=dict)
    shown: list = field(default_factory=list)
    observations: dict = field(default_factory=dict)


@dataclass(slots=True)
class ScanoutLog:
    chains: list = field(default_factory=lambda: [Swapchain()])
    frequency: int = 0
    last_present_id: int = 0
    offset: int = 0
    dropped_rows: int = 0

    def poll(self, path):
        with path.open("rb") as stream:
            stream.seek(self.offset)
            for line in stream:
                if not line.endswith(b"\n"):
                    break
                self.offset += len(line)
                self.append(line)
        if not self.frequency:
            raise ValueError("DXGI P/S log has no QPC frequency header")

    def append(self, line):
        if line.startswith(b"# qpcFrequency="):
            self.frequency = int(line.split(b"=", 1)[1])
        elif line.startswith(b"# droppedScanoutRows="):
            self.dropped_rows += int(line.split(b"=", 1)[1])
        values = line.split(b",")
        if values[0] == b"P" and len(values) == 4:
            present_id, before, after = map(int, values[1:])
            if present_id < self.last_present_id:
                self.chains.append(Swapchain())
            self.last_present_id = present_id
            if present_id and 0 < before <= after:
                self.chains[-1].submits[present_id] = before, after
        if values[0] in (b"S", b"O") and len(values) >= 5:
            shown = Shown(*map(int, values[1:5]))
            if shown.present_id and shown.sync_qpc and shown.sync_refresh >= shown.refresh:
                if values[0] == b"S" and shown.sync_refresh - shown.refresh <= 16:
                    self.chains[-1].shown.append(shown)
                elif values[0] == b"O" and len(values) == 6:
                    self.chains[-1].observations[shown.sync_refresh] = RefreshObservation(shown, int(values[5]))

    def discard_before(self, seconds):
        cutoff = seconds * self.frequency
        for chain in self.chains:
            chain.submits = {key: entry for key, entry in chain.submits.items() if entry[1] >= cutoff}
            chain.shown = [sample for sample in chain.shown if sample.sync_qpc >= cutoff]
            chain.observations = {key: obs for key, obs in chain.observations.items()
                                  if obs.shown.sync_qpc >= cutoff}


@dataclass(frozen=True, slots=True)
class Present:
    call: float
    ready: float | None
    deadline: float | None
    scene: tuple
    role: str
    source: int
    source_a: int
    batch: int
    subframe: int
    pts: int
    arrival: float | None = None

    @property
    def identity(self):
        return (*self.scene, self.role, self.source, self.source_a, self.subframe, self.pts)


def refresh_intervals(chains, frequency):
    periods = []
    for chain in chains:
        for left, right in zip(chain.shown, chain.shown[1:]):
            refreshes = right.sync_refresh - left.sync_refresh
            ticks = right.sync_qpc - left.sync_qpc
            if right.present_id > left.present_id and 0 < refreshes <= 120:
                period = ticks * 1000 / (frequency * refreshes)
                if 2 <= period <= 50:
                    periods.append(period)
    return periods


def read_trace(path):
    header, presents, batches, capture_arrivals = {}, [], {}, {}
    with path.open(encoding="utf-8-sig", newline="") as stream:
        line = stream.readline()
        while line.startswith("#"):
            key, _, value = line[1:].strip().partition("=")
            header[key] = value
            line = stream.readline()
        frequency = int(header["host_ticks_per_second"])
        start = int(header["started_host"]) / frequency
        parser = csv.DictReader(stream, fieldnames=line.rstrip().split(","))
        for row in parser:
            if row["event"] not in ("Present", "Ready", "Source", "Gpu", "Drop"):
                continue
            scene = int(row["session"]), int(row["revision"]), int(row["epoch"])
            batch = int(row["batch"])
            host = int(row["host"]) / frequency
            arrival = int(row.get("arrivalHost") or 0) / frequency or None
            if row["event"] == "Present":
                call = int(row.get("presentCallHost") or 0) / frequency
                if call:
                    presents.append(Present(
                        call, int(row["readyHost"]) / frequency or None,
                        int(row["deadlineHost"]) / frequency or None, scene,
                        row["frameKind"] or "unknown", int(row["source"]),
                        int(row["sourceA"]), batch, int(row["detail"]), int(row["pts"]), arrival))
            else:
                buckets = batches.setdefault(row["event"], [])
                stage = row.get("stage")
                if row["event"] == "Source" and stage == "CaptureCard" and arrival is not None:
                    identity = scene, int(row["source"]), int(row["pts"])
                    previous = capture_arrivals.setdefault(identity, arrival)
                    if previous != arrival:
                        capture_arrivals[identity] = None
                if row["event"] == "Gpu" and row.get("gpuFrequency") and int(row["gpuFrequency"]):
                    elapsed = ((int(row["gpuEnd"]) - int(row["gpuBegin"]))
                               * 1000 / int(row["gpuFrequency"]))
                else:
                    elapsed = float(row["ms"])
                buckets.append((host, scene, batch, stage, elapsed))
    presents.sort(key=lambda present: present.call)
    return header, start, presents, batches, capture_arrivals


def align_submits(chain, presents, calls, frequency, first, last):
    matched = {}
    used = set()
    for present_id, (before, after) in sorted(chain.submits.items()):
        if not first - 0.25 <= before / frequency <= last + 0.25:
            continue
        begin = before / frequency
        # Both producers sample QPC immediately before Present(). A unique nearest
        # neighbor is required rather than assuming the trace has one row per P.
        start = bisect_left(calls, begin - 0.001)
        stop = bisect_right(calls, min(after / frequency, begin + 0.001) + 0.0001)
        candidates = sorted((abs(calls[index] - begin), index)
                            for index in range(start, stop) if index not in used)
        if not candidates or candidates[0][0] > 0.001:
            continue
        if len(candidates) > 1 and candidates[1][0] - candidates[0][0] <= 0.0001:
            continue
        distance, index = candidates[0]
        used.add(index)
        matched[present_id] = presents[index], distance * 1000
    return matched


def summarize(values):
    if not values:
        return None
    values = sorted(values)

    def at(fraction):
        return round(values[math.ceil(len(values) * fraction) - 1], 3)

    return {"p05": at(.05), "p50": at(.50), "p95": at(.95), "p99": at(.99),
            "max": round(values[-1], 3), "count": len(values)}


def stamp(present_id, chain, frequency, matched, first):
    call = chain.submits.get(present_id)
    result = {"id": present_id, "callSec": round(call[0] / frequency - first, 6) if call else None}
    joined = matched.get(present_id)
    if joined:
        frame, error = joined
        result.update(role=frame.role, scene=frame.scene, source=frame.source,
                      sourceA=frame.source_a, batch=frame.batch, subframe=frame.subframe,
                      readySec=round(frame.ready - first, 6) if frame.ready is not None else None,
                      deadlineSec=round(frame.deadline - first, 6) if frame.deadline is not None else None,
                      joinErrorMs=round(error, 5))
    return result


def early_failure(gaps, natural_holds=0):
    # A single extra refresh may be a 59.94/60 beat. Require repeated measured
    # holds/omissions in the same neighborhood, excluding identified transitions.
    recent = deque()
    severe = deque()
    stalls = deque()
    for gap in gaps:
        if gap["transition"] or not gap["proved"]:
            continue
        now = gap["endSec"]
        recent.append(now)
        if gap["holdLowerBoundRefreshes"] >= gap["expectedMaxRefreshes"] + 2 or gap["missingLowerBound"]:
            severe.append(now)
        if gap["holdLowerBoundMs"] >= 100:
            stalls.append(now)
        for samples in (recent, severe, stalls):
            while samples and samples[0] < now - 30:
                samples.popleft()
        if gap["holdLowerBoundMs"] >= 250:
            return {"atSec": now, "rule": "a confirmed display hold of at least 250 ms"}
        if len(stalls) >= 2:
            return {"atSec": now, "rule": "two confirmed holds of at least 100 ms in 30 s"}
        if len(severe) >= 3 and severe[-1] - severe[0] >= 2:
            return {"atSec": now, "rule": "three confirmed major overruns or omissions in 30 s"}
        if len(recent) >= 6 + natural_holds and recent[-1] - recent[0] >= 3:
            return {"atSec": now, "rule": f"{len(recent)} confirmed cadence overruns in 30 s"
                    f" with allowance for {natural_holds} capture/display beat holds"}
    return None


def valid_refresh_observation(obs, left, frequency, refresh_hz):
    scheduled = (left.seconds(frequency, refresh_hz)
                 + (obs.shown.sync_refresh - left.refresh) / refresh_hz)
    clock_error = abs(obs.shown.sync_qpc / frequency - scheduled)
    poll_age = (obs.poll_qpc - obs.shown.sync_qpc) / frequency
    return clock_error <= .0025 and 0 <= poll_age <= 2 / refresh_hz


def corroborate_gap(left, right, chain, frequency, refresh_hz):
    points = []
    for refresh in range(left.refresh + 1, right.refresh):
        observation = chain.observations.get(refresh)
        if observation is None or not valid_refresh_observation(observation, left, frequency, refresh_hz):
            continue
        observed = observation.shown
        if not (left.present_id <= observed.present_id < right.present_id
                and left.refresh <= observed.refresh <= refresh):
            continue
        points.append(observed)
    still_left = [point.sync_refresh for point in points
                  if point.present_id == left.present_id and point.refresh == left.refresh]
    intermediate = {point.present_id for point in points if point.present_id > left.present_id}
    open_refreshes = right.refresh - left.refresh - 1 - len(points)
    missing = max(0, right.present_id - left.present_id - 1 - len(intermediate) - open_refreshes)
    hold = max(still_left, default=left.refresh) - left.refresh + 1
    return hold, missing, intermediate, still_left, len(points)


def terminal_hold(chain, frequency, refresh_hz, first, last):
    if not chain.shown:
        return None
    final = chain.shown[-1]
    target_refresh = final.refresh + math.ceil(.25 * refresh_hz)
    observations = [obs for obs in chain.observations.values()
                    if obs.shown.sync_refresh >= target_refresh
                    and first <= obs.shown.sync_qpc / frequency < last]
    if not observations or not chain.submits.get(final.present_id):
        return None
    earliest = min(observations, key=lambda obs: obs.shown.sync_qpc)
    if (earliest.shown.present_id != final.present_id or earliest.shown.refresh != final.refresh
            or not valid_refresh_observation(earliest, final, frequency, refresh_hz)):
        return None
    return {"atSec": round(earliest.shown.sync_qpc / frequency - first, 6),
            "presentId": final.present_id,
            "holdMs": round((earliest.shown.sync_refresh - final.refresh) * 1000 / refresh_hz, 3),
            "rule": "per-refresh evidence confirmed no new frame for at least 250 ms"}


def measured_swapchain(chain, frequency, hz, first, last):
    samples, seen = [], set()
    for sample in chain.shown:
        if not first <= sample.seconds(frequency, hz) < last:
            continue
        if samples and (sample.present_id, sample.refresh) == (samples[-1].present_id, samples[-1].refresh):
            continue
        samples.append(sample)
        seen.add(sample.present_id)
    # An O record with a new present ID is also direct evidence of that frame.
    # Incorporate it even when the corresponding S record is absent.
    initial_count = len(samples)
    for observation in chain.observations.values():
        sample = observation.shown
        if sample.present_id in seen or not first <= sample.seconds(frequency, hz) < last:
            continue
        if not valid_refresh_observation(observation, sample, frequency, hz):
            continue
        samples.append(sample)
        seen.add(sample.present_id)
    if len(samples) > initial_count:
        samples.sort(key=lambda sample: sample.seconds(frequency, hz))
    return Swapchain(chain.submits, samples, chain.observations), len(samples) - initial_count


def gap_timing(right_frame, expected):
    call = right_frame["callSec"]
    ready = right_frame.get("readySec")
    call_error = round((call - expected) * 1000, 3) if call is not None else None
    ready_error = round((ready - expected) * 1000, 3) if ready is not None else None
    if ready_error is not None and ready_error > 0:
        stage = "GPU ready observed after expected refresh"
    elif call_error is not None and call_error > 0:
        stage = "Present called after expected refresh"
    elif call_error is not None:
        stage = "Present called by expected refresh"
    else:
        stage = "Present timing unavailable"
    return {"expectedRefreshSec": round(expected, 6), "presentCallRelativeToRefreshMs": call_error,
            "gpuReadyRelativeToRefreshMs": ready_error, "nextPresentTiming": stage}


def visible_p99_gate(timed_intervals, hz, fps, trustworthy):
    worst, full = sliding_10s_low1_fps(timed_intervals, require_full_window=True)
    target = next((nominal for nominal in (60, 120) if abs(fps - nominal) <= .15 and hz % nominal == 0), None)
    minimum = {60: 55, 120: 110}.get(target)
    if minimum is None:
        verdict = "not_applicable"
    elif worst is None or not trustworthy:
        verdict = "insufficient_evidence"
    else:
        verdict = "pass" if worst >= minimum else "fail"
    return {"worstWindowLowFps": round(worst, 3) if worst is not None else None,
            "fullWindowLowFps": round(full, 3) if full is not None else None,
            "minimumFps": minimum, "windowSeconds": SLIDING_WINDOW_SECONDS,
            "stepSeconds": SLIDING_WINDOW_STEP_SECONDS, "verdict": verdict}


def analyze_scanout(chains, frequency, first, last, hz, fps, trace=(), frames_path=None,
                    capture_arrivals=None, source_fps=None):
    # Restrict refresh estimation to the active measurement, so startup and
    # a last-minute mode change cannot stand in for the tested monitor.
    measured = [measured_swapchain(chain, frequency, hz, first, last) for chain in chains]
    measured_chains = [chain for chain, _ in measured]
    periods = refresh_intervals(measured_chains, frequency)
    if len(periods) < 10:
        raise ValueError("insufficient DXGI displayed-frame statistics in the window")
    refresh_hz = 1000 / median(periods)
    target_ratio = refresh_hz / fps
    max_normal = max(1, math.ceil(target_ratio - 0.005))
    # On the checked 60 -> 30 capture recipe, 59.94 Hz input followed
    # by 2x/4x produces 59.94/119.88 fps. Measure the source rate in
    # preflight. Account for the resulting single-refresh beats only
    # in the overrun burst rule. Missed IDs and 3+ holds stay hard failures.
    natural_holds = (math.ceil(30 * max(0, refresh_hz - fps * source_fps / 60))
                     if source_fps and 59.9 <= source_fps <= 60.1
                     and abs(target_ratio - 1) < .005 else 0)
    hist, shown_roles, missing_roles, submitted_roles = Counter(), Counter(), Counter(), Counter()
    confirmed_missing_roles = Counter()
    single_id_gap_stages, single_id_gap_roles = Counter(), Counter()
    shown_ids, submit_ids = set(), set()
    role_identities, submitted_identities = Counter(), Counter()
    gaps, timed_intervals, age_ms, ready_to_call_ms = [], [], [], []
    capture_latency, real_latency_missing, real_arrival_disagreements = [], 0, 0
    capture_arrivals = capture_arrivals or {}
    trace_calls = [present.call for present in trace]
    bounds, breaks, pairs, p_gaps, skips_min, refresh_skips_min = [], 0, 0, 0, 0, 0
    skipped_in_scene, shown_with_submit, observation_count = 0, 0, 0
    frame_writer = None
    if frames_path:
        frame_writer = frames_path.open("w", encoding="utf-8", newline="")
        columns = ("offsetSeconds", "swapchain", "presentId", "refreshCount", "refreshDelta",
                   "presentIdDelta", "intervalMs", "role", "session", "revision", "epoch",
                   "source", "sourceA", "subframe", "pts", "callOffsetSeconds", "readyOffsetSeconds",
                   "captureCallbackOffsetSeconds", "captureCallbackToShownMs")
        writer = csv.writer(frame_writer)
        writer.writerow(columns)
    try:
        for chain_id, chain in enumerate(measured_chains):
            times = [sample.seconds(frequency, refresh_hz) for sample in chain.shown]
            if not times:
                continue
            bounds.extend((min(times), max(times)))
            observation_count += sum(first <= obs.shown.sync_qpc / frequency < last
                                     for obs in chain.observations.values())
            matched = align_submits(chain, trace, trace_calls, frequency, first, last)
            role_age = {}
            for present_id, (before, _) in chain.submits.items():
                if first <= before / frequency < last:
                    submit_ids.add((chain_id, present_id))
                    if present_id in matched:
                        frame = matched[present_id][0]
                        submitted_roles[frame.role] += 1
                        submitted_identities[frame.identity] += 1
            for index, (right, timestamp) in enumerate(zip(chain.shown, times)):
                shown_key = (chain_id, right.present_id)
                present = matched.get(right.present_id)
                frame = present[0] if present else None
                real_capture = None
                if shown_key not in shown_ids:
                    shown_ids.add(shown_key)
                    shown_with_submit += right.present_id in chain.submits
                    if frame:
                        shown_roles[frame.role] += 1
                        role_identities[frame.identity] += 1
                        role_age[frame.call] = (timestamp - frame.call) * 1000
                        if frame.ready is not None:
                            ready_to_call_ms.append((frame.call - frame.ready) * 1000)
                        if frame.role == "real":
                            real_capture = capture_arrivals.get((frame.scene, frame.source, frame.pts))
                            if real_capture is not None and real_capture <= min(frame.call, timestamp):
                                capture_latency.append((timestamp - real_capture) * 1000)
                                if frame.arrival is not None and abs(frame.arrival - real_capture) > .000001:
                                    real_arrival_disagreements += 1
                            else:
                                real_capture = None
                                real_latency_missing += 1
                delta_p = delta_r = 0
                if index:
                    left = chain.shown[index - 1]
                    timestamp_left = times[index - 1]
                    delta_p = right.present_id - left.present_id
                    delta_r = right.refresh - left.refresh
                    if delta_p <= 0 or delta_r <= 0 or timestamp <= timestamp_left:
                        breaks += 1
                        delta_p = delta_r = 0
                if frame_writer:
                    writer.writerow((round(timestamp - first, 6), chain_id, right.present_id,
                                     right.refresh, delta_r or "", delta_p or "",
                                     round(delta_r * 1000 / refresh_hz, 3) if delta_r else "",
                                     frame.role if frame else "", *(frame.scene if frame else ("", "", "")),
                                     frame.source if frame else "", frame.source_a if frame else "",
                                     frame.subframe if frame else "", frame.pts if frame else "",
                                     round(frame.call - first, 6) if frame else "",
                                     round(frame.ready - first, 6) if frame and frame.ready is not None else "",
                                     round(real_capture - first, 6) if real_capture is not None else "",
                                     round((timestamp - real_capture) * 1000, 3) if real_capture is not None else ""))
                if not delta_r:
                    continue
                pairs += 1
                hist[delta_r] += 1
                timed_intervals.append((timestamp, delta_r * 1000 / refresh_hz))
                if delta_p == 1 and delta_r <= max_normal:
                    continue
                if delta_p > 4096 or delta_r > 4096:
                    breaks += 1
                    continue
                intermediate = range(left.present_id + 1, right.present_id)
                p_complete = all(present_id in chain.submits
                                 for present_id in range(left.present_id, right.present_id + 1))
                # DXGI polling can miss intermediate observations. Bound the actual
                # hold by the available slots and by the earliest possible next call.
                hold_min = math.ceil(delta_r / min(delta_p, delta_r))
                if p_complete:
                    first_next_call = min(chain.submits[present_id][0]
                                          for present_id in range(left.present_id + 1, right.present_id + 1))
                    earliest_slot = math.ceil((first_next_call / frequency - timestamp_left - .0015)
                                              * refresh_hz)
                    hold_min = min(delta_r, max(hold_min, earliest_slot))
                slot_missing = max(0, delta_p - delta_r) if p_complete else 0
                refresh_hold, refresh_missing, recovered, left_refreshes, refresh_samples = corroborate_gap(
                    left, right, chain, frequency, refresh_hz)
                if not p_complete or refresh_missing <= slot_missing:
                    refresh_missing = 0
                hold_min = max(hold_min, refresh_hold)
                missing_min = max(slot_missing, refresh_missing)
                p_gaps += delta_p - 1
                skips_min += slot_missing
                refresh_skips_min += refresh_missing
                left_match = matched.get(left.present_id)
                transition = bool(left_match and frame and left_match[0].scene != frame.scene)
                if not transition:
                    skipped_in_scene += missing_min
                if delta_r <= max_normal and not missing_min:
                    continue
                hidden = [stamp(present_id, chain, frequency, matched, first)
                          for present_id in intermediate if present_id not in recovered] if p_complete else []
                if not transition:
                    roles = Counter(item.get("role", "unmatched") for item in hidden)
                    missing_roles.update(roles)
                    for role, count in roles.items():
                        guaranteed = missing_min - (len(hidden) - count)
                        if guaranteed > 0:
                            confirmed_missing_roles[role] += guaranteed
                first_shown = stamp(left.present_id, chain, frequency, matched, first)
                last_shown = stamp(right.present_id, chain, frequency, matched, first)
                timing = None
                if delta_p == 1:
                    timing = gap_timing(last_shown, timestamp_left - first + max_normal / refresh_hz)
                    if p_complete and not transition and hold_min > max_normal:
                        single_id_gap_stages[timing["nextPresentTiming"]] += 1
                        role_pair = f"{first_shown.get('role', 'unmatched')} to {last_shown.get('role', 'unmatched')}"
                        single_id_gap_roles[role_pair] += 1
                gaps.append({
                    "startSec": round(timestamp_left - first, 6),
                    "endSec": round(timestamp - first, 6),
                    "refreshDelta": delta_r,
                    "presentIdDelta": delta_p,
                    "expectedMaxRefreshes": max_normal,
                    "holdLowerBoundRefreshes": hold_min,
                    "holdLowerBoundMs": round(hold_min * 1000 / refresh_hz, 3),
                    "missingLowerBound": missing_min,
                    "missingBySlotCapacityLowerBound": slot_missing,
                    "missingByRefreshObservationsLowerBound": refresh_missing,
                    "refreshObservationsBetween": refresh_samples,
                    "sameLeftPresentObservedAtRefresh": left_refreshes,
                    "intermediateIdsRecoveredFromRefreshObservations": sorted(recovered),
                    "proved": bool(p_complete and (hold_min > max_normal or missing_min)),
                    "transition": transition,
                    "contiguousPresentLedger": p_complete,
                    "firstShown": first_shown,
                    "lastShown": last_shown,
                    "singleIdGapTiming": timing,
                    "intermediateSubmitsUnobserved": hidden,
                })
            age_ms.extend(role_age.values())
    finally:
        if frame_writer:
            frame_writer.close()
    if not timed_intervals:
        raise ValueError("no monotonic DXGI display intervals in the window")
    gaps.sort(key=lambda gap: gap["endSec"])
    timed_intervals.sort()
    intervals = sorted(milliseconds for _, milliseconds in timed_intervals)
    slow_count = max(1, math.ceil(len(intervals) * .01))
    span = max(bounds) - min(bounds) if bounds else 0
    active_chains = sum(bool(chain.shown) for chain in measured_chains)
    physical_window = active_chains == 1 and breaks == 0 and abs(refresh_hz - hz) <= .5
    p99_cadence = visible_p99_gate(timed_intervals, hz, fps, physical_window)
    confirmed_multi_holds = [gap for gap in gaps if gap["proved"] and not gap["transition"]
                             and gap["holdLowerBoundRefreshes"] >= 3]
    if abs(fps - hz) > .15:
        multi_hold_verdict = "not_applicable"
    elif not physical_window:
        multi_hold_verdict = "insufficient_evidence"
    else:
        multi_hold_verdict = "fail" if confirmed_multi_holds else "pass"
    heavy_unresolved = sum(gap["refreshDelta"] >= max_normal + 2 and
                           not gap["transition"] and not gap["proved"] for gap in gaps)
    tail_hold = terminal_hold(measured_chains[-1], frequency, refresh_hz, first, last)
    return {
        "measurement": "IDXGISwapChain frame-presentation statistics with QPC and Present ledger",
        "refreshHz": round(refresh_hz, 5),
        "refreshPeriodMs": summarize(periods),
        "expectedMaxRefreshSteps": max_normal,
        "windowSeconds": round(last - first, 6),
        "observedSpanSeconds": round(span, 6),
        "unobservedEdgeSeconds": round(max(0, last - first - span), 6),
        "swapchains": active_chains,
        "counterBreaks": breaks,
        "pairs": pairs,
        "shown": len(shown_ids),
        "observedFps": round(pairs / span, 4) if span else None,
        "shownIntervalMs": summarize(intervals),
        "observedOnePercentLowFps": round(1000 * slow_count / sum(intervals[-slow_count:]), 3),
        "p99VisibleCadence": p99_cadence,
        "sameFrequencyMultiRefreshHoldGate": {
            "lowerBoundRefreshThreshold": 3,
            "confirmedSteadyHolds": len(confirmed_multi_holds),
            "confirmedHoldLowerBoundHistogram": dict(sorted(Counter(
                gap["holdLowerBoundRefreshes"] for gap in confirmed_multi_holds).items())),
            "firstEndSec": confirmed_multi_holds[0]["endSec"] if confirmed_multi_holds else None,
            "verdict": multi_hold_verdict,
        },
        "refreshStepHistogram": dict(sorted(hist.items())),
        "submitted": len(submit_ids),
        "submittedFps": round(len(submit_ids) / (last - first), 4),
        "shownWithPresentLedger": shown_with_submit,
        "shownMatchedRoles": dict(shown_roles),
        "submittedMatchedRoles": dict(submitted_roles),
        "repeatedShownTraceIdentities": sum(role_identities.values()) - len(role_identities),
        "repeatedSubmittedTraceIdentities": sum(submitted_identities.values()) - len(submitted_identities),
        "repeatedShownTraceIdentitiesByRole": repeated_by_role(role_identities),
        "repeatedSubmittedTraceIdentitiesByRole": repeated_by_role(submitted_identities),
        "duplicatePixelsMeasured": False,
        "presentToShownMs": summarize(age_ms),
        "realCaptureCallbackToShownMs": summarize(capture_latency),
        "realCaptureArrivalEvidenceMissing": real_latency_missing,
        "realCapturePresentArrivalDisagreements": real_arrival_disagreements,
        "readyToPresentCallMs": summarize(ready_to_call_ms),
        "unobservedIdsBetweenSamples": p_gaps,
        "unobservedRolesInLongGaps": dict(missing_roles),
        "confirmedMissingRolesLowerBound": dict(confirmed_missing_roles),
        "refreshObservationCount": observation_count,
        "refreshObservationCoverage": round(observation_count / (span * refresh_hz), 5) if span else None,
        "shownFramesRecoveredFromRefreshObservations": sum(count for _, count in measured),
        "slotCapacityMissingLowerBound": skips_min,
        "refreshObservationMissingLowerBound": refresh_skips_min,
        "steadyMissingLowerBound": skipped_in_scene,
        "continuedLongGapsWithoutProof": heavy_unresolved,
        "transitionGaps": sum(gap["transition"] for gap in gaps),
        "confirmedCadenceOverruns": sum(gap["proved"] and not gap["transition"] for gap in gaps),
        "confirmedSingleIdGapTiming": dict(single_id_gap_stages),
        "confirmedSingleIdGapRoleTransitions": dict(single_id_gap_roles),
        "earlyFailure": early_failure(gaps, natural_holds) or tail_hold,
        "preflightCaptureFps": source_fps,
        "naturalSingleRefreshHoldsPer30Seconds": natural_holds,
        "gaps": gaps,
    }


def repeated_by_role(identities):
    repeated = Counter()
    for identity, count in identities.items():
        if count > 1:
            repeated[identity[3]] += count - 1
    return dict(repeated)


def utc_seconds(text):
    value = datetime.fromisoformat(text.replace("Z", "+00:00"))
    if value.tzinfo is None:
        raise ValueError("measurement timestamp requires a UTC offset")
    return value.timestamp()


def read_capture_log(path, begin, end):
    capture_selection = ""
    input_color = ""
    refresh, vrr, callbacks, metrics, failures = [], [], [], {}, []
    first_counts = last_counts = None
    counters = ("received", "processed", "dropped", "displaySubmits", "expiredGenerated",
                "generated", "historyResets", "presentationSkippedGenerated", "slotWaits")
    connection_changes = 0
    with path.open(encoding="utf-8-sig", errors="replace") as stream:
        for line in stream:
            if "[capture-ui] connect " in line:
                capture_selection = line.strip()
            if "[capture-color] HDR input " in line:
                input_color = line.strip()
            if "[display-refresh] monitor refresh=" in line:
                refresh.append(float(line.split("monitor refresh=", 1)[1].split()[0]))
            if "[display-vrr]" in line and "simulated=" in line:
                vrr.append(line.strip())
            if not line.startswith("20"):
                continue
            device_error = any(marker in line.lower() for marker in ("device lost", "device removed", "device reset"))
            if not device_error and not any(marker in line for marker in ("[capture-timing]", "[capture-ui]")):
                continue
            try:
                at = utc_seconds(line.split(" ", 1)[0])
            except ValueError:
                continue
            if not begin <= at <= end:
                continue
            if "[capture-timing]" in line:
                fields = dict(re.findall(r"(\w+)=([0-9]+(?:\.[0-9]+)?)", line))
                for key, value in fields.items():
                    if key == "callbackFps":
                        callbacks.append(float(value))
                    if key.endswith("Ms"):
                        metrics.setdefault(key, []).append(float(value))
                counts = {key: int(fields[key]) for key in counters if key in fields}
                counts["revision"] = int(fields.get("revision", "0"))
                last_counts = (at, counts)
                if first_counts is None:
                    first_counts = last_counts
            elif "[capture-ui] connect " in line or "[capture-ui] disconnect" in line:
                connection_changes += 1
            elif device_error:
                failures.append(line.strip())
    deltas = None
    if first_counts and last_counts and first_counts[1]["revision"] == last_counts[1]["revision"]:
        deltas = {key: last_counts[1][key] - first_counts[1][key] for key in counters
                  if key in first_counts[1] and key in last_counts[1]
                  and last_counts[1][key] >= first_counts[1][key]}
        deltas["coveredSeconds"] = round(last_counts[0] - first_counts[0], 3)
    return {"selection": capture_selection, "inputColor": input_color or None,
            "refreshModeHz": refresh, "vrrLast": vrr[-1] if vrr else None,
            "callbackFps": summarize(callbacks), "connectionChanges": connection_changes,
            "captureTiming": {name: summarize(values) for name, values in metrics.items()},
            "captureCounterDeltas": deltas,
            "deviceErrors": failures}


def gpu_samples(path, begin, end, target, band):
    with path.open(encoding="utf-8-sig", newline="") as stream:
        reader = csv.DictReader(stream, skipinitialspace=True)
        samples = []
        other_metrics = {key: [] for key in ("temp_c", "encoder_pct", "decoder_pct",
                                              "vram_mib", "power_w", "sm_mhz")}
        for row in reader:
            at = utc_seconds(row["utc"])
            if begin <= at <= end:
                samples.append((at, float(row["gpu_pct"])))
                for key, values in other_metrics.items():
                    try:
                        values.append(float(row.get(key, "")))
                    except ValueError:
                        continue
    samples.sort()
    values = [value for _, value in samples]
    timestamps = [begin, *(at for at, _ in samples), end]
    max_sample_gap = max(b - a for a, b in zip(timestamps, timestamps[1:]))
    in_band = sum(abs(value - target) <= band * 2 for value in values) / max(1, len(values))
    return {"utilizationPercent": summarize(values), "targetPercent": target, "medianTolerance": band,
            "telemetry": {key: summarize(values) for key, values in other_metrics.items()},
            "shareWithinTwiceTolerance": round(in_band, 4), "maxSampleGapSeconds": round(max_sample_gap, 3),
            "passes": bool(values and abs(median(values) - target) <= band and in_band >= .8
                           and max_sample_gap <= 15)}


def trace_profile(batches, first, last):
    groups = {}
    source_count = ready_count = drop_count = 0
    for event, entries in batches.items():
        for at, _, _, stage, elapsed in entries:
            if not first <= at < last:
                continue
            if event == "Source":
                source_count += 1
            elif event == "Ready":
                ready_count += 1
                groups.setdefault("Ready", []).append(elapsed)
            elif event == "Drop":
                drop_count += 1
            elif event == "Gpu" and elapsed >= 0:
                groups.setdefault(stage or "Unknown GPU stage", []).append(elapsed)
    return {"sourceRows": source_count, "readyRows": ready_count, "dropRows": drop_count,
            "stageMs": {stage: summarize(values) for stage, values in groups.items()}}


def verdict(result, args):
    evidence, faults = [], []
    display, capture, gpu = result["dxgi"], result["capture"], result["gpu"]
    target_refresh = args.hz
    if abs(display["refreshHz"] - target_refresh) > .5:
        evidence.append("DXGI refresh disagrees with the named physical test mode")
    if not capture or not any(abs(value - target_refresh) <= .5 for value in capture["refreshModeHz"]):
        evidence.append("the window's monitor refresh was not verified by the application")
    if not capture or not capture["vrrLast"] or not all(
            term in capture["vrrLast"] for term in ("active=false", "simulated=false")):
        evidence.append("the application did not verify fixed physical refresh without simulation")
    if not capture or not all(term in capture["selection"] for term in ("3840", "2160", "P010", "60.000")):
        evidence.append("the application did not verify 4K60 P010 capture")
    if not capture or not capture["callbackFps"] or capture["callbackFps"]["p05"] < 55:
        evidence.append("4K60 capture callbacks were not sustained")
    if capture and (capture["connectionChanges"] or capture["deviceErrors"]):
        faults.append("capture connection or GPU device failed during measurement")
    if result["testProcess"].get("forced_close") or result["testProcess"].get("exit_code") not in (None, 0):
        faults.append("the test process did not exit cleanly")
    if display["windowSeconds"] + .001 < args.seconds:
        evidence.append("measurement window shorter than the required continuous duration")
    if display["unobservedEdgeSeconds"] > .25 or display["counterBreaks"] or display["swapchains"] != 1:
        evidence.append("display sample window was incomplete or the swapchain changed")
    if not result["traceFinalized"] or result["traceDropped"] or result.get("scanoutRowsDropped"):
        evidence.append("the frame trace is incomplete")
    if sum(display["shownMatchedRoles"].values()) < .98 * display["shown"]:
        evidence.append("fewer than 98% of observed displayed frames matched the trace")
    if display["shownWithPresentLedger"] < .98 * display["shown"]:
        evidence.append("fewer than 98% of observed displayed frames matched the Present ledger")
    if args.gpu_target is not None and (not gpu or not gpu["passes"]):
        evidence.append("the observed GPU samples did not reach the specified load tier")
    if not any(role == "generated" and count for role, count in display["shownMatchedRoles"].items()):
        evidence.append("the measured window did not verify displayed VFG frames")
    if display["earlyFailure"]:
        faults.append(display["earlyFailure"]["rule"])
    p99_verdict = display["p99VisibleCadence"]["verdict"]
    if p99_verdict == "fail":
        faults.append("worst 10-second p99 display FPS did not meet the fixed-refresh threshold")
    elif p99_verdict == "insufficient_evidence":
        evidence.append("a complete physical 10-second p99 display window was unavailable")
    multi_hold_verdict = display["sameFrequencyMultiRefreshHoldGate"]["verdict"]
    if multi_hold_verdict == "fail":
        faults.append("same-refresh output had a confirmed steady hold lasting at least three refreshes")
    elif multi_hold_verdict == "insufficient_evidence":
        evidence.append("the physical same-refresh hold window was unavailable")
    if display["steadyMissingLowerBound"]:
        faults.append("display slot capacity or per-refresh observations confirmed missing Present IDs")
    if display["observedFps"] is None or display["observedFps"] < .97 * min(args.output_fps, display["refreshHz"]):
        faults.append("observed display FPS is below 97% of the test target")
    if display["repeatedShownTraceIdentities"]:
        faults.append("the same frame trace identity was observed more than once")
    if display["continuedLongGapsWithoutProof"] >= 3:
        evidence.append("long observation gaps need corroboration where DXGI polling can hide an intermediate frame")
    if args.gpu_target is None:
        evidence.append("GPU tier was not specified")
    # A cadence failure needs valid timing evidence for this test condition.
    mode_valid = abs(display["refreshHz"] - target_refresh) <= .5 and not display["counterBreaks"]
    status = "fail" if faults and mode_valid else "inconclusive" if evidence or faults else "pass"
    return {"status": status, "faults": faults, "evidenceGaps": evidence}


def analyze(args):
    receipt = json.loads(args.run.read_text(encoding="utf-8-sig"))
    begin, end = (utc_seconds(receipt[key]) for key in ("start_utc", "end_utc"))
    if begin >= end:
        raise ValueError("measurement start must precede end")
    header, trace_start, presents, batches, arrivals = read_trace(args.trace)
    wall_start = int(header["started_utc_ms"]) / 1000
    scanout = ScanoutLog()
    scanout.poll(args.scanout)
    if {"start_qpc", "end_qpc", "qpc_frequency"} <= receipt.keys():
        if receipt["qpc_frequency"] != scanout.frequency:
            raise ValueError("receipt and DXGI log disagree on the QPC frequency")
        first, last = (receipt[key] / scanout.frequency for key in ("start_qpc", "end_qpc"))
    else:
        first, last = trace_start + begin - wall_start, trace_start + end - wall_start
    if args.frames:
        args.frames.parent.mkdir(parents=True, exist_ok=True)
    capture_log = args.capture_log or Path(receipt.get("log") or args.run.with_name("veyra-qml.log"))
    nvml = args.nvml or args.run.with_name("nvml.csv")
    result = {
        "requested": {"refreshHz": args.hz, "outputFps": args.output_fps,
                      "minutes": args.seconds / 60, "gpuPercent": args.gpu_target},
        "traceFinalized": header.get("finalized") == "1",
        "traceDropped": int(header.get("dropped", "0")),
        "scanoutRowsDropped": scanout.dropped_rows,
        "testProcess": {name: receipt[name] for name in ("state", "exit_code", "forced_close", "watch_exit_code")
                        if name in receipt},
        "earlyGpuLoadCheck": receipt.get("load_check"),
        "trace": trace_profile(batches, first, last),
        "dxgi": analyze_scanout(scanout.chains, scanout.frequency, first, last, args.hz,
                                args.output_fps, presents, args.frames, arrivals,
                                source_fps=receipt.get("preflight_source_fps")),
        "capture": read_capture_log(capture_log, begin, end) if capture_log.exists() else None,
        "gpu": gpu_samples(nvml, begin, end, args.gpu_target, args.gpu_band)
        if args.gpu_target is not None and nvml.exists() else None,
    }
    result["verdict"] = verdict(result, args)
    result["continuous15MinuteAcceptance"] = (result["verdict"]["status"] == "pass"
                                                 and result["dxgi"]["windowSeconds"] >= 899.999)
    return result


def watch(args):
    deadline = time.monotonic() + args.seconds + args.warmup + args.wait_for_log
    scanout = ScanoutLog()
    last_error = None
    result = first = latest_sample = None
    last_advance = time.monotonic()
    while time.monotonic() < deadline:
        try:
            scanout.poll(args.scanout)
            frequency = scanout.frequency
            observed_chains = [chain for chain in scanout.chains if chain.shown]
            if not observed_chains:
                raise ValueError("waiting for DXGI displayed-frame samples")
            if first is None:
                first = (args.begin_qpc / frequency if args.begin_qpc is not None
                         else observed_chains[0].shown[0].seconds(frequency, args.hz) + args.warmup)
            sample = observed_chains[-1].shown[-1]
            last = sample.seconds(frequency, args.hz) + .001
            last_refresh_qpc = max((obs.shown.sync_qpc for obs in observed_chains[-1].observations.values()),
                                   default=0)
            last = max(last, last_refresh_qpc / frequency + .001)
            if latest_sample != sample:
                latest_sample = sample
                last_advance = time.monotonic()
            elif last > first and time.monotonic() - last_advance > 20:
                return {"status": "inconclusive", "reason": "DXGI P/S samples stopped advancing for 20 s",
                        "dxgi": result}
            recent = max(first, last - 40)
            scanout.discard_before(recent - .25)
            result = analyze_scanout(scanout.chains, frequency, recent, last, args.hz, args.output_fps,
                                     source_fps=args.source_fps)
            result["windowStartSinceBeginSeconds"] = round(recent - first, 6)
            if abs(result["refreshHz"] - args.hz) > .5 or result["counterBreaks"] or result["swapchains"] != 1:
                raise ValueError("refresh or swapchain changed; restart measurement after the transition")
            if result["earlyFailure"] or result["sameFrequencyMultiRefreshHoldGate"]["verdict"] == "fail":
                return {"status": "early_failure", "dxgi": result}
            if last - first >= args.seconds:
                return {"status": "observed_duration", "dxgi": result}
            last_error = None
        except (OSError, ValueError) as exc:
            last_error = str(exc)
        time.sleep(args.poll)
    return {"status": "inconclusive", "reason": last_error or "measurement window incomplete", "dxgi": result}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    modes = parser.add_subparsers(dest="mode", required=True)
    for mode in ("analyze", "watch"):
        command = modes.add_parser(mode)
        command.add_argument("--scanout", type=Path, required=True)
        command.add_argument("--hz", type=int, choices=(60, 120), required=True)
        command.add_argument("--output-fps", type=float, required=True, help="target visible frame rate")
        command.add_argument("--out", type=Path, required=True)
        command.add_argument("--seconds", type=float, default=900, help="required measured duration")
        if mode == "analyze":
            command.add_argument("--trace", type=Path, required=True, help="diagnostic/raw/trace.csv")
            command.add_argument("--run", type=Path, required=True, help="receipt with start_utc and end_utc")
            command.add_argument("--capture-log", type=Path)
            command.add_argument("--nvml", type=Path)
            command.add_argument("--gpu-target", type=int, choices=(30, 50, 80))
            command.add_argument("--gpu-band", type=float, default=7)
            command.add_argument("--frames", type=Path, help="optional per-observed-frame CSV")
        else:
            command.add_argument("--source-fps", type=float, help="measured 4K60 capture preflight rate")
            command.add_argument("--begin-qpc", type=int, help="actual test start QPC ticks after preflight")
            command.add_argument("--warmup", type=float, default=20, help="if --begin-qpc was omitted")
            command.add_argument("--poll", type=float, default=5)
            command.add_argument("--wait-for-log", type=float, default=40)
    args = parser.parse_args()
    if not 0 < args.output_fps <= args.hz or args.seconds <= 0:
        parser.error("require 0 < output-fps <= physical refresh and a positive duration")
    if args.mode == "watch" and (not 1 <= args.poll <= 30 or args.warmup < 0 or args.wait_for_log < 0):
        parser.error("require poll 1..30 s and nonnegative warmup and wait-for-log")
    try:
        result = analyze(args) if args.mode == "analyze" else watch(args)
    except (OSError, ValueError, KeyError) as exc:
        result = {"status": "inconclusive", "reason": str(exc)}
    status = result.get("status") or result["verdict"]["status"]
    args.out.parent.mkdir(parents=True, exist_ok=True)
    args.out.write_text(json.dumps(result, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    print(f"{status} {args.out}")
    return 0 if status in ("pass", "observed_duration") else 2 if status in ("fail", "early_failure") else 3


if __name__ == "__main__":
    sys.exit(main())
