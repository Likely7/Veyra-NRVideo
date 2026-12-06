"""Regressions for reviewed facts crossing police knowledge/action boundaries."""
from copy import deepcopy
import json
from pathlib import Path
import unittest

from gamesub.police_metadata import PoliceState, project

RECORDS = json.loads((Path(__file__).parent/'fixtures/police_relations_metadata.json').read_text(encoding='utf-8'))


def effect(target, values, *, operation='set', time='current', certainty='asserted', **qualifiers):
    return dict(target=target, operation=operation, values=values,
                qualifiers=dict(time_scope=time, certainty=certainty, evidence_source='officer', **qualifiers))


class RelationsTests(unittest.TestCase):
    def setUp(self):
        self.state = PoliceState()
        self.serial = 0

    def apply(self, *effects, at=None, state=None, channel='test'):
        self.serial += 1
        state = state or self.state
        state.apply(dict(confirmed=True, occurrence=self.serial, channel=channel,
                         asset_id='test-'+str(self.serial), updatedAt=float(at or self.serial),
                         updates={'_ui_effects':list(effects)}))
        return state.snapshot()

    def actual(self, aid, *, at=None):
        doc=RECORDS[aid]
        return self.apply(*project(doc).get('_ui_effects',[]), at=at)

    def test_complete_native_statements_apply_reviewed_facts(self):
        for aid, target in [('audio_100417000_00b9d653','mobility'),
                            ('audio_101f9000_1992a68c','tracker'),
                            ('audio_20a43000_0cf713a3','appearance'),
                            ('audio_3c686000_059cc3b7','appearance'),
                            ('audio_100417000_179a897a','clothing'),
                            ('audio_102126000_19e6bfcd','threat'),
                            ('audio_101f81000_1658ab6d','threat'),
                            ('audio_100417000_18d199e8','wantedPhase')]:
            with self.subTest(aid=aid):
                self.assertTrue(any(e['target']==target for e in project(RECORDS[aid])['_ui_effects']))

    def test_recovered_sight_and_wanted_frame_share_the_new_contact(self):
        self.apply(effect('wantedPhase',{'state':'visual_lost'}),effect('visual',{'state':'lost'}))
        snap=self.apply(effect('visual',{'state':'visual'}))
        self.assertEqual(snap['visual']['state'],'regained')
        self.assertEqual(snap['wantedStyle']['state'],'pursuit')
        snap=self.apply(effect('visual',{'state':'lost'}))
        self.assertEqual(snap['wantedStyle']['state'],'visual_lost')

    def test_new_alarm_cannot_downgrade_current_direct_contact(self):
        self.apply(effect('visual',{'state':'visual'}))
        snap=self.apply(effect('wantedPhase',{'state':'reported'}))
        self.assertEqual(snap['wantedStyle']['state'],'pursuit')

    def test_phase_alone_does_not_invent_sight_or_appearance(self):
        snap=self.apply(effect('wantedPhase',{'state':'pursuit'}))
        self.assertNotIn('visual',snap)
        self.assertFalse(any(x.get('known') for x in snap.get('appearances',[])))

    def test_actual_person_tail_recovers_sight_without_invented_details(self):
        self.apply(effect('visual',{'state':'lost'}))
        snap=self.actual('audio_3116ed000_0bd38fe8')
        self.assertEqual(snap['visual']['state'],'regained')
        people=snap.get('appearances',[])+[snap.get('appearance',{})]
        self.assertTrue(any(p.get('known') for p in people))
        self.assertFalse(any(p.get('description') or p.get('name') for p in people))

    def test_taking_fire_without_eyes_does_not_attach_unknown_shooter_to_target(self):
        self.apply(effect('appearance',{'subjectId':'jason_duval','name':'杰森','identityConfirmed':True}),
                   effect('visual',{'subjectId':'jason_duval','state':'visual'}))
        snap=self.actual('audio_6306f0000_02074f84')
        self.assertIn(snap['visual']['state'],('visual','regained'))
        self.assertNotIn('threat',snap)

    def test_named_people_participate_in_bound_object_protection(self):
        self.apply(effect('appearance',{'subjectId':'jason_duval','description':'健壮'}),
                   effect('mobility',{'subjectId':'jason_duval','mode':'car','model':'已知车'}))
        snap=self.apply(effect('mobility',{'subjectId':'unattributed','mode':'foot'},subject_scope='unassigned'))
        self.assertEqual(snap['mobility']['model'],'已知车')

    def test_historical_person_does_not_replace_current_person(self):
        self.apply(effect('appearance',{'subjectId':'jason_duval','description':'健壮'}))
        snap=self.apply(effect('appearance',{'subjectId':'jason_duval','description':'瘦弱'},time='historical'))
        self.assertEqual(snap['appearances'][0]['description'],'健壮')
        self.assertEqual(snap['appearances'][0]['updatedAt'],1)

    def test_clear_appearance_clears_current_storage_and_derived_knowledge(self):
        self.apply(effect('appearance',{'subjectId':'jason_duval','name':'杰森','identityConfirmed':True}))
        snap=self.apply(effect('clear',{'scope':'appearance'},operation='clear'))
        self.assertFalse(snap.get('appearances'))
        self.assertFalse(snap.get('appearance'))

    def test_identity_and_markings_are_recognizable_without_a_description(self):
        for person in ({'subjectId':'jason_duval','name':'杰森','identityConfirmed':True},
                       {'subjectId':'suspect_a','marking':'染料包墨迹'}):
            snap=self.apply(effect('appearance',person),effect('wantedPhase',{'state':'heat'}),state=PoliceState())
            self.assertEqual(snap['wantedStyle']['state'],'heat_known')

    def test_threats_do_not_cross_people_or_downgrade_confirmed_weapon(self):
        self.apply(effect('threat',{'subjectId':'suspect_a','certainty':'confirmed','label':'确认持械'}))
        snap=self.apply(effect('threat',{'subjectId':'suspect_b','certainty':'suspected','label':'可能持械'}))
        self.assertEqual(snap['threat']['subjectId'],'suspect_a')
        self.assertEqual(snap['threat']['certainty'],'confirmed')

    def test_location_display_admits_the_same_valid_facts_as_the_backend(self):
        self.apply(effect('location',{'place':'A','role':'observed'}))
        for incoming in (effect('location',{'place':'B','role':'reported'},certainty='possible'),
                         effect('location',{'place':'B','role':'last_seen'},time='historical')):
            snap=self.apply(incoming)
            self.assertEqual(snap['displayLocation']['place'],'A')
            self.assertEqual(snap['displayLocation']['updatedAt'],1)

    def test_additional_support_keeps_units_already_on_scene(self):
        self.apply(effect('deployment',{'unit':'特警','stage':'on_scene'}))
        snap=self.apply(effect('deployment',{'unit':'特警','stage':'requested','additional':True},time='future'))
        self.assertEqual(snap['deployments'][0]['stage'],'on_scene')
        self.assertTrue(snap.get('deploymentPlans'))

    def test_return_orders_keep_direction_and_do_not_claim_completed_departure(self):
        snap=self.actual('audio_3dd50000_1e76bc93')
        item=snap['deployments'][0]
        self.assertEqual(item['stage'],'ordered')
        self.assertEqual(item['direction'],'outbound')

    def test_old_vehicle_tracker_does_not_follow_a_new_vehicle(self):
        self.apply(effect('mobility',{'mode':'car','model':'旧车'},operation='replace'),
                   effect('tracker',{'state':'active','active':True,'trackedObject':'vehicle'}))
        snap=self.apply(effect('mobility',{'mode':'car','model':'新车'},operation='replace'))
        self.assertFalse(snap.get('tracker',{}).get('active'))
        self.assertNotEqual(snap.get('tracker',{}).get('state'),'active')

    def test_one_observer_losing_sight_does_not_erase_another_observer(self):
        self.apply(effect('visual',{'state':'visual','observerId':'ground_1'}))
        self.apply(effect('visual',{'state':'visual','observerId':'air_1'}))
        snap=self.apply(effect('visual',{'state':'lost','observerId':'air_1'}))
        self.assertIn(snap['visual']['state'],('visual','regained'))
        snap=self.apply(effect('visual',{'state':'lost'},observer_scope='all'))
        self.assertEqual(snap['visual']['state'],'lost')

    def test_vehicle_sight_does_not_imply_person_appearance(self):
        snap=self.apply(effect('visual',{'state':'visual','targetKind':'vehicle'}),
                        effect('mobility',{'mode':'car','model':'车辆'}))
        self.assertFalse(any(p.get('known') for p in snap.get('appearances',[])))

    def test_late_independent_fact_survives_and_newer_conflicting_fact_wins(self):
        self.apply(effect('mobility',{'mode':'car','model':'新车'}),at=11,channel='central')
        snap=self.apply(effect('appearance',{'subjectId':'suspect_a','description':'健壮'}),at=10,channel='officer')
        self.assertEqual(snap['appearances'][0]['description'],'健壮')
        self.assertEqual(snap['appearances'][0]['updatedAt'],10)
        self.assertEqual(snap['mobility']['model'],'新车')
        snap=self.apply(effect('mobility',{'mode':'foot'}),at=9,channel='late')
        self.assertEqual(snap['mobility']['model'],'新车')

    def test_late_report_cannot_resurrect_information_before_clear(self):
        self.apply(effect('clear',{'scope':'all'},operation='clear'),at=20)
        snap=self.apply(effect('appearance',{'subjectId':'suspect_a','description':'旧描述'}),at=19,channel='late')
        self.assertFalse(snap.get('appearances'))

    def test_repeat_report_keeps_fact_clock_and_history_is_bounded(self):
        report=dict(confirmed=True,occurrence='same',channel='voice',updatedAt=1,
                    updates={'_ui_effects':[effect('appearance',{'subjectId':'suspect_a','known':True})]})
        self.state.apply(report);before=self.state.snapshot();self.state.apply(report)
        self.assertEqual(self.state.snapshot(),before)
        for n in range(2,170):self.apply(at=n)
        self.assertLessEqual(len(self.state._history),128)

    def test_scoped_person_clear_preserves_the_other_person_and_anonymous_report(self):
        self.apply(effect('appearance',{'subjectId':'jason_duval','description':'健壮'}),
                   effect('appearance',{'subjectId':'lucia_caminos','description':'短发'}),
                   effect('appearance',{'subjectId':'unattributed','description':'未知归属描述'}))
        snap=self.apply(effect('clear',{'scope':'appearance','subjectId':'jason_duval'},operation='clear'))
        self.assertEqual([p['subjectId'] for p in snap['appearances']],['lucia_caminos'])
        self.assertEqual(snap['appearance']['description'],'未知归属描述')

    def test_post_clear_historical_reminder_does_not_resurrect_retracted_identity(self):
        self.apply(effect('appearance',{'subjectId':'jason_duval','description':'错误匹配'}))
        self.apply(effect('clear',{'scope':'appearance','subjectId':'jason_duval'},operation='clear'))
        snap=self.apply(effect('appearance',{'subjectId':'jason_duval','description':'错误匹配'},time='historical'))
        self.assertFalse(snap.get('appearances'))

    def test_ambiguous_old_observer_is_not_proof_another_unit_still_sees_target(self):
        self.apply(effect('visual',{'state':'visual'}))
        snap=self.apply(effect('visual',{'state':'lost','observerId':'air_1'}))
        self.assertEqual(snap['visual']['state'],'lost')

    def test_same_sentence_pedestrian_sight_supports_generic_appearance(self):
        snap=self.apply(effect('visual',{'state':'visual'}),effect('mobility',{'mode':'foot'}))
        self.assertTrue(snap['appearance']['known'])
        other=PoliceState()
        self.apply(effect('mobility',{'mode':'foot'}),state=other)
        snap=self.apply(effect('visual',{'state':'visual','targetKind':'vehicle'}),state=other)
        self.assertFalse(snap.get('appearance',{}).get('known'))

    def test_generic_knowledge_does_not_overwrite_actual_description_or_get_retimed(self):
        self.apply(effect('appearance',{'subjectId':'suspect_a','description':'短发'}),
                   effect('visual',{'subjectId':'suspect_a','state':'visual','targetKind':'person'}))
        snap=self.apply(effect('deployment',{'unit':'特警','stage':'en_route'}))
        self.assertEqual(snap['appearances'][0]['description'],'短发')
        self.assertEqual(snap['appearances'][0]['updatedAt'],1)
        self.assertEqual(snap['appearances'][0]['knownUpdatedAt'],1)

    def test_unknown_or_unlinked_scope_reference_cannot_activate_context(self):
        doc=deepcopy(RECORDS['audio_100417000_00b9d653'])
        doc['confirmed']['native_rule_hashes']=['different-rule']
        self.assertEqual(project(doc)['_ui_effects'],[])
        doc=deepcopy(RECORDS['audio_100417000_00b9d653'])
        doc['ui_annotation']['review_refs']=['native:data.rpf@1ad43000:92b5bd06:0']
        doc['confirmed']['native_rule_hashes']=['92b5bd06']
        self.assertEqual(project(doc)['_ui_effects'],[])

    def test_reviewed_following_cannot_override_a_conflicting_alias_definition(self):
        doc=deepcopy(RECORDS['audio_3116ed000_0bd38fe8'])
        doc['ui_annotation']['review_refs'].append('speech:unreviewed-alternative')
        self.assertFalse(any(e['target']=='visual' for e in project(doc)['_ui_effects']))

    def test_contextual_alternatives_are_rebound_before_taking_common_facts(self):
        doc=deepcopy(RECORDS['audio_100417000_00b9d653'])
        doc['confirmed'].update(native_rule_hashes=['5da5d9ac','dc1d731d'],
            events=[dict(event_id=1,native_rule_name='dispatch: suspect known - jason duval'),
                    dict(event_id=2,native_rule_name='dispatch: suspect known - lucia caminos')],grammar_expansions=[])
        doc['ui_annotation']['review_refs']=['native:data.rpf@1ad43000:5da5d9ac:0',
                                             'native:data.rpf@1ad43000:dc1d731d:0']
        # The old compiler concatenates contextual alternatives. Neither this
        # concatenation nor the fact that both branches are complete is proof
        # which identity the shared recording confirms.
        doc['ui_annotation']['contextual_effects']=[
            effect('appearance',{'subjectId':'jason_duval','name':'杰森','identityConfirmed':True}),
            effect('appearance',{'subjectId':'lucia_caminos','name':'露西娅','identityConfirmed':True})]
        self.assertEqual(project(doc)['_ui_effects'],[])
        doc['confirmed']['native_rule_hashes']=['5da5d9ac']
        doc['confirmed']['events']=doc['confirmed']['events'][:1]
        doc['ui_annotation']['review_refs']=['native:data.rpf@1ad43000:5da5d9ac:0',
                                             'native:data.rpf@1ad43000:5da5d9ac:1']
        facts=project(doc)['_ui_effects']
        self.assertEqual(len(facts),1)
        self.assertEqual(facts[0]['values']['subjectId'],'jason_duval')

    def test_initial_global_clear_is_still_a_barrier_against_old_reminders(self):
        self.apply(effect('clear',{'scope':'all'},operation='clear'))
        snap=self.apply(effect('appearance',{'subjectId':'suspect_a','description':'旧案描述'},time='historical'))
        self.assertFalse(snap.get('appearances'))

    def test_permission_to_disengage_is_not_an_inbound_unit(self):
        aid=next(aid for aid,doc in RECORDS.items() if '0c365c72' in doc['confirmed'].get('native_rule_hashes',[]))
        snap=self.actual(aid)
        unit=snap['deployments'][0]
        self.assertIn(unit['stage'],('authorized','ordered'))
        self.assertEqual(unit['direction'],'outbound')

    def test_exact_source_recoveries_keep_their_association_flags_and_bound_values(self):
        for aid,visual in [('audio_f2ee000_00f1b870','reported'),('audio_3733d000_16c95ed9','reported')]:
            with self.subTest(aid=aid):
                doc=deepcopy(RECORDS[aid]);before=deepcopy(doc)
                self.assertEqual(doc['metadata_status'],'source_candidate')
                facts=project(doc)['_ui_effects']
                self.assertTrue(any(e['target']=='visual' and e['values']['state']==visual for e in facts))
                self.assertTrue(any(e['target']=='location' and e['values'].get('place') for e in facts))
                self.assertEqual(doc,before)


if __name__=='__main__':
    unittest.main()
