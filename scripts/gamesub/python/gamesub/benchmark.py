"""Replay labelled audio without sleeping and score the displayed timeline."""

from bisect import bisect_right
from collections import defaultdict
import json
from pathlib import Path
import time

import numpy as np
import psutil
import soundfile as sf

from .fingerprint import resample_audio
from .live import Display, Engine, replay_windows

OFFSET_TOLERANCE = .2


def stats(xs):
    if not xs:
        return {'n': 0}
    return dict(n=len(xs), median=round(float(np.median(xs)), 4),
                p95=round(float(np.percentile(xs, 95)), 4), max=round(max(xs), 4))


def evaluate(lib, audio, truth, trace=None):
    c = lib.cfg
    display = Display()
    engine = Engine(lib, display)
    proc = psutil.Process()
    regions = json.loads(Path(truth).read_text(encoding='utf-8'))
    bounds = []
    for i, r in enumerate(regions):
        if not (0 <= r['start'] < r['end'] and (not i or r['start'] >= regions[i-1]['end'])):
            raise ValueError('标签应按时间排列且无重叠')
        target = r['audio_id']
        if target and target not in lib.by_id:
            raise ValueError(f'库内找不到 {target}')
        if r.get('ambiguous') and target:
            raise ValueError('无法区分的区间不应指定唯一资源')
        bounds.append(r['start'])
    if not bounds:
        raise ValueError('缺少真值区间')

    def bucket():
        return dict(windows=0, positive=0, locked=0, correct=0, wrong=0, wrong_id=0, wrong_timeline=0,
                    negative=0, negative_locks=0, ambiguous=0, ambiguous_locks=0,
                    errors=[], locks=[], first_locks=[], switches=[], recoveries=[], seeks=[], step_ms=[])

    acc = defaultdict(bucket)
    samples = []
    first = {}
    outcomes = [dict(ticks=0, correct=0, wrong=0, first_correct_seconds=None) for _ in regions]
    peak = proc.memory_info().rss
    all_step_ms = []
    t0 = time.process_time()
    wall = time.perf_counter()
    with sf.SoundFile(audio) as f:
        rate = f.samplerate
        duration = f.frames/rate
        if regions[-1]['end'] > duration+.01:
            raise ValueError('真值超过录音长度')
        for end, y in replay_windows(f, c, multichannel=True):
            m = None
            step_ms = None
            if y is not None:
                started = time.perf_counter()
                m = engine.step(resample_audio(y, rate, c.rate), end)
                step_ms = (time.perf_counter()-started)*1000
                all_step_ms.append(step_ms)
            snap = display.snapshot(end)
            peak = max(peak, proc.memory_info().rss)
            # Window end is exclusive; label the last captured sample.
            i = bisect_right(bounds, end-.5/rate)-1
            if i < 0 or end-.5/rate >= regions[i]['end']:
                continue
            r = regions[i]
            observed, target = snap['audio_id'], r['audio_id']
            ambiguous = r.get('ambiguous', False)
            pos = r.get('offset', 0)+end-r['start'] if target else None
            same_id = bool(observed and observed == target)
            error = abs(snap['offset_seconds']-pos) if same_id else None
            good = error is not None and error <= OFFSET_TOLERANCE
            wrong = bool(observed and not good)
            out = outcomes[i]
            out['ticks'] += 1
            out['correct'] += good
            out['wrong'] += wrong
            if good and i not in first:
                first[i] = round(end-r['start'], 4)
                out['first_correct_seconds'] = first[i]
            for k in dict.fromkeys(('all', r.get('scenario', 'unspecified'))):
                a = acc[k]
                a['windows'] += 1
                a['positive'] += bool(target)
                a['locked'] += bool(observed)
                a['correct'] += good
                a['wrong'] += wrong
                a['wrong_id'] += bool(observed and target and not same_id)
                a['wrong_timeline'] += bool(same_id and not good)
                a['negative'] += not (target or ambiguous)
                a['negative_locks'] += bool(observed and not (target or ambiguous))
                a['ambiguous'] += ambiguous
                a['ambiguous_locks'] += bool(observed and ambiguous)
                if same_id:
                    a['errors'].append(error)
                if step_ms is not None:
                    a['step_ms'].append(step_ms)
            if trace:
                samples.append(dict(t=round(end, 4), region=i, truth=target,
                                    truth_offset_seconds=round(pos, 4) if pos is not None else None,
                                    correct=good, wrong=wrong, raw_match_id=m.audio_id if m else None,
                                    raw_match_offset=m.offset_seconds if m else None, **snap))

    cpu = time.process_time()-t0
    elapsed = time.perf_counter()-wall
    missed = []
    for i, r in enumerate(regions):
        if not r['audio_id']:
            continue
        if i not in first:
            missed.append(i)
            continue
        event = r.get('event', 'lock')
        for k in dict.fromkeys(('all', r.get('scenario', 'unspecified'))):
            a = acc[k]
            a['locks'].append(first[i])
            event_bucket = {'first': 'first_locks', 'switch': 'switches', 'recovery': 'recoveries', 'seek': 'seeks'}.get(event)
            if event_bucket:
                a[event_bucket].append(first[i])
    if trace:
        with open(trace, 'w', encoding='utf-8') as out:
            for s in samples:
                out.write(json.dumps(s, ensure_ascii=False)+'\n')
    return dict(audio_seconds=duration, tracks=len(lib.tracks), interval_seconds=c.interval,
                offset_tolerance_seconds=OFFSET_TOLERANCE, wall_seconds=elapsed,
                cpu_percent_one_core_equiv=100*cpu/duration, peak_rss_mib=peak/1048576,
                deadline_misses=sum(ms>1000*c.interval for ms in all_step_ms),
                missed_regions=missed, regions=[dict(**r, **out) for r, out in zip(regions, outcomes)],
                groups={k: dict(labelled_ticks=v['windows'], positive_ticks=v['positive'], locked_ticks=v['locked'],
                                correct_ticks=v['correct'], wrong_ticks=v['wrong'], wrong_id_ticks=v['wrong_id'],
                                wrong_timeline_ticks=v['wrong_timeline'], negative_ticks=v['negative'],
                                negative_lock_ticks=v['negative_locks'], ambiguous_ticks=v['ambiguous'],
                                ambiguous_lock_ticks=v['ambiguous_locks'],
                                correct_over_positive=v['correct']/v['positive'] if v['positive'] else None,
                                wrong_over_all=v['wrong']/v['windows'],
                                wrong_over_locked=v['wrong']/v['locked'] if v['locked'] else None,
                                offset_error_seconds=stats(v['errors']),
                                correct_offset_error_seconds=stats([e for e in v['errors'] if e <= OFFSET_TOLERANCE]),
                                lock_seconds=stats(v['locks']), first_lock_seconds=stats(v['first_locks']),
                                switch_seconds=stats(v['switches']), recovery_seconds=stats(v['recoveries']),
                                seek_seconds=stats(v['seeks']), step_wall_ms=stats(v['step_ms']))
                        for k, v in acc.items()})
