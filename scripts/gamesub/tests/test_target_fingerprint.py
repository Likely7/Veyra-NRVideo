"""Independent evidence and end-to-end compatibility for the target backend."""
from pathlib import Path
from tempfile import TemporaryDirectory
import unittest

import numpy as np
import soundfile as sf

from gamesub.config import Config
from gamesub.fingerprint import Library
from gamesub.target_fingerprint import TargetLibrary, TargetOptions, WaveformVerifier


def reference(seed, rate=11025):
    rng = np.random.default_rng(seed)
    y = np.zeros(8*rate, np.float32)
    for _ in range(180):
        first = int(rng.uniform(0, 7.7)*rate)
        t = np.arange(round(rng.uniform(.06, .25)*rate))/rate
        f = rng.uniform(250, 2700)
        part = np.hanning(len(t))*np.sin(2*np.pi*(f*t+rng.uniform(-1800, 1800)*t*t))
        y[first:first+len(part)] += part
    return y


class TargetFingerprintTest(unittest.TestCase):
    def test_pcm_verification_rejects_other_voice_and_wrong_time(self):
        cfg = Config()
        x, other = reference(711), reference(124)
        start, stop = round(2.1*cfg.rate), round(5.1*cfg.rate)
        # Negative gain mimics the polarity inversion in the real recordings.
        mixed = -x[start:stop]+2*other[start:stop]
        verify = WaveformVerifier(cfg.rate, TargetOptions())
        v = verify(mixed, x, 5.1)
        self.assertIsNotNone(v)
        self.assertLess(abs(v['position']-5.1), .01)
        self.assertIsNone(verify(other[start:stop], x, 5.1))
        self.assertIsNone(verify(mixed, x, 6.1))

    def test_existing_index_is_read_only_and_discovery_requires_pcm(self):
        cfg = Config(max_postings=1000)
        x, other = reference(711), reference(124)
        with TemporaryDirectory() as folder:
            db, wav = Path(folder)/'index.sqlite', Path(folder)/'ref.wav'
            sf.write(wav, x, cfg.rate, subtype='FLOAT')
            old = Library(db, cfg)
            old.add(wav, 'target')
            old.db.close()
            original_bytes = db.read_bytes()
            lib = TargetLibrary(db, cfg, lambda aid: x if aid == 'target' else None)
            try:
                a = round(2.1*cfg.rate)
                query = x[a:a+3*cfg.rate]+.5*other[a:a+3*cfg.rate]
                match = lib.evidence(query, 50).discovery
                self.assertIsNotNone(match)
                self.assertEqual(match.audio_id, 'target')
                self.assertLess(abs(match.offset_seconds-5.1), .04)
                self.assertIsNone(lib.evidence(other[a:a+3*cfg.rate], 51).discovery)
                lib.references = lambda aid: None
                self.assertIsNone(lib.evidence(query, 52).discovery)
                self.assertEqual(lib.db.total_changes, 0)
            finally:
                lib.db.close()
            self.assertEqual(db.read_bytes(), original_bytes)


if __name__ == '__main__':
    unittest.main()
