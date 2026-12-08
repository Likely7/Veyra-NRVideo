"""Short references can lose most of their hashes to the global posting cap."""
from types import SimpleNamespace as NS
import unittest
from unittest.mock import patch

import numpy as np

from gamesub.config import Config
from gamesub.police_candidates import recover_short_candidates
from gamesub.target_fingerprint import TargetLibrary, TargetOptions


class ShortCandidateTests(unittest.TestCase):
    def setUp(self):
        self.d = -40
        self.center = (1 << 32)+self.d+(1 << 31)
        self.pairs = np.array([(t, ((i+1) << 6) | 20)
                               for i, t in enumerate((2, 2, 3, 3, 13, 20, 25, 31))])
        self.query = {int(h): {int(t)-self.d} for t, h in self.pairs}
        self.seeds = {(int(h), int(t)-self.d) for t, h in self.pairs[:4]}
        counts = np.full(1 << 10, 2000)
        counts[self.pairs[:4, 1]] = 100
        self.lib = NS(cfg=Config(max_postings=1000), options=TargetOptions(),
                      tracks={1: ('short', '', 1.43)}, posting_index=NS(counts=counts),
                      track_postings=NS(reference_rows=lambda *args: self.pairs),
                      _limit_candidates=lambda rows: rows[:3])

    def recover(self, seeds=None):
        hits = {center: self.seeds if seeds is None else seeds
                for center in (self.center, self.center+1)}
        return recover_short_candidates(self.lib, self.query, 2.35, list(hits), hits)

    def test_full_track_recovers_observed_capped_hashes(self):
        rows = self.recover()
        self.assertEqual(len(rows), 1)
        self.assertEqual(rows[0]['count'], 8)
        self.assertEqual(len(rows[0]['hits']), 8)
        self.assertEqual(rows[0]['d'], self.d)

    def test_rescue_shares_one_global_scan_and_preserves_normal_gates(self):
        result = ([self.center], {self.center: self.seeds},
                  {h: int(self.lib.posting_index.counts[h]) for h in self.query})
        with patch('gamesub.native_compat.target_candidates', return_value=result) as native:
            normal = TargetLibrary._candidates(self.lib, self.query, 2.35)
            self.assertEqual(normal, [])
            rescued = TargetLibrary._candidates(self.lib, self.query, 2.35, short_rescue=True)
        self.assertEqual(len(rescued), 1)
        self.assertEqual(rescued[0]['count'], 8)
        self.assertEqual([c.args[2] for c in native.call_args_list], [6, 4])

    def test_common_hashes_cannot_create_their_own_seed(self):
        self.assertEqual(self.recover(set()), [])
        one = next(iter(self.seeds))
        self.assertEqual(self.recover({(one[0], t) for t in range(20)}), [])

    def test_missing_or_wrong_time_hashes_do_not_fill_the_span(self):
        self.query = {h: ts for h, ts in list(self.query.items())[:4]}
        self.assertEqual(self.recover(), [])
        self.query = {int(h): {int(t)-self.d+10} for t, h in self.pairs}
        self.assertEqual(self.recover(), [])

    def test_long_or_expired_reference_is_not_short_rescue(self):
        self.lib.tracks[1] = ('long', '', 3.)
        self.assertEqual(self.recover(), [])
        self.lib.tracks[1] = ('ended', '', .5)
        self.assertEqual(self.recover(), [])

    def test_missing_track_index_has_no_discovery_fallback(self):
        self.lib.track_postings = None
        self.assertEqual(recover_short_candidates(self.lib, self.query, 2.35, [], {}), [])
