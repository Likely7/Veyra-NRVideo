"""Dual discovery optimizations must preserve per-view evidence and exact ranking."""
from types import SimpleNamespace as NS
from unittest.mock import patch
import unittest

import numpy as np
from scipy.ndimage import median_filter

from gamesub import native_compat
from gamesub import police_discovery_process as process
from gamesub.police_residual import _subtract
from gamesub.overlap import verify_rows
from test_native_compat_candidates import index_from_rows


class DualRealtimeTest(unittest.TestCase):
    def test_time_median_matches_whitening_for_boundaries_and_duplicates(self):
        rng = np.random.default_rng(786)
        for width in (1, 2, 9, 20, 21, 22, 102, 108):
            values = rng.normal(size=(width, 257)).T
            for a in (values, values.round(), values[:, ::-1], values.astype(np.float32)):
                expected = median_filter(a,size=(1,21),mode='nearest')
                np.testing.assert_array_equal(native_compat.time_median21(a), expected)

    def test_large_offset_vote_prefilter_preserves_bucket_edges_and_order(self):
        if native_compat._load_library() is None:
            self.skipTest('native retrieval not installed')
        rng=np.random.default_rng(921)
        rows=[[(int(n),int(t)) for n,t in zip(rng.integers(10,5000,500),rng.integers(0,2048,500))]
              for _ in range(80)]
        for h in range(7):
            for track,center in enumerate((7,8,15,16,31,32,63,64),1):
                rows[h].append((track,center+h%3-1))
        index=index_from_rows(rows,cap=600)
        q={i:{20} for i in range(len(rows))}
        from collections import Counter
        counts=Counter(((n<<32)+(1<<31)+t-20+delta) for row in rows for n,t in row
                       for delta in (-1,0,1))
        for minimum in (3,4,6,7,8):
            got,hits,_=native_compat.target_candidates(q,index,minimum,256)
            expected=sorted([k for k,v in counts.items() if v>=minimum],key=lambda k:(-counts[k],k))[:256]
            self.assertEqual(got,expected)
            for key in got[:10]:
                self.assertEqual(hits[key],{(h,20) for h,row in enumerate(rows) for n,t in row
                                           if abs((n<<32)+(1<<31)+t-20-key)<=1})

    def test_variable_gain_reduces_known_voice_without_erasing_other(self):
        rng=np.random.default_rng(924)
        sr=11025
        ref,other=rng.normal(size=(2,2*sr))
        gain=np.linspace(.15,1.5,len(ref))
        mixed=ref*gain+.45*other
        g=(mixed@ref)/(ref@ref)
        residual=_subtract(mixed,ref,g,sr)
        self.assertLess(np.std(residual-.45*other),.09)
        self.assertGreater(np.corrcoef(residual,other)[0,1],.97)
        np.testing.assert_allclose(_subtract(-ref,ref,-1.,sr),0.,atol=1e-10)

    def test_spectral_peaks_reused_only_for_same_pcm_view(self):
        pcm=np.random.default_rng(41).normal(size=(24000,2))
        rows=np.array([(i,(25<<12)+2) for i in range(62,90)])
        from gamesub.vendor import stft
        cache={}
        with patch.object(stft,'stft',wraps=stft.stft) as fft:
            for view in (0,0,1,1):
                verify_rows(rows,pcm[:,view],0,cache=cache,view=str(view))
            self.assertEqual(fft.call_count,2)

    def test_first_proposals_precede_residual_and_use_fresh_alignment(self):
        w=NS(police_sources={})
        provider=process._DiscoveryProcess.__new__(process._DiscoveryProcess)
        provider.phase='rescue'
        provider.propose=lambda *a:{'x':('initial',)}
        provider._search=lambda *a:{'x':('residual',)}
        batches=provider.propose_batches('police',w,[])
        self.assertEqual(next(batches),{'x':('initial',)})
        w.police_sources['x']=[('A',.9)]
        self.assertEqual(list(batches),[{'x':('residual',)}])
        w.police_sources['x'].append(('B',.7))
        self.assertEqual(len(list(provider.propose_batches('police',w,[]))),1)
