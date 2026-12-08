"""Measure the Veyra AMD VFG presets on an RX 9070 XT with a 4K RGB10A2 source."""
import argparse
import json
import math
import os
from pathlib import Path
import re
import statistics
import subprocess
import tempfile


# Model FLOPs per pair, one multiply-add = 2. Columns are original backbone
# (including attention), one flow head pair, image-order backbone, and the
# endpoint stem reused between adjacent high-quality frame pairs. Derived from the FP16 model tensor shapes.
# The full GPU interval includes
# non-model work such as the 4K warp. Dense FP16 peak is 195 TFLOP/s.
WORK = {
    (2, 384): (185975188480, 47297986560, 179213893632, 31782862848),
    (2, 416): (216341389312, 55897620480, 211795378176, 37561565184),
    (2, 448): (241906868224, 62705664000, 237589053440, 42136371200),
    (2, 480): (283720515584, 72559411200, 274922004480, 48757800960),
    (2, 540): (352248330240, 91371110400, 346194001920, 61398712320),
    (1, 540): (44503203840, 21019115520, 44503203840, 0),
    (1, 720): (78535065600, 37092556800, 78535065600, 0),
    (1, 864): (113090494464, 53413281792, 113090494464, 0),
    (1, 1080): (178012815360, 84076462080, 178012815360, 0),
}


def pair_flops(quality, short_edge, optimized, multiplier=2):
    original, head, image_order, endpoint = WORK[quality, short_edge]
    backbone = image_order - endpoint if optimized and multiplier == 2 else original
    return backbone + (multiplier - 1) * head


def heldout_quality(path, multiplier, reference_hashes=None):
    rows = path.read_text().splitlines()
    expected = [(left, left + multiplier, left + phase, phase)
                for start in (0, 140, 280, 420)
                for left in range(start, start + 4 * multiplier, multiplier)
                for phase in range(1, multiplier)]
    header = 'left right target phase samples absolute_error squared_error max_error sha256'
    if reference_hashes is not None:
        header += ' reference_absolute_error reference_squared_error reference_max_error reference_sha256'
        if len(reference_hashes) != len(expected):
            raise ValueError('Incomplete generated baseline')
    if not rows or rows[0].split() != header.split():
        raise ValueError('Missing held-out frame log header')
    if len(rows) != len(expected) + 1:
        raise ValueError('Incomplete held-out frame log')
    hashes, truth_errors, baseline_errors = [], [], []
    def errors(values):
        absolute, squared, peak = map(int, values)
        if not (0 <= peak <= 1023 and peak <= absolute <= 3840 * 2160 * 3 * peak and
                absolute <= squared <= absolute * peak):
            raise ValueError('Invalid 10-bit RGB statistics')
        return absolute, squared, peak

    def summarize(frames):
        samples = len(frames) * 3840 * 2160 * 3
        squared = sum(v[1] for v in frames)
        return dict(samples=samples, mae=sum(v[0] for v in frames) / samples,
                    psnr_db=10 * math.log10(1023**2 * samples / squared) if squared else None,
                    max_error=max(v[2] for v in frames))

    for key, line in zip(expected, rows[1:]):
        fields = line.split()
        if (len(fields) != (13 if reference_hashes is not None else 9) or tuple(map(int, fields[:4])) != key or
                int(fields[4]) != 3840 * 2160 * 3 or not re.fullmatch('[0-9A-Fa-f]{64}', fields[8])):
            raise ValueError(f'Invalid held-out frame identity at {key}')
        truth_errors.append(errors(fields[5:8]))
        hashes.append(fields[8].lower())
        if reference_hashes is not None:
            if fields[12].lower() != reference_hashes[len(hashes) - 1]:
                raise ValueError(f'Generated baseline fingerprint mismatch at {key}')
            delta = errors(fields[9:12])
            if fields[12].lower() == hashes[-1] and any(delta):
                raise ValueError(f'Identical frame hashes with nonzero error at {key}')
            baseline_errors.append(delta)
    distinct = len(set(hashes))
    result = dict(pairs=16, generated=len(hashes), distinct_generated=distinct,
                  generated_sha256=hashes, **summarize(truth_errors))
    if baseline_errors:
        distinct_reference = len(set(reference_hashes))
        result['against_baseline'] = dict(identical_frames=sum(a == b for a, b in zip(hashes, reference_hashes)),
                                          distinct_reference=distinct_reference,
                                          single_output_for_varying_baseline=distinct == 1 and distinct_reference > 1,
                                          **summarize(baseline_errors))
    return result


