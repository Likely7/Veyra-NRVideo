import tempfile
import unittest
from pathlib import Path

import numpy as np
import soundfile as sf

from gamesub.config import Config
from gamesub.fingerprint import HOP, Library
from gamesub.overlap import verify_position


def bursts(seed, rate):
    rng = np.random.default_rng(seed)
    sound = np.zeros(10 * rate)
    for _ in range(140):
        start = int(rng.uniform(0, 9.77) * rate)
        t = np.arange(round(rate * rng.uniform(.055, .23))) / rate
        f = rng.uniform(110, 2400)
        sound[start:start+len(t)] += np.hanning(len(t)) * np.sin(
            2*np.pi*(f*t + rng.uniform(-700, 700)*t*t))
    return sound.astype(np.float32)


class SpeechOverlapTest(unittest.TestCase):
    def test_existing_index_can_verify_a_masked_track_but_not_a_wrong_time_or_voice_alone(self):
        cfg = Config()
        sr = cfg.rate
        ref, voice = bursts(351, sr), bursts(44, sr)
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / 'library.sqlite'
            wav = Path(tmp) / 'reference.wav'
            sf.write(wav, ref / np.max(abs(ref)), sr, subtype='FLOAT')
            old = Library(path, Config(overlap_density=0))
            try:
                old.add(wav, 'station')
            finally:
                old.db.close()
            lib = Library(path, cfg, readonly=True)
            try:
                n = lib.by_id['station']
                start = round(3.15*sr)
                stop = start+round(cfg.window*sr)
                foreground = voice[start:stop]
                mixed = ref[start:stop] + 3*foreground
                center = round(start/HOP)
                match = verify_position(lib.db, n, mixed, center)
                self.assertIsNotNone(match)
                self.assertLessEqual(abs(match[0]-center), 1)
                self.assertIsNone(verify_position(lib.db, n, foreground, center))
                self.assertIsNone(verify_position(lib.db, n, mixed, center+60))
            finally:
                lib.db.close()
