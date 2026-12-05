import unittest
import numpy as np
from gamesub.target_fingerprint import _window_energy

class WindowEnergyTest(unittest.TestCase):
    def test_every_lag_matches_independent_direct_sum_including_quiet_tail(self):
        rng=np.random.default_rng(429)
        for size,lag in ((12003,1502),(211,0),(4,7),(18,17)):
            x=rng.standard_normal(size+lag)
            if size>1000:
                x[0]=1.e12
                x[1:]*=1.e-5
            expected=np.array([np.dot(x[i:i+size],x[i:i+size]) for i in range(lag+1)])
            np.testing.assert_allclose(_window_energy(x,size),expected,rtol=1.e-13,atol=1.e-20)
