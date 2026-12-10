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
    def test_protagonists_use_short_names_without_inventing_identity(self):
        from gamesub.police_semantics import normalize_player_effects
        for name,short in (('杰森·杜瓦尔','杰森'),('Jason Duval','杰森'),
                           ('露西娅·卡米诺斯','露西娅'),('Lucia Caminos','露西娅')):
            facts=normalize_player_effects({},[effect('appearance',{'name':name,'identityConfirmed':True})])
            self.assertEqual(facts[0]['values']['name'],short)
            self.assertEqual(normalize_player_effects({},facts),facts)
        facts=normalize_player_effects({},[effect('appearance',{'subjectId':'jason_duval','known':True})])
        self.assertNotIn('name',facts[0]['values'])
    def test_vehicle_source_is_vehicle_only_and_normalizer_is_idempotent(self):
        from gamesub.police_semantics import normalize_player_effects
        doc=RECORDS['audio_100417000_00b9d653']
        facts=project(doc)['_ui_effects']
        self.assertEqual(normalize_player_effects(doc,facts),facts)
        self.assertEqual(normalize_player_effects({},facts),facts)
        snap=self.apply(*facts)
        self.assertEqual(snap['visual']['targetKind'],'vehicle')
        self.assertFalse(snap.get('appearance') or snap.get('appearances'))

    def test_observed_person_recovery_has_one_visual_and_remains_regained(self):
        from gamesub.police_semantics import normalize_player_effects
        facts=[effect('appearance',{'description':'短发'},action_phase='observed')]
        normalized=normalize_player_effects({},facts)
        self.assertEqual(normalize_player_effects({},normalized),normalized)
        self.assertEqual(sum(e['target']=='visual' for e in normalized),1)
        self.apply(effect('visual',{'state':'lost'}))
        snap=self.apply(*normalized)
        self.assertEqual(snap['action']['label'],'重新目视')

    def test_heat_replaces_reported_sight_and_threat_is_not_duplicated(self):
        from gamesub.police_semantics import normalize_player_effects
        doc={'confirmed':{'events':[{'native_rule_name':'dispatch: transition from heat to wanted 1-6 stars'}]}}
        facts=[effect('visual',{'state':'reported'}),effect('threat',{'certainty':'confirmed','label':'确认持械'})]
        result=normalize_player_effects(doc,facts)
        self.assertEqual(normalize_player_effects(doc,result),result)
        visuals=[e for e in result if e['target']=='visual']
        self.assertEqual(len(visuals),1)
        self.assertEqual(visuals[0]['values']['state'],'visual')

    def test_legacy_native_context_projects_one_visual(self):
        from gamesub.police_semantics import normalize_player_effects
        # Exercise the legacy contextual projection with synthetic bound values.
        area = [('in area', 'Example District', '示例街区')]
        cases = (
            ('83cb0576', 2, 'commentary: update - found suspect in a new vehicle',
             [('a color', 'blue', '蓝色'), ('road vehicle class', 'sedan', '轿车')],
             effect('mobility', {'mode': 'vehicle'}), 'vehicle'),
            ('71ffb8ca', 4, 'dispatch: transition from heat to wanted 2 stars',
             area, effect('visual', {'state': 'reported'}), None),
            ('e7d1b232', 5, 'dispatch: transition from heat to wanted 5 stars',
             area, effect('visual', {'state': 'reported'}), None),
        )
        for rule_hash, branch, name, slots, context, target_kind in cases:
            with self.subTest(rule=rule_hash, branch=branch):
                document = dict(
                    metadata_status='verified_event',
                    confirmed=dict(native_rule_hashes=[rule_hash], events=[dict(native_rule_name=name)],
                                   parameters=[dict(slot_name=slot, value_en=en, value_zh=zh,
                                                    value_basis='verified_original_grammar_expansion')
                                               for slot, en, zh in slots]),
                    ui_annotation=dict(schema_version=1, review_status='accepted',
                                       reviewers=['fixture-a', 'fixture-b'], ui_relevance='update',
                                       review_refs=[f'native:data.rpf@1ad43000:{rule_hash}:{branch}'],
                                       contextual_effects=[context]),
                )
                result = project(document)['_ui_effects']
                self.assertEqual(normalize_player_effects(document, result), result)
                visuals = [e['values'] for e in result if e['target'] == 'visual']
                self.assertEqual(len(visuals), 1)
                self.assertEqual(visuals[0]['state'], 'visual')
                if target_kind:
                    self.assertEqual(visuals[0]['targetKind'], target_kind)

    def test_standdown_then_new_case_clears_old_search(self):
        self.apply(effect('wantedPhase',{'state':'inactive'}),effect('search',{'state':'standdown'}))
        snap=self.apply(effect('wantedPhase',{'state':'reported'}),
            effect('mobility',{'mode':'car','model':'新车'}),effect('location',{'place':'新街道','role':'observed'}))
        self.assertNotIn('search',snap)
        self.assertEqual(snap['action']['state'],'reported')
        self.assertEqual(snap['mobility']['model'],'新车')
        self.assertEqual(snap['displayLocation']['place'],'新街道')

    def test_single_person_binding_in_both_arrival_orders(self):
        for subject,first_named in (('jason_duval',False),('jason_duval',True),
                                    ('suspect_single',False),('suspect_single',True)):
            state=PoliceState()
            named=effect('appearance',{'subjectId':subject,'name':'杰森' if subject=='jason_duval' else '',
                                       'identityConfirmed':True})
            anonymous=[effect('appearance',{'marking':'染料包墨迹','description':'短发'}),
                       effect('clothing',{'subjectId':'unattributed','parts':{'top':{'type':'夹克','description':'夹克'}}})]
            self.apply(*( [named] if first_named else anonymous),state=state)
            snap=self.apply(*(anonymous if first_named else [named]),state=state)
            self.assertNotIn('appearance',snap)
            self.assertEqual(len(snap['appearances']),1)
            self.assertTrue(snap['appearances'][0]['dyeMarked'])
            self.assertEqual(snap['clothing'][0]['subjectId'],subject)
            self.assertEqual(snap['appearances'][0]['description'],'短发')
        state=PoliceState()
        self.apply(effect('visual',{'subjectId':'jason_duval','targetKind':'person','state':'visual'}),state=state)
        snap=self.apply(effect('appearance',{'marking':'染料包墨迹'}),state=state)
        self.assertEqual(len(snap['appearances']),1)
        self.assertTrue(snap['appearances'][0]['dyeMarked'])

        state=PoliceState()
        state.status=dict(appearances=[dict(subjectId='jason_duval',updatedAt=10,
            attributes={'hair':dict(description='旧发型',updatedAt=1)})],
            appearance=dict(subjectId='unattributed',updatedAt=9,
            attributes={'hair':dict(description='新发型',updatedAt=9)}))
        self.assertEqual(state.snapshot()['appearances'][0]['description'],'新发型')

    def test_real_action_names_and_direction_only_location(self):
        from gamesub.police_semantics import normalize_player_effects
        for suffix in ('driving recklessly','driving against traffic','vehicle badly damaged'):
            doc={'confirmed':{'events':[{'native_rule_name':'commentary: suspect '+suffix}]}}
            self.assertFalse(normalize_player_effects(doc,[effect('mobility',{'description':'点评'})]))
        source=[effect('location',{'direction':'north','role':'suspect_travel_direction'})]
        self.assertEqual(normalize_player_effects({},source),source)
        for name in ('commentary: update found suspect in a new look top','commentary: suspect is firing at police',
                     'commentary: suspect has drawn pistol','commentary: suspect jumped the fence'):
            doc={'confirmed':{'events':[{'native_rule_name':name}]},'ui_annotation':{'ui_relevance':'update'}}
            result=normalize_player_effects(doc,[effect('mobility',{'mode':'foot'})])
            self.assertEqual(result[-1]['values'].get('targetKind'),'person')
    def test_player_projection_v2(self):
        from gamesub.police_semantics import MELEE_RULES
        for rule in MELEE_RULES:
            doc=dict(ui_annotation=dict(ui_relevance='caption_only',review_refs=['native:data.rpf@1ad43000:'+rule+':0']),confirmed={})
            from gamesub.police_semantics import normalize_reviewed_effects
            facts=normalize_reviewed_effects(doc,[])
            self.assertTrue(any(e['target']=='threat' and e['values']['label']=='确认持械' for e in facts))
            self.assertTrue(any(e['target']=='visual' for e in facts))
        snap=self.apply(effect('visual',{'state':'lost'}),effect('search',{'state':'active'}))
        self.assertEqual(snap['action']['label'],'失去目视 · 搜寻中')
        snap=self.apply(effect('visual',{'state':'visual','targetKind':'person'}))
        self.assertEqual(snap['action']['label'],'重新目视')
        self.assertNotIn('search',snap)
        snap=self.apply(effect('appearance',{'marking':'染料包印记'}))
        self.assertTrue(snap['appearance']['dyeMarked'])
        self.assertEqual(snap['appearance']['marking'],'染料包墨迹')
        self.apply(effect('location',{'place':'在岩脊区','role':'observed'}))
        snap=self.apply(effect('location',{'place':'草丛','role':'observed'}))
        self.assertEqual(snap['displayLocation']['place'],'岩脊区')
        for unit in ('警力','增援','6-2-9','急救','消防'):
            snap=self.apply(effect('deployment',{'unit':unit,'stage':'en_route'}))
            self.assertFalse(snap.get('deployments'))
        snap=self.apply(effect('deployment',{'unit':'空中一号','stage':'returning'}))
        self.assertEqual(snap['deployments'][0]['unit'],'空中单位')
        self.assertEqual(snap['deployments'][0]['direction'],'outbound')
        snap=self.apply(effect('wantedPhase',{'state':'inactive'}),effect('search',{'state':'standdown'}))
        self.assertEqual(snap['action']['label'],'各单位撤回')
        for key in ('mobility','displayLocation','appearance','deployments','threat'):
            self.assertNotIn(key,snap)

    def test_radio_only_events_do_not_renew_action_clock(self):
        snap=self.apply(effect('visual',{'state':'lost'}),at=10)
        action=deepcopy(snap['action'])
        for fact in (effect('majorEvent',{'kind':'officer_down','label':'警员倒地'}),
                     effect('tracker',{'state':'active'}),effect('suspects',{'state':'multiple'}),
                     effect('deployment',{'unit':'警力','stage':'en_route'})):
            snap=self.apply(fact,at=20+self.serial)
            self.assertEqual(snap['action'],action)

    def test_nonweapon_carrying_and_unknown_shooter(self):
        from gamesub.police_semantics import normalize_reviewed_effects
        for item in ('a bag','multiple bags','a box','a six pack of beers','something'):
            doc=dict(ui_annotation=dict(ui_relevance='caption_only',review_refs=[]),
                     confirmed=dict(events=[dict(native_rule_name='commentary: suspect carrying '+item)]))
            self.assertFalse(normalize_reviewed_effects(doc,[]))
        snap=self.actual('audio_6306f0000_02074f84')
        self.assertEqual(snap['threat']['label'],'确认持械')
        self.assertNotIn('visual',snap)
        self.assertFalse(snap.get('appearance') or snap.get('appearances'))

    def test_v2_schema_respects_threat_only_and_global_heat_without_v1_inference(self):
        doc_fire = dict(
            category='police_radio',
            metadata_status='verified_speech_context',
            confirmed=dict(utterance_en="Ah crap! I'm hit."),
            ui_annotation=dict(
                schema_version=2, review_status='accepted', review_policy='single_agent',
                ui_relevance='update', reviewers=['v2_speech_1'], review_refs=['speech:000214'],
                effects=[effect('threat', {'certainty': 'confirmed', 'label': '确认持械'}, action_phase='observed')],
                issues=[], retained_facts=[],
            ),
        )
        proj = project(doc_fire)['_ui_effects']
        self.assertEqual(len(proj), 1)
        self.assertEqual(proj[0]['target'], 'threat')
        state = PoliceState()
        state.apply(dict(confirmed=True, occurrence=1, channel='test', asset_id='v2-fire',
                         updatedAt=10.0, schema_version=2, updates={'_ui_effects': proj}))
        snap = state.snapshot()
        self.assertEqual(snap['threat']['label'], '确认持械')
        self.assertNotIn('visual', snap)
        self.assertFalse(snap.get('appearance') or snap.get('appearances'))

        state.apply(dict(confirmed=True, occurrence=2, channel='test', asset_id='v2-air1',
                         updatedAt=11.0, schema_version=2,
                         updates={'_ui_effects': [effect('visual', {'state': 'visual', 'observerId': 'air_1'})]}))
        doc_heat = dict(
            category='dispatch_central',
            metadata_status='verified_event',
            confirmed=dict(utterance_en='Transition to heat.'),
            ui_annotation=dict(
                schema_version=2, review_status='accepted', review_policy='single_agent',
                ui_relevance='update', reviewers=['v2_native'], review_refs=['native:data.rpf@1ad43000:2ae830eb:0'],
                effects=[effect('wantedPhase', {'state': 'heat'}), effect('visual', {'state': 'lost'})],
                issues=[], retained_facts=[],
            ),
        )
        heat_eff = project(doc_heat)['_ui_effects']
        self.assertEqual(next(e for e in heat_eff if e['target'] == 'visual')['qualifiers'].get('observer_scope'), 'all')
        state.apply(dict(confirmed=True, occurrence=3, channel='test', asset_id='v2-heat',
                         updatedAt=12.0, schema_version=2, updates={'_ui_effects': heat_eff}))
        snap = state.snapshot()
        self.assertEqual(snap['visual']['state'], 'lost')
        self.assertEqual(snap['action']['state'], 'heat_unknown')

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

    def test_alarm_with_known_traits_retains_reported_outline(self):
        snap=self.apply(effect('appearance',{'description':'短发'}),effect('wantedPhase',{'state':'reported'}))
        self.assertEqual(snap['action']['state'],'reported')
        self.assertEqual(snap['action']['label'],'接到报案')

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

    def test_taking_fire_without_eyes_updates_threat_without_new_visual(self):
        self.apply(effect('appearance',{'subjectId':'jason_duval','name':'杰森','identityConfirmed':True}),
                   effect('visual',{'subjectId':'jason_duval','state':'visual'}))
        snap=self.actual('audio_6306f0000_02074f84')
        self.assertIn(snap['visual']['state'],('visual','regained'))
        self.assertEqual(snap['threat']['label'],'确认持械')

    def test_named_identity_allows_anonymous_player_movement(self):
        self.apply(effect('appearance',{'subjectId':'jason_duval','description':'健壮'}),
                   effect('mobility',{'subjectId':'jason_duval','mode':'car','model':'已知车'}))
        snap=self.apply(effect('mobility',{'subjectId':'unattributed','mode':'foot'},subject_scope='unassigned'))
        self.assertEqual(snap['mobility']['mode'],'foot')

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
        self.assertFalse(snap.get('deployments'))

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
