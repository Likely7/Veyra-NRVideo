from dataclasses import replace
import unittest
from concurrent.futures import ThreadPoolExecutor
from types import SimpleNamespace
import numpy as np
from scipy.signal import resample_poly
from math import gcd
from gamesub.config import Config
from gamesub.recognition_groups import SharedFrontend, ContinuousPCM, group_channels

class RecognitionGroupTests(unittest.TestCase):
    def test_shared_first_pcm_and_per_epoch_work(self):
        frontend=SharedFrontend()
        x=np.zeros((48000,2),np.float32)
        c=Config()
        w=frontend.window(x,48000,2,3)
        self.assertIs(w.pcm(c,multichannel=True),w.pcm(replace(c,window=6),multichannel=True))
        calls=[]
        key=('target-extraction','TargetExtractor',11025,70,'combined',b'PCM digest')
        def extract(w):
            return w.once(key,lambda:calls.append(1) or object())
        with ThreadPoolExecutor(3) as pool:
            first,second,third=pool.map(extract,[w,w,w])
        self.assertIs(first,third)
        self.assertIs(second,extract(frontend.window(x,48000,2.25,3)))
        frontend.reset()
        self.assertIsNot(first,extract(frontend.window(x,48000,3,3)))
        self.assertEqual(len(calls),2)
    def test_continuous_resample_matches_single_pass_no_block_edge(self):
        rng=np.random.default_rng(496278)
        for rate in (8000,11025,44100,48000):
            x=rng.normal(size=(rate*2+19,2)).astype('float32')
            c=ContinuousPCM(rate)
            output=[]
            pos=0
            while pos<len(x):
                length=int(rng.integers(1,625));output.append(c.push(x[pos:pos+length]));pos+=length
            output=np.concatenate(output)
            g=gcd(rate,11025); ref=resample_poly(x,11025//g,rate//g,axis=0)
            np.testing.assert_array_equal(output,ref[:len(output)])
            self.assertLess(len(ref)-len(output),24)
    def test_three_groups_preserve_logical_resources(self):
        ids=['police_dispatch','radio','npc','music','police_officers','police_radio_supplement','podcast']
        channels=[SimpleNamespace(resource=SimpleNamespace(id=i)) for i in ids]
        self.assertEqual([[c.resource.id for c in g] for g in group_channels(channels).values()],
            [[ids[0],ids[4],ids[5]],['npc'],['radio','music','podcast']])
