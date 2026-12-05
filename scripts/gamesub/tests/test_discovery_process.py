"""Bounded subprocess transport and controlled real-index discovery compatibility."""
from concurrent.futures import Future
from io import BytesIO
import os
from pathlib import Path
import tempfile
import time
import unittest
from unittest.mock import patch

import numpy as np
import soundfile as sf

from gamesub import police_discovery_process as process
from gamesub.compat_group import LegacyPoliceProvider
from gamesub.compact_postings import build
from gamesub.config import Config
from gamesub.fingerprint import Evidence, Library, Match
from gamesub.multi import AudioWindow
from gamesub.priority_verify import CandidateProposal
from gamesub.resources import Resource


class DiscoveryProcessWireTest(unittest.TestCase):
    def test_wire_keeps_binary_pcm_and_handles_partial_writes(self):
        class Partial(BytesIO):
            def write(self, value): return super().write(value[:7])
        stream = Partial(); pcm = bytes(range(256)) * 1024
        process._write_packet(stream, process._PROPOSE, {'end': 12.5}, pcm)
        stream.seek(0)
        self.assertEqual(process._read_packet(stream), (process._PROPOSE, {'end':12.5}, pcm))

    def test_request_response_limits_are_checked_before_reading_payload(self):
        for response,meta,data in ((False,process._MAX_REQUEST_JSON+1,0),
                                   (True,process._MAX_RESPONSE_JSON+1,0),
                                   (False,0,process._MAX_PCM+1),(True,0,4)):
            stream=BytesIO(process._HEADER.pack(process._MAGIC,1,meta,data))
            with self.assertRaises(process.DiscoveryProcessError):
                process._read_packet(stream,response=response)
        with self.assertRaises(process.DiscoveryProcessError):
            process._write_packet(BytesIO(),1,{'large':'x'*process._MAX_REQUEST_JSON})

    def test_candidates_and_original_switch_evidence_round_trip(self):
        match=Match('voice',2.5,50.,.9,17,3,.1)
        guard=Evidence(match,match,can_switch=True,can_confirm_switch=True,query_view='ch0')
        original={'police_dispatch':(CandidateProposal('ch0',(
            dict(audio_id='voice',count=17,score=19.5,position=2.5,age=.1,hits={(10,20),(30,40)}),),guard),)}
        self.assertEqual(process._decode_proposals(process._encode_proposals(original)),original)


class DiscoveryProcessRealTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        from gamesub.native_compat import _load_library
        if _load_library() is None:
            raise unittest.SkipTest('gamesub_compat is required for controlled subprocess checks')
        cls.folder=tempfile.TemporaryDirectory(prefix='gamesub-discovery-process-')
        cls.base=Path(cls.folder.name)
        cls.cfg=Config(interval=.25,max_postings=1000)
        rng=np.random.default_rng(8142)
        cls.reference=np.zeros(8*cls.cfg.rate,np.float32)
        for _ in range(180):
            first=int(rng.uniform(0,7.7)*cls.cfg.rate)
            t=np.arange(round(rng.uniform(.06,.25)*cls.cfg.rate))/cls.cfg.rate
            f=rng.uniform(250,2700)
            part=np.hanning(len(t))*np.sin(2*np.pi*(f*t+rng.uniform(-1800,1800)*t*t))
            cls.reference[first:first+len(part)]+=part
        wave=cls.base/'reference.wav'; db=cls.base/'tracks.sqlite'
        sf.write(wave,cls.reference,cls.cfg.rate,subtype='FLOAT')
        lib=Library(db,cls.cfg);lib.add(wave,'voice');lib.close()
        import hashlib
        index=cls.base/'postings'
        build(db,index,cls.cfg,hashlib.sha256(db.read_bytes()).hexdigest())
        cls.resources=[Resource(name,db,cls.cfg,backend='police_target',index=index)
                       for name in ('police_dispatch','police_officers','police_radio_supplement')]

    @classmethod
    def tearDownClass(cls): cls.folder.cleanup()

    def window(self,end=5.):
        first=round((end-self.cfg.window)*self.cfg.rate)
        return AudioWindow(self.reference[first:round(end*self.cfg.rate)],self.cfg.rate,end)

    def test_constructor_is_async_and_real_candidates_match_parent(self):
        source=LegacyPoliceProvider(self.resources)
        rescue=source.rescue_provider
        # Construction must not await the child's imports or index opening.
        with patch.object(Future,'result',side_effect=AssertionError('constructor waited')):
            isolated=process.make_isolated_fast(source)
        direct=LegacyPoliceProvider(self.resources)
        try:
            self.assertIs(isolated.rescue_provider,rescue)
            window=self.window()
            window.expected={r.id:('voice',1.,.25) for r in self.resources}
            values=isolated.propose('police',window,self.resources)
            baseline=direct.propose('police',window,self.resources)
            self.assertEqual(values,baseline)
            self.assertTrue(any(proposal.switch_evidence is not None
                                for rows in values.values() for proposal in rows))
            self.assertTrue(any(row['audio_id']=='voice' for rows in values.values()
                                for proposal in rows for row in proposal.rows))
            self.assertEqual(isolated.child_info['isolated'],1)
            self.assertEqual(isolated.child_info['no_site'],1)
            self.assertGreater(isolated.startup_ms,0)
            self.assertNotEqual(isolated.child_pid,os.getpid())
            isolated.reset()
            self.assertEqual(isolated.propose('police',window,self.resources),baseline)
            isolated.close();isolated.close()
            self.assertEqual(isolated.process.poll(),0)
            self.assertFalse(rescue.closed)
        finally:
            isolated.close();rescue.close();direct.close();direct.rescue_provider.close()

    def test_kill_interrupts_initialization_and_rejects_further_rpc(self):
        isolated=process.make_isolated_fast(LegacyPoliceProvider(self.resources))
        try:
            isolated.kill()
            self.assertIsNotNone(isolated.process.poll())
            with self.assertRaisesRegex(process.DiscoveryProcessError,'closed'):
                isolated.propose('police',self.window(),self.resources)
            isolated.close()
        finally:
            isolated.close();isolated.rescue_provider.close()

    def test_close_during_startup_does_not_wait_for_initialization(self):
        isolated=process.make_isolated_fast(LegacyPoliceProvider(self.resources))
        try:
            with patch.object(Future,'result',side_effect=AssertionError('close waited for startup')):
                isolated.close()
            self.assertIsNotNone(isolated.process.poll())
        finally:
            isolated.close();isolated.rescue_provider.close()

    def test_child_startup_error_is_reported_instead_of_empty_proposals(self):
        from dataclasses import replace
        bad=[replace(self.resources[0],index=self.base/'missing-index')]
        isolated=process.make_isolated_fast(LegacyPoliceProvider(bad))
        try:
            with self.assertRaisesRegex(process.DiscoveryProcessError,'missing-index'):
                isolated.propose('police',self.window(),bad)
        finally:
            isolated.close();isolated.rescue_provider.close()
        self.assertIsNotNone(isolated.process.poll())


if __name__=='__main__':unittest.main()
