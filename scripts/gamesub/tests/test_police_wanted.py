"""Native radio metadata -> wanted phase -> matching HUD outline state."""
from copy import deepcopy
import json
from pathlib import Path
import unittest
from gamesub.police_metadata import PoliceState, project

RECORDS = {d['asset_id']: d for d in json.loads((Path(__file__).parent/'fixtures/police_wanted_metadata.json').read_text(encoding='utf-8'))['records']}
HEAT = 'audio_100417000_07e20e72'
PURSUIT = 'audio_100417000_000aa8c9'
QUIET_HEAT = 'audio_1368a000_16b37916'
CRIME = 'audio_100417000_00316574'
ALARM = 'audio_100417000_03b75cc3'
STAND_DOWN = 'audio_1ce0f000_03634655'


class WantedMetadataTests(unittest.TestCase):
    def apply(self, state, delta, stamp=100, confirmed=True):
        state.apply(dict(confirmed=confirmed, updates=delta, updatedAt=stamp, occurrence=stamp))
        return state.snapshot()

    def test_real_phase_events_not_star_count_aliases(self):
        self.assertEqual(project(RECORDS[HEAT])['wantedPhase']['state'], 'heat')
        # The same genuine asset has both one-star and three-star rule matches.
        # They agree on pursuit but cannot establish a numerical wanted level.
        delta = project(RECORDS[PURSUIT])
        self.assertEqual(delta['wantedPhase']['state'], 'pursuit')
        self.assertEqual(delta['visual']['state'], 'visual')
        self.assertNotIn('stars', delta['wantedPhase'])

    def test_real_stand_down_clears_previous_search_and_is_not_lost_visual(self):
        state = PoliceState()
        self.apply(state, project(RECORDS[PURSUIT]))
        self.assertEqual(project(RECORDS[STAND_DOWN]), dict(clear=True, search=dict(state='standdown')))
        snapshot = self.apply(state, project(RECORDS[STAND_DOWN]), 101)
        self.assertEqual(set(snapshot), {'search','lastReport','action','wantedStyle'})
        self.assertEqual(snapshot['search'], dict(state='standdown',updatedAt=101))
        self.assertNotIn('clear', project(RECORDS[ALARM]))

    def test_real_speech_context_confirmation_also_restores_white_pursuit(self):
        for aid in ['audio_306966000_123f3214','audio_306966000_1aee692b']:
            delta = project(RECORDS[aid])
            self.assertEqual(delta['visual']['state'],'visual')
            self.assertEqual(delta['wantedPhase']['state'],'pursuit')

    def test_cancelled_identity_or_unable_to_id_is_not_proof_of_heat_or_inactive(self):
        for aid in ['audio_306966000_166b0784','audio_35fbee000_083efd8c']:
            self.assertNotIn('wantedPhase',project(RECORDS[aid]))

    def test_initial_crime_and_automated_alarm_use_distinct_native_phases(self):
        state = PoliceState()
        self.assertEqual(self.apply(state, project(RECORDS[CRIME]))['wantedStyle']['state'], 'reported')
        self.assertEqual(self.apply(state, project(RECORDS[ALARM]),101)['wantedStyle']['state'], 'visual_lost')
        self.assertNotIn('visual', state.snapshot())  # An alarm is not eye contact.

    def test_unknown_and_known_heat_choose_hollow_and_filled_red(self):
        state = PoliceState()
        self.assertEqual(self.apply(state, project(RECORDS[HEAT]))['wantedStyle']['state'], 'heat_unknown')
        self.assertEqual(self.apply(state, dict(clothing=dict(subjectId='suspect_a',parts=dict(
            top=dict(description='蓝色上衣',type='上衣',colorKey='blue')))),101)['wantedStyle']['state'], 'heat_known')
        self.assertEqual(self.apply(state, project(RECORDS[PURSUIT]),102)['wantedStyle']['state'], 'pursuit')
        self.assertEqual(self.apply(state, project(RECORDS[QUIET_HEAT]),103)['wantedStyle']['state'], 'heat_known')

    def test_confirmed_traits_do_not_expire_into_unknown_by_silence(self):
        state = PoliceState()
        self.apply(state, dict(clothing=dict(subjectId='suspect_a',parts=dict(
            top=dict(description='蓝色上衣',type='上衣',colorKey='blue')))))
        snapshot = self.apply(state, project(RECORDS[HEAT]),101)
        style = deepcopy(snapshot['wantedStyle'])
        self.apply(state,dict(threat=dict(label='确认持械',certainty='confirmed')),1000)
        self.assertEqual(state.snapshot()['wantedStyle'],style)

    def test_arms_officer_down_and_arriving_support_cannot_create_red_phase(self):
        for delta in [dict(threat=dict(label='确认持械',certainty='confirmed')),
                      dict(majorEvent=dict(kind='officer_down',label='警员倒地')),
                      dict(deployment=dict(unit='空中单位',stage='on_scene'))]:
            state = PoliceState()
            snapshot = self.apply(state,delta)
            self.assertNotIn('wantedStyle',snapshot)
            self.assertNotIn('wantedPhase',snapshot)

    def test_provisional_or_older_report_cannot_undo_confirmed_phase(self):
        state = PoliceState()
        snapshot = self.apply(state,project(RECORDS[PURSUIT]))
        self.assertEqual(self.apply(state,project(RECORDS[HEAT]),101,False),snapshot)
        self.assertEqual(self.apply(state,project(RECORDS[HEAT]),99),snapshot)

    def test_unverified_metadata_never_changes_wanted_style(self):
        document = deepcopy(RECORDS[HEAT]);document['metadata_status']='unverified'
        self.assertEqual(project(document),{})

    def test_plain_foot_movement_is_not_an_identifying_feature(self):
        state = PoliceState()
        self.apply(state,dict(mobility=dict(mode='foot',description='徒步')))
        self.assertEqual(self.apply(state,project(RECORDS[HEAT]),101)['wantedStyle']['state'],'heat_unknown')


if __name__ == '__main__':
    unittest.main()
