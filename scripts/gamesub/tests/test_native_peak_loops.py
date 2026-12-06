import unittest
import numpy as np
from gamesub import native_compat
from gamesub.police_fingerprint import fast_analyzer
from gamesub.vendor.landmark import Analyzer,landmarks2hashes


class NativePeaksTest(unittest.TestCase):
    def test_ties_plateaus_and_pair_boundaries_match_original_rules(self):
        if native_compat._load_library() is None:self.skipTest('native recognition library not built')
        from gamesub.police_landmark_fast import forward,backward,pair
        fw,bw,pr=native_compat.analyzer_loops()
        rng=np.random.default_rng(1205)
        for shape in [(7,1),(24,18),(256,24)]:
            s=rng.integers(-3,4,shape).astype(float);n=len(s)
            t=rng.random(n);g=np.exp(-.5*(np.arange(-n,n+1)/4)**2)
            a=fw(s,t.copy(),g,.989,5);b=forward(s,t.copy(),g,.989,5)
            np.testing.assert_array_equal(a,b)
            np.testing.assert_array_equal(bw(s,a,t.copy(),g,.989),backward(s,b,t.copy(),g,.989))
        points=np.array([[1,40],[1,42],[2,41],[3,44],[5,44],[8,40],[10,37]],dtype=np.int64)
        np.testing.assert_array_equal(pr(points,2,8,4,3),pair(points,2,8,4,3))
