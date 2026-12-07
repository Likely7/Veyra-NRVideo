"""Verify the staged Windows host and its worker using only generated audio."""

import argparse
from contextlib import closing
import json
from math import gcd
import os
from pathlib import Path
import subprocess

import numpy as np
from scipy.signal import resample_poly
import soundfile as sf

from gamesub.config import Config
from gamesub.fingerprint import Library


AUDIO_ID = 'gamesub-ci-fixture'


def make_fixture(work, db, cfg):
    rng = np.random.default_rng(12402)
    rate = cfg.rate
    samples = np.zeros(12 * rate, dtype=np.float32)
    for i in range(83):
        start = round((0.15 + i * 0.133) * rate)
        width = round(rng.uniform(.14, .26) * rate)
        phase = 2 * np.pi * np.arange(width) / rate
        tones = np.sin(phase[:, None] * rng.uniform(130, 3950, size=5)).sum(axis=1)
        samples[start:start + width] += .055 * np.hanning(width) * tones
    reference = work / 'reference.wav'
    sf.write(reference, samples, rate, subtype='PCM_16')
    library = Library(db, cfg)
    with closing(library.db), library.db:
        library.add(reference, AUDIO_ID, 'Generated CI signal')
        library.db.executemany("INSERT INTO cue VALUES(?,?,?,?,?,NULL)", [
            (library.by_id[AUDIO_ID], 0, 6.4, 'Synthetic test caption.', '合成信号测试字幕。'),
            (library.by_id[AUDIO_ID], 6.4, 12, 'Caption after the gap.', '音频恢复后的字幕。'),
        ])
    clip = samples[rate:8 * rate]
    # Render a cropped, quieter excerpt with background noise on a different
    # sample grid, just as the Veyra audio tap expects from a Windows sink.
    div = gcd(rate, 48000)
    playback = resample_poly(.72 * clip + rng.normal(0, .002, len(clip)),
                             48000 // div, rate // div)
    wav = work / 'playback.wav'
    sf.write(wav, np.column_stack((playback, playback)), 48000, subtype='PCM_16')
    return wav


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--stage', type=Path, required=True)
    parser.add_argument('--work', type=Path, required=True)
    args = parser.parse_args()
    stage = args.stage.resolve(strict=True)
    work = args.work.resolve()
    work.mkdir()
    db = stage / 'GameSub/library.sqlite'
    for name in ('Radio_library_CHS.sqlite', 'Radio_library_CHT.sqlite', 'library.sqlite'):
        candidate = db.parent / name
        if candidate.exists() or any(db.parent.glob(name+'-*')):
            raise FileExistsError(f'Refusing to test against an existing library: {candidate}')
    result = work / 'gamesub-smoke.json'
    try:
        cfg = Config.load(stage / 'GameSub/engine.json')
        wav = make_fixture(work, db, cfg)
        cmd = [stage / 'veyra_qml_ui.exe', '--gamesub-self-test', wav, result]
        # Drop the runner's SDK/build PATH. A loose DLL found there would mask
        # an incomplete package.
        environ = dict(os.environ, GAMESUB_OBS_PORT='0')
        windows = Path(os.environ['SystemRoot'])
        environ['PATH'] = os.pathsep.join(map(str, (windows / 'System32', windows)))
        process = subprocess.run([*cmd, '--pcm-gap'], timeout=105, cwd=stage, env=environ)
        report = json.loads(result.read_text('utf-8')) if result.is_file() else {}
        print(json.dumps(report, ensure_ascii=False, indent=2), flush=True)
        if (process.returncode != 0 or report.get('pass') is not True
                or report.get('audio_id') != AUDIO_ID
                or report.get('pcm_gap_survived_and_recognized_next_cue') is not True
                or report.get('pause_clears_and_detaches') is not True
                or not report.get('original_chars') or not report.get('translation_chars')):
            raise SystemExit(f'Windows host smoke test failed (exit {process.returncode})')
        # Only our generated library is removed. A standard Veyra installation
        # without an index must return the caption slot and detach the audio tap.
        db.unlink()
        missing = work / 'gamesub-missing-library.json'
        process = subprocess.run([*cmd[:-1], missing], timeout=20, cwd=stage, env=environ)
        failure = json.loads(missing.read_text('utf-8'))
        if (process.returncode != 1 or failure.get('pass') is not False
                or failure.get('enabled_after_failure') is not False or failure.get('tap_started')):
            raise SystemExit(f'Missing-library fallback failed: {failure}')
    finally:
        db.unlink(missing_ok=True)


if __name__ == '__main__':
    main()