def measure(args, folder, quality, short_edge, multiplier, optimized, *, reference=None, reference_hashes=None):
    env = {k: v for k, v in os.environ.items()
           if not k.startswith(('VEYRA_TEST_', 'VEYRA_BENCH_', 'VEYRA_AMD_VFG_'))}
    env.update(VEYRA_BENCH_AMD_INIT_LOG=str(folder / 'initialization.log'))
    for key, dest in [('TMP', 'tmp'), ('TEMP', 'tmp'), ('APPDATA', 'roaming'), ('LOCALAPPDATA', 'local'), ('VEYRA_LOCAL_DATA_DIR', 'profile')]:
        directory = folder.parent / dest
        directory.mkdir(exist_ok=True)
        env[key] = str(directory)
    count, warm = 160, 20
    heldout = args.mode == 'quality'
    if heldout and optimized and quality == 1:
        # Match the two source textures that the playback graph owns.
        env['VEYRA_BENCH_AMD_GRAPH_SLOTS'] = '1'
    command = [str(args.exe), '--' + args.mode]
    command += [str(args.runtime), str(args.input), *map(str, (quality, short_edge, multiplier))]
    if not heldout:
        command.extend(map(str, (count, warm)))
    elif reference is not None:
        command.extend(['--compare-reference' if reference_hashes is not None else '--save-reference', str(reference)])
    log_path = folder / ('heldout.txt' if heldout else 'pairs.txt')
    with log_path.open('wb') as out, (folder / 'stderr.txt').open('wb') as err:
        subprocess.run(command, cwd=args.exe.parent, env=env, stdout=out, stderr=err, check=True, timeout=297)
    init = (folder / 'initialization.log').read_text(encoding='utf-8-sig')
    if 'adapter=AMD Radeon RX 9070 XT size=3840x2160' not in init:
        raise ValueError('Expected 4K input on RX 9070 XT')
    fixed_graph = optimized and (quality == 1 or multiplier == 2)
    if ('RX 9070 XT fixed-shape preset initialized' in init) != fixed_graph:
        raise ValueError('Unexpected preset or fallback')
    queued_flow = optimized and multiplier > 2 and (quality == 2 or short_edge == 1080)
    if ('next-phase coarse flow on compute queue' in init) != queued_flow:
        raise ValueError('Unexpected coarse-flow queue selection')
    if heldout:
        if optimized and quality == 1 and 'using graph-owned input history' not in init:
            raise ValueError('Expected shared graph input history for Medium')
        return dict(quality=quality, short_edge=short_edge, multiplier=multiplier, optimized=optimized,
                    mode=args.mode, **heldout_quality(log_path, multiplier, reference_hashes))
    start = warm
    rows = [list(map(float, line.split())) for line in
            (folder / 'pairs.txt').read_text().splitlines()[1:]]
    if len(rows) != count - start:
        raise ValueError('Incomplete pair log')
    for i, row in enumerate(rows, start):
        if len(row) != 8 or row[0] != i or row[1] != multiplier - 1 or not (0 < row[2] < math.inf):
            raise ValueError(f'Invalid generated count or GPU timestamp at frame {i}')
        if (row[7] <= 0 or abs(1000 * (row[6] - row[5]) / row[7] - row[2]) > .000011):
            raise ValueError(f'GPU ticks disagree with duration at frame {i}')
    times = sorted(row[2] for row in rows)
    median = statistics.median(times)
    work = pair_flops(quality, short_edge, optimized, multiplier)
    result = dict(quality=quality, short_edge=short_edge, multiplier=multiplier, optimized=optimized,
                  mode=args.mode, pairs=len(rows), generated=int(sum(row[1] for row in rows)), model_flops=work,
                  p50_ms=median, p95_ms=times[math.ceil(.95 * len(times)) - 1], mfu_percent=work / (median * 1.95e9))
    result.update(aggregate_mfu_percent=work * len(times) / (sum(times) * 1.95e9),
                  pairs_over_20_percent=sum(work > ms * 39e9 for ms in times))
    gaps = [b[4] - a[4] for a, b in zip(rows, rows[1:])]
    source_gaps = [b[3] - a[3] for a, b in zip(rows, rows[1:])]
    if any(not math.isfinite(x) or x <= 0 for x in gaps + source_gaps):
        raise ValueError('Source or delivery timestamps are out of order')
    errors = sorted(abs(gap - pts) for gap, pts in zip(gaps, source_gaps))
    host_log = (folder / 'stderr.txt').read_text(encoding='utf-8', errors='replace')
    timer = re.search(r'^replay_timer=(\w+)$', host_log, re.M)
    result.update(delivery_timer=timer.group(1) if timer else 'unreported', delivery_intervals=len(gaps),
                  arrival_gap_p50_ms=statistics.median(gaps), arrival_gap_p95_ms=sorted(gaps)[math.ceil(.95 * len(gaps)) - 1],
                  arrival_error_p95_ms=errors[math.ceil(.95 * len(errors)) - 1],
                  arrival_error_over_5ms=sum(x > 5 for x in errors))
    for col, field in [(3, 'source_fps'), (4, 'delivered_fps')]:
        elapsed = rows[-1][col] - rows[0][col]
        result[field] = (len(rows) - 1) * 1000 / elapsed
    if not 29.9 <= result['source_fps'] <= 30.1:
        raise ValueError('The MFU comparison expects a 30 fps recording')
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ('baseline', 'candidate', 'runtime', 'video', 'raw', 'out'):
        parser.add_argument('--' + key, required=True, type=lambda path: Path(path).resolve())
    parser.add_argument('--multiplier', type=int, choices=(2, 3, 4), default=2)
    options = parser.parse_args()
    options.out.mkdir(parents=True, exist_ok=False)
    shapes = sorted(WORK)
    rows = []
    for idx, (quality, edge) in enumerate(shapes):
        case = options.out / f'{quality}-{edge}'
        case.mkdir()
        record = dict(quality=quality, short_edge=edge, multiplier=options.multiplier, timings=[])
        for lap in range(2):
            order = (False, True) if (idx + lap) % 2 == 0 else (True, False)
            for optimized in order:
                options.exe = options.candidate if optimized else options.baseline
                options.mode, options.input = 'graph', options.video
                folder = case / f'graph-{lap}-{int(optimized)}'
                folder.mkdir()
                r = measure(options, folder, quality, edge, options.multiplier, optimized)
                if not 29.85 < r['delivered_fps'] < 30.15:
                    raise ValueError(f'Off-cadence run in {folder}')
                record['timings'].append(r)
        with tempfile.TemporaryDirectory(dir=case) as temp:
            reference = Path(temp) / 'baseline.rgb10a2'
            hashes = None
            for optimized in (False, True):
                options.exe = options.candidate if optimized else options.baseline
                options.mode, options.input = 'quality', options.raw
                folder = case / f'quality-{int(optimized)}'
                folder.mkdir()
                r = measure(options, folder, quality, edge, options.multiplier, optimized,
                            reference=reference, reference_hashes=hashes)
                if optimized and r['against_baseline']['single_output_for_varying_baseline']:
                    raise ValueError(f'Candidate produced a constant image in {folder}')
                hashes = r['generated_sha256']
                record['candidate' if optimized else 'baseline'] = r
        rows.append(record)
        (options.out / 'results.json').write_text(json.dumps(rows, indent=2), encoding='utf-8')
        print('Verified', quality, edge, flush=True)


if __name__ == '__main__':
    main()
