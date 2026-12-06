"""Native retrieval must retain candidates, tie order, hit sets and fail-closed errors."""
from collections import OrderedDict
import ctypes
import os
from pathlib import Path
from tempfile import TemporaryDirectory
from types import SimpleNamespace
import unittest
from unittest.mock import Mock, patch

import numpy as np

from gamesub.config import Config
from gamesub import native_compat
from gamesub.native_compat import NativeCompatError, target_candidates
from gamesub.target_fingerprint import TargetLibrary, TargetOptions


def index_from_rows(rows, cap=32, count_dtype=np.uint32, offset_dtype=np.uint64):
    counts = np.array([len(values) for values in rows], dtype=count_dtype)
    offsets = np.r_[0, np.cumsum(counts, dtype=np.uint64)].astype(offset_dtype)
    packed = np.array([(int(n) << 12) | int(t) for values in rows for n, t in values], np.uint32)
    def lookup(h):
        if not 0 <= h < len(counts) or counts[h] > cap:
            return np.empty((0, 2), np.uint32)
        values = packed[int(offsets[h]):int(offsets[h + 1])]
        return np.column_stack((values >> 12, values & 4095))
    return SimpleNamespace(counts=counts, offsets=offsets, packed=packed,
                           frame_bits=12, cap=cap, lookup=lookup)


def library(index, *, rare=True, limit=256):
    result = TargetLibrary.__new__(TargetLibrary)
    result.cfg = Config(max_postings=index.cap)
    result.options = TargetOptions(candidate_votes=3, candidate_limit=8,
                                   offset_limit=limit, rare_weights=rare)
    result.posting_index = index
    result.postings = OrderedDict()
    result.posting_rows = 0
    result.last_diagnostics = dict(cache_hits=0, sqlite_reads=0)
    result.tracks = {n: (str(n), str(n), 12.) for n in range(1, 13)}
    result.track_slots = 13
    return result


class NativeCompatLoadingTest(unittest.TestCase):
    def tearDown(self):
        native_compat._load_library.cache_clear()

    def test_absent_optional_library_uses_the_existing_path(self):
        with patch.dict(os.environ, {}, clear=True), patch.object(Path, 'is_file', return_value=False):
            native_compat._load_library.cache_clear()
            self.assertIsNone(native_compat._load_library())

    def test_missing_explicit_library_is_an_error(self):
        with TemporaryDirectory() as folder, patch.dict(os.environ, {'GAMESUB_COMPAT_LIBRARY': str(Path(folder)/'missing.dll')}):
            native_compat._load_library.cache_clear()
            with self.assertRaisesRegex(NativeCompatError, 'missing'):
                native_compat._load_library()

    def test_present_but_invalid_library_is_an_error(self):
        with TemporaryDirectory() as folder:
            path = Path(folder)/'invalid.dll'; path.write_bytes(b'not a shared library')
            with patch.dict(os.environ, {'GAMESUB_COMPAT_LIBRARY': str(path)}):
                native_compat._load_library.cache_clear()
                with self.assertRaisesRegex(NativeCompatError, 'Could not load'):
                    native_compat._load_library()

    def test_abi_mismatch_is_an_error(self):
        fake = Mock(); fake.gamesub_compat_abi_version.return_value = native_compat.ABI_VERSION + 1
        with TemporaryDirectory() as folder:
            path = Path(folder)/'wrong.dll'; path.write_bytes(b'fixture')
            with patch.dict(os.environ, {'GAMESUB_COMPAT_LIBRARY': str(path)}), patch.object(ctypes, 'CDLL', return_value=fake):
                native_compat._load_library.cache_clear()
                with self.assertRaisesRegex(NativeCompatError, 'ABI differs'):
                    native_compat._load_library()

    def test_loaded_backend_failure_does_not_retry_python(self):
        index = index_from_rows([[(1, 50)]] * 3)
        lib = library(index)
        failed = SimpleNamespace(gamesub_compat_target_candidates=lambda *args: 3)
        with patch.object(native_compat, '_load_library', return_value=failed):
            with self.assertRaisesRegex(NativeCompatError, 'status 3'):
                lib._candidates({1: {20}}, 2.35)
        self.assertEqual(lib.last_diagnostics['cache_hits'], 0)
        self.assertEqual(lib.postings, {})


class NativeCompatCandidateTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        if not os.environ.get('GAMESUB_COMPAT_LIBRARY'):
            raise unittest.SkipTest('Build gamesub_compat and set GAMESUB_COMPAT_LIBRARY for native equivalence checks')
        native_compat._load_library.cache_clear()
        cls.backend = native_compat._load_library()

    def compare(self, query, index, **options):
        py = library(index, **options)
        cpp = library(index, **options)
        with patch.object(native_compat, '_load_library', return_value=None):
            expected = py._candidates(query, 2.35)
        with patch.object(native_compat, '_load_library', return_value=self.backend):
            observed = cpp._candidates(query, 2.35)
        self.assertEqual(observed, expected)
        # Python set layout affects summation order; preserve that as well.
        for left, right in zip(observed, expected):
            self.assertEqual(list(left['hits']), list(right['hits']))
        return observed

    def test_randomized_actual_candidate_pipeline_and_ordering(self):
        rng = np.random.default_rng(20261205)
        accepted = 0
        for trial in range(80):
            rows = [np.unique(np.column_stack((rng.integers(1, 13, size=n),
                     rng.integers(0, 180, size=n))), axis=0).tolist()
                    for n in rng.integers(0, 42, size=48)]
            index = index_from_rows(rows, count_dtype=np.uint16 if trial % 2 else np.uint32,
                                    offset_dtype=np.uint32 if trial % 3 else np.uint64)
            query = {int(h): set(rng.integers(-5, 105, size=6).tolist())
                     for h in rng.permutation(48)}
            observed = self.compare(query, index, rare=bool(trial % 2), limit=(1, 3, 16, 256)[trial % 4])
            accepted += len(observed)
        self.assertGreater(accepted, 30)

    def test_equal_tracks_nearby_offsets_and_large_vote_ties(self):
        rows = [[] for _ in range(40)]
        for h in range(17, 33):
            rows[h] = [(n, t + d) for n in (1, 2) for d in (0, 1, 8)
                       for t in (5, 30, 65, 90)]
        index = index_from_rows(rows, cap=64)
        query = {h: {5, 30, 65, 90} for h in reversed(range(17, 33))}
        observed = self.compare(query, index)
        self.assertGreaterEqual(len(observed), 2)
        self.assertEqual(observed[0]['n'], 1)
        self.assertEqual(observed[1]['n'], 2)

    def test_empty_out_of_range_and_cap_boundaries(self):
        index = index_from_rows([[], [(1, 1)] * 31, [(1, 2)] * 32, [(1, 3)] * 33])
        for query in ({}, {-1: {5}, 99: {8}}, {1: set()}, {1: {0}, 2: {0}, 3: {0}}):
            self.compare(query, index)

    def test_corrupt_index_is_rejected_instead_of_partial_candidates(self):
        index = index_from_rows([[(1, 1)]] * 4)
        index.offsets = index.offsets.copy(); index.offsets[2] += 1
        with self.assertRaisesRegex(NativeCompatError, 'status 1'):
            target_candidates({1: {0}}, index, 3, 256)

    def test_unsupported_array_layout_is_rejected(self):
        index = index_from_rows([[(1, 1)]] * 4)
        index.counts = np.zeros(8, np.uint32)[::2]
        with self.assertRaisesRegex(NativeCompatError, 'index array'):
            target_candidates({1: {0}}, index, 3, 256)


if __name__ == '__main__':
    unittest.main()
