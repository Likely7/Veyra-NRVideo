import copy
from dataclasses import replace
import json
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch

import numpy as np
import soundfile as sf
from scipy.signal import chirp

from gamesub.config import Config
from gamesub.conversation import ConversationCatalog, ConversationEngine, ConversationState, ScopedMatcher
from gamesub.fingerprint import Evidence, Library, Match
from gamesub.live import Display
from gamesub.resources import Resource, load_resources


def match(aid, now, pos):
    return Match(aid, pos, now, .9, 20, 0, 0.)


def fixture(root):
    lib = Library(root/'npc.sqlite', Config())
    rows = [('a1', 'ca1', 'va', 2., 'Long first sentence', '第一段长话'),
            ('a2', 'ca2', 'va', 2.5, 'Another long sentence', '第二段长话'),
            ('b1', 'cb1', 'vb', .8, 'Yeah.', '对。'),
            ('b1other', 'cb1', 'vc', 1., 'YEAH!', '对！'),
            ('b2', 'cb2', 'vb', .9, 'Absolutely.', '当然。'),
            ('b2other', 'cb2', 'vc', .9, 'No way.', '没门。'),
            ('unrelated', 'elsewhere', 'vx', 5., 'Other conversation', '其他话题')]
    with lib.db:
        lib.db.executemany('INSERT INTO meta VALUES(?,?)', [('resource_id','npc'),('audio_revision','test-audio')])
        for n, (aid, context, voice, duration, src, zh) in enumerate(rows, 1):
            lib.db.execute('INSERT INTO tracks VALUES(?,?,?,?,?)',(n,aid,aid,duration,'{}'))
            lib.db.execute('INSERT INTO cue VALUES(?,?,?,?,?,NULL)',(n,0,duration,src,zh))
            lib.tracks[n] = aid,aid,duration
            lib.by_id[aid] = n
    document = dict(version=1, resource_id='npc', audio_revision='test-audio', clips={
        aid: dict(context=context,voice=voice,acoustic_id=aid) for aid,context,voice,*_ in rows},
        topics=[dict(id='scene',slots=[dict(number=i+1,role=role,contexts=[context]) for i,(role,context) in enumerate(
            [('A','ca1'),('B','cb1'),('A','ca2'),('B','cb2')])])])
    lib.conversations = ConversationCatalog(document, lib)
    return lib, document


