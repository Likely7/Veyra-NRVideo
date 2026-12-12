"""Print anonymous DXGI scanout statistics for one live replay evidence folder.

Run the replay with VEYRA_VERBOSE_FRAME_LOGS=1 and VEYRA_TEST_SCANOUT_LOG
pointing to scanout.csv in that folder. No path or hardware identifier is
printed. Keep original traces private. This is not an HDMI latency test.
"""
import argparse
from bisect import bisect_left
import importlib.util
import json
from pathlib import Path
import re
from statistics import median

spec = importlib.util.spec_from_file_location(
    "pacing_gate", Path(__file__).with_name("frame-pacing-60hz-gate.py")
)
gate = importlib.util.module_from_spec(spec)
spec.loader.exec_module(gate)


def arrival_latency(log, frequency, presents, scanouts, warmup):
    """Match a single Present inside each host interval, then join by PresentCount."""
    ticks = [(b[3] - a[3]) / (b[2] - a[2]) for a, b in zip(scanouts, scanouts[1:])
             if b[2] > a[2] and b[3] > a[3]]
    if not ticks or not presents:
        return {}
    period = median(ticks)
    seen = {}
    for pid, refresh, sync, clock in scanouts:
        delta = sync - refresh
        seen[pid] = clock - delta * period if 0 <= delta <= 16 else clock
    begin = next(iter(seen.values())) + warmup * frequency
    end = next(reversed(seen.values())) - gate.TAIL_TRIM_SECONDS * frequency
    starts = [p[1] for p in presents]
    if not all(a <= b for a, b in zip(starts, starts[1:])):
        raise ValueError("Expected one ordered swap chain")
    values = {"real": [], "generated": []}
    matched = set()
    pattern = re.compile(
        r"\[pacing-sample\].*?begin=(\d+) end=(\d+).*?generated=(true|false).*?arrival=(\d+)"
    )
    # Host times are in 100 ns units. Scanout CSV times use raw QPC ticks.
    for sample in pattern.finditer(log):
        start, stop, generated, arrived = sample.groups()
        left = int(start) * frequency / 1e7
        right = int(stop) * frequency / 1e7
        i = bisect_left(starts, left)
        if i >= len(presents) or presents[i][2] > right:
            continue
        if i + 1 < len(presents) and starts[i + 1] <= right:
            continue
        pid = presents[i][0]
        if pid in matched or pid not in seen or not begin <= seen[pid] <= end:
            continue
        matched.add(pid)
        ms = (seen[pid] / frequency - int(arrived) / 1e7) * 1000
        if ms >= 0 and int(arrived) > 0:
            values["generated" if generated == "true" else "real"].append(ms)
    result = {}
    for kind, items in values.items():
        result[kind + "Matched"] = len(items)
        for pct in (50, 95):
            result[f"{kind}ArrivalToScanoutP{pct}Ms"] = (
                round(gate.percentile_q(items, pct / 100), 3) if items else None
            )
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("evidence", type=Path)
    parser.add_argument("--warmup", type=float, default=4.0)
    args = parser.parse_args()
    if args.warmup < 0:
        parser.error("Warmup must be nonnegative")
    engine = args.evidence / "engine.log"
    log = engine.read_text(encoding="utf-8", errors="replace")
    freq, p, s = gate.parse_scanout_csv(args.evidence / "scanout.csv")
    if not p or not s or freq <= 0:
        parser.error("No physical DXGI present/scanout pairs")
    result = gate.analyze_real_scanout(p, s, freq, args.warmup)
    info = gate.parse_engine_log(engine)
    vrr = re.findall(r"\[display-latency\].*?vrrActive=(true|false)", log)
    result["lastVrrActive"] = vrr[-1] == "true" if vrr else None
    result["lockFrames"] = info["displayLockMaxFrames"]
    result["anchored"] = (info.get("displayLockLast") or {}).get("anchored")
    result.update(arrival_latency(log, freq, p, s, args.warmup))
    print(json.dumps(result, indent=2))


if __name__ == "__main__":
    main()