class ConversationTests(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.root = Path(self.tmp.name)
        self.lib,self.document = fixture(self.root)
        self.state = ConversationState(self.lib.conversations)
        self.pcm = (.2*np.sin(2*np.pi*440*np.arange(round(2.35*11025))/11025)).astype('float32')

    def tearDown(self):
        self.lib.close()
        self.tmp.cleanup()

    def test_same_text_across_voices_has_consensus_without_selecting_voice(self):
        self.state.observe(match('a1',101.8,1.8))
        choices = self.state.choices(self.state.scenes[0],1)
        self.assertEqual(choices,{'b1','b1other'})
        self.assertIn(self.lib.conversations.consensus(choices)[0],choices)
        self.assertEqual(self.state.scenes[0].voices,{'A':{'va'}})

    def test_different_words_abstain_until_previous_voice_evidence_resolves_role(self):
        self.state.observe(match('a2',104.8,1.))
        self.assertIsNone(self.lib.conversations.consensus(self.state.choices(self.state.scenes[0],3)))
        self.state.reset()
        self.state.observe(match('a1',101.8,1.8))
        self.state.observe(match('b1',102.5,.5))
        self.state.observe(match('a2',104.8,1.))
        consensus = self.lib.conversations.consensus(self.state.choices(self.state.scenes[0],3))
        self.assertEqual(consensus[0],'b2')
        self.assertEqual(consensus[2][0][3],'当然。')

    def test_candidates_are_limited_to_current_and_next_two_script_slots(self):
        self.state.observe(match('a1',101.8,1.8))
        self.assertEqual(self.state.candidates(102.4),{'a1','b1','b1other','a2'})
        self.assertNotIn('unrelated',self.state.candidates(102.4))

    def test_mid_clip_interruption_suspends_coast_until_audio_is_reacquired(self):
        self.state.observe(match('a1',101.,1.))
        self.state.quiet(101.2)
        self.assertTrue(self.state.suspended)
        self.assertIn('a1',self.state.candidates(102.2))
        self.state.observe(match('a1',103.8,1.8))
        self.assertFalse(self.state.suspended)

    def test_same_recording_replay_changes_presentation_identity(self):
        self.state.observe(match('a1',101.8,1.8))
        serial=self.state.serial
        self.state.observe(match('a1',101.9,1.9))
        self.assertEqual(self.state.serial,serial)
        self.state.observe(match('a1',103.8,.2))
        self.assertGreater(self.state.serial,serial)

    def test_subsecond_reply_is_readable_after_acoustic_admission(self):
        for aid in ('b1','b1other'):
            n=self.lib.by_id[aid]
            self.lib.tracks[n]=(aid,aid,.2)
            with self.lib.db:
                self.lib.db.execute('UPDATE cue SET b=.2 WHERE n=?',(n,))
        display=Display();engine=ConversationEngine(self.lib,display)
        with patch.object(self.lib,'evidence',side_effect=lambda y,end,*args: Evidence(discovery=match('a1',end,end-100))),patch.object(engine.scoped,'match',return_value=None),patch.object(engine.scoped,'support',return_value={'accepted':True,'strong':False}):
            engine.step(self.pcm,101.3);engine.step(self.pcm,101.8)
        with patch.object(self.lib,'evidence',return_value=Evidence()),patch.object(engine.scoped,'match',return_value=(match('b1',102.18,.18),['b1'])),patch.object(engine.scoped,'support',return_value={'accepted':True,'strong':False}):
            engine.step(self.pcm,102.18)
        self.assertEqual(display.conversation['mode'],'context')
        self.assertEqual(display.snapshot(102.3)['translated_text'],'对。')

    def test_unknown_slot_and_same_role_variations_are_not_guessed(self):
        self.lib.conversations.topics['scene'][1]['contexts']=['missing-recording']
        self.state.observe(match('a1',101.8,1.8))
        self.assertEqual(self.state.choices(self.state.scenes[0],1),set())
        self.lib.conversations.topics['scene'][1]['contexts']=['cb1']
        self.lib.conversations.topics['scene'][1]['role']='A'
        self.assertEqual(self.state.choices(self.state.scenes[0],1),set())

    def test_stale_scene_and_reset_drop_candidates(self):
        self.state.observe(match('a1',101.8,1.8))
        self.assertEqual(self.state.candidates(120.),set())
        self.state.reset()
        self.assertEqual(self.state.candidates(102.4),set())

    def test_resource_catalog_revision_is_verified(self):
        bad=copy.deepcopy(self.document);bad['audio_revision']='wrong'
        with self.assertRaisesRegex(ValueError,'audio_revision'):
            ConversationCatalog(bad,self.lib)
        path=self.root/'conversations.json';path.write_text(json.dumps(self.document))
        manifest=self.root/'resources.json';manifest.write_text(json.dumps(dict(version=1,resources=[
            dict(id='npc',database='npc.sqlite',conversations='conversations.json')])))
        spec=load_resources(manifest)[0]
        loaded=spec.open()
        self.assertIsInstance(loaded.conversations,ConversationCatalog)
        loaded.close()

    def test_engine_coasts_resyncs_and_clears_on_interruption_and_reset(self):
        display=Display();engine=ConversationEngine(self.lib,display)
        def global_result(y,end,expected=None,elapsed=None):
            return Evidence(discovery=match('a1',end,end-100)) if end<=101.8 else Evidence()
        with patch.object(self.lib,'evidence',side_effect=global_result),patch.object(engine.scoped,'match',return_value=None),patch.object(engine.scoped,'support',return_value={'accepted':True,'strong':False}):
            engine.step(self.pcm,101.3);engine.step(self.pcm,101.8)
            self.assertEqual(display.snapshot(101.8)['translated_text'],'第一段长话')
            engine.step(self.pcm,101.95)
            self.assertEqual(display.conversation['mode'],'coast')
            engine.step(self.pcm,102.4)
            self.assertEqual(display.snapshot(102.4)['translated_text'],'对！')
            self.assertEqual(display.conversation['mode'],'predicted')
            token=display.presentation_token
            with patch.object(self.lib,'evidence',side_effect=lambda y,end,*args: Evidence(discovery=match('a2',end,end-102.4),can_switch=True)):
                engine.step(self.pcm,103.2)
                engine.step(self.pcm,103.7)
            self.assertEqual(display.snapshot(103.7)['translated_text'],'第二段长话')
            self.assertGreater(display.presentation_token,token)
            engine.step(np.zeros_like(self.pcm),104.)
            self.assertEqual(display.snapshot(104.)['translated_text'],'')
            engine.reset()
            self.assertEqual(engine.state.scenes,[])
            self.assertEqual(display.snapshot(104.)['translated_text'],'')

    def test_unrelated_strong_sound_clears_coast_before_new_lock(self):
        display=Display();engine=ConversationEngine(self.lib,display)
        with patch.object(self.lib,'evidence',side_effect=lambda y,end,*args: Evidence(discovery=match('a1',end,end-100))),patch.object(engine.scoped,'match',return_value=None),patch.object(engine.scoped,'support',return_value={'accepted':True,'strong':False}):
            engine.step(self.pcm,101.3);engine.step(self.pcm,101.8)
        with patch.object(self.lib,'evidence',return_value=Evidence()),patch.object(engine.scoped,'match',return_value=None):
            engine.step(self.pcm,101.95)
        self.assertEqual(display.conversation['mode'],'coast')
        with patch.object(self.lib,'evidence',return_value=Evidence(discovery=match('unrelated',102.,.2),can_switch=True)):
            engine.step(self.pcm,102.)
        self.assertIsNone(engine.state.anchor)
        self.assertEqual(display.snapshot(102.)['translated_text'],'')

    def test_scoped_match_uses_actual_postings_below_global_threshold_and_rejects_wrong_audio(self):
        cfg=replace(Config(),min_votes=100)
        lib=Library(self.root/'fingerprints.sqlite',cfg)
        t=np.arange(11025*1.2)/11025
        rng=np.random.default_rng(713)
        y=(.3*chirp(t,170,t[-1],3400)+.09*rng.normal(size=len(t))).astype('float32')
        wav=self.root/'short.wav';sf.write(wav,y,11025,subtype='FLOAT');lib.add(wav,'short')
        with lib.db:
            lib.db.executemany('INSERT INTO meta VALUES(?,?)',[('resource_id','npc'),('audio_revision','acoustic')])
            lib.db.execute('INSERT INTO cue VALUES(?,?,?,?,?,NULL)',(lib.by_id['short'],0,1.2,'Yep','没错'))
        doc=dict(version=1,resource_id='npc',audio_revision='acoustic',clips={'short':dict(context='reply',voice='v',acoustic_id='short')},topics=[])
        catalog=ConversationCatalog(doc,lib);scoped=ScopedMatcher(catalog)
        query=y[-round(.7*11025):]
        self.assertIsNone(lib.match(query,100.))
        found=scoped.match(query,100.,{'short'})
        self.assertIsNotNone(found)
        self.assertTrue(scoped.support(query,100.,found[0])['accepted'])
        self.assertAlmostEqual(found[0].offset_seconds,1.2,delta=.05)
        self.assertIsNone(scoped.match(rng.normal(size=len(query)).astype('float32'),100.,{'short'}))
        faint=(.005*query+rng.normal(0,.2,len(query))).astype('float32')
        self.assertFalse(scoped.support(faint,101.,match('short',101.,1.2))['accepted'])
        self.assertFalse(scoped.support(query,102.,match('short',102.,.3))['accepted'])
        # A deduplicated acoustic row can be a different logical slot. Captions
        # must come from the scoped logical clip, not an arbitrary canonical row.
        with lib.db:
            lib.db.execute('INSERT INTO tracks VALUES(2,?,?,?,?)',('alias','alias',1.2,'{}'))
            lib.db.execute('INSERT INTO cue VALUES(2,0,1.2,?,?,NULL)',('Other text','另一个字幕'))
        lib.tracks[2]=('alias','alias',1.2);lib.by_id['alias']=2
        doc['clips']['alias']=dict(context='other',voice='v2',acoustic_id='short')
        scoped=ScopedMatcher(ConversationCatalog(doc,lib))
        self.assertEqual(scoped.match(query,100.,{'alias'})[0].audio_id,'alias')
        self.assertIsNone(scoped.match(query,100.,{'short','alias'}))
        lib.close()


if __name__=='__main__':unittest.main()
