import json
import os
from contextlib import closing
from pathlib import Path
import sqlite3
import tempfile
import unittest

from gamesub.police_metadata import PoliceCatalog, PoliceState, update_from_audio_id
from gamesub.police_ui_metadata import annotation_is_accepted, common_effects, materialize_effects


def effect(target, values, *, operation="set", scope="current", source="unknown", certainty="asserted", **extra):
    return dict(target=target, operation=operation, values=values,
                qualifiers=dict(time_scope=scope, evidence_source=source, certainty=certainty, **extra))


def document(effects, *, reviewers=None, relevance="update", parameters=()):
    return dict(category="police_radio", metadata_status="agent_reviewed_resource_subtitle",
                confirmed=dict(parameters=list(parameters)),
                ui_annotation=dict(review_status="accepted", ui_relevance=relevance,
                    reviewers=reviewers if reviewers is not None else ["author-A", "reviewer-B"],
                    speaker_role="officer", effects=effects))


class ReviewedStateTests(unittest.TestCase):
    def setUp(self):
        self.state = PoliceState()
        self.sequence = 0

    def apply(self, *effects, at=None):
        self.sequence += 1
        stamp = float(at if at is not None else self.sequence)
        self.state.apply(dict(confirmed=True, occurrence=str(self.sequence), updatedAt=stamp,
                              asset_id="test-"+str(self.sequence), updates={"_ui_effects": list(effects)}))
        return self.state.snapshot()

    def test_lost_then_direct_visual_restores_without_static_regained_annotation(self):
        self.apply(effect("visual", {"state":"lost"}, source="officer"))
        result = self.apply(effect("visual", {"state":"visual"}, source="officer"))
        self.assertEqual(result["visual"]["state"], "regained")

    def test_cctv_keeps_direct_lost_then_direct_report_still_restores(self):
        self.apply(effect("visual", {"state":"lost"}, source="officer"))
        interim = self.apply(effect("visual", {"state":"reported"}, source="cctv", scope="unspecified"))
        self.assertEqual(interim["visual"]["state"], "lost")
        result = self.apply(effect("visual", {"state":"visual"}, source="officer"))
        self.assertEqual(result["visual"]["state"], "regained")

    def test_historical_vehicle_cannot_overwrite_newer_confirmed_vehicle(self):
        self.apply(effect("mobility", {"mode":"car","model":"新车","modelKey":"new","colorKey":"blue"}))
        result = self.apply(effect("mobility", {"mode":"car","model":"旧车","modelKey":"old","colorKey":"gold"}, scope="historical"))
        self.assertEqual(result["mobility"]["model"], "新车")
        self.assertEqual(result["mobility"]["updatedAt"], 1)

    def test_repeated_historical_reminder_keeps_observation_clock(self):
        fact = effect("mobility", {"mode":"car","model":"旧车","modelKey":"old"}, scope="historical")
        self.apply(fact, at=10)
        result = self.apply(fact, at=40)
        self.assertEqual(result["mobility"]["updatedAt"], 10)

    def test_replace_police_vehicle_clears_old_model_colour_but_not_appearance_or_visual(self):
        self.apply(effect("mobility", {"mode":"car","model":"旧跑车","modelKey":"old","colorKey":"red","era":"old"}),
                   effect("visual", {"state":"lost"}, source="officer"),
                   effect("appearance", {"description":"健壮","subjectId":"unattributed"}))
        result = self.apply(effect("mobility", {"mode":"unknown","vehicleClass":"警用车辆","vehicleClassKey":"police vehicle"}, operation="replace"))
        self.assertNotIn("model", result["mobility"])
        self.assertNotIn("colorKey", result["mobility"])
        self.assertNotIn("era", result["mobility"])
        self.assertEqual(result["visual"]["state"], "lost")
        self.assertEqual(result["appearance"]["description"], "健壮")

    def test_unit_destination_does_not_become_suspect_location(self):
        self.apply(effect("location", {"place":"嫌犯街道","role":"reported"}))
        result = self.apply(effect("location", {"place":"支援目的地","role":"unit_destination"}),
                            effect("deployment", {"unit":"空中单位","stage":"en_route"}))
        self.assertEqual(result["location"]["place"], "嫌犯街道")
        self.assertEqual(result["deployments"][0]["stage"], "en_route")

    def test_incident_location_never_overwrites_existing_suspect_location(self):
        self.apply(effect("location", {"place":"嫌犯街道","role":"reported"}))
        result = self.apply(effect("location", {"place":"警情地点","role":"incident_site"}, source="witness"))
        self.assertEqual(result["location"]["place"], "嫌犯街道")

    def test_display_location_switches_between_known_and_deployment_without_corrupting_position(self):
        self.apply(effect("location", {"place":"嫌犯街道","role":"last_seen"}))
        result = self.apply(effect("location", {"place":"路口","role":"police_destination"},
                                   scope="future", subject_scope="responding_police_units"))
        self.assertEqual(result["displayLocation"]["kind"], "deployment")
        self.assertEqual(result["displayLocation"]["place"], "路口")
        self.assertEqual(result["location"]["place"], "嫌犯街道")
        result = self.apply(effect("location", {"place":"案发商店","role":"incident_site"},source="witness"))
        self.assertEqual(result["displayLocation"]["kind"], "known")
        self.assertEqual(result["displayLocation"]["place"], "案发商店")
        self.assertEqual(result["location"]["place"], "嫌犯街道")

    def test_route_and_other_entities_are_caption_only_for_the_display_location(self):
        self.apply(effect("location", {"place":"海滩","role":"reported"}))
        for role in ("passed_landmark","suspect_destination","departed_from","officer_incident_site",
                     "abandoned_vehicle_site","caller_origin","victim_location"):
            result = self.apply(effect("location", {"place":"不能顶替的位置","role":role}))
            self.assertEqual(result["displayLocation"]["place"], "海滩", role)

    def test_all_police_location_roles_share_the_deployment_row(self):
        for role in ("unit_destination","police_destination","deployment_destination","support_destination",
                     "search_area","police_search_area","roadblock_site"):
            result = self.apply(effect("location", {"place":role,"role":role}))
            self.assertEqual(result["displayLocation"]["kind"], "deployment", role)

    def test_reported_support_mention_preserves_confirmed_deployment(self):
        self.apply(effect("deployment", {"unit":"空中单位","stage":"on_scene"}))
        result = self.apply(effect("deployment", {"unit":"空中单位","stage":"reported"}))
        self.assertEqual(result["deployments"][0]["stage"], "on_scene")
        self.assertEqual(result["deployments"][0]["updatedAt"], 1)

    def test_location_retraction_also_clears_the_display_projection(self):
        self.apply(effect("location", {"place":"海滩","role":"reported"}))
        result = self.apply(effect("clear", {"scope":"location"},operation="clear"))
        self.assertNotIn("displayLocation", result)

    def test_historical_location_restored_after_deployment_retains_observation_time(self):
        fact = effect("location", {"place":"隧道","role":"last_seen"},scope="historical")
        self.apply(fact,at=10)
        self.apply(effect("location", {"place":"路口","role":"roadblock_site"}),at=20)
        result = self.apply(fact,at=30)
        self.assertEqual(result["displayLocation"]["kind"], "known")
        self.assertEqual(result["displayLocation"]["updatedAt"], 10)
        self.assertEqual(result["displayLocation"]["reportedAt"], 30)

    def test_officer_injury_does_not_infer_death_or_change_wanted_phase(self):
        self.apply(effect("wantedPhase", {"state":"pursuit"}))
        result = self.apply(effect("majorEvent", {"kind":"officer_injured","label":"警员中弹"}))
        self.assertEqual(result["majorEvent"]["kind"], "officer_injured")
        self.assertEqual(result["wantedPhase"]["state"], "pursuit")

    def test_possible_weapon_does_not_become_confirmed(self):
        result = self.apply(effect("threat", {"certainty":"suspected","label":"可能携带武器"}, certainty="possible"))
        self.assertEqual(result["threat"]["certainty"], "suspected")

    def test_future_foot_transition_keeps_present_vehicle(self):
        self.apply(effect("mobility", {"mode":"car","vehicleClass":"汽车"}))
        result = self.apply(effect("mobility", {"mode":"foot"}, scope="future"))
        self.assertEqual(result["mobility"]["mode"], "car")

    def test_two_people_and_two_units_in_one_sentence_survive(self):
        result = self.apply(
            effect("clothing", {"subjectId":"suspect_a","parts":{"top":{"description":"夹克","colorKey":"red"}}}),
            effect("clothing", {"subjectId":"suspect_b","parts":{"headgear":{"description":"棒球帽"}}}),
            effect("deployment", {"unit":"空中单位","stage":"requested"}),
            effect("deployment", {"unit":"战术单位","stage":"en_route"}))
        self.assertEqual({p["subjectId"] for p in result["clothing"]}, {"suspect_a","suspect_b"})
        self.assertEqual({p["unit"] for p in result["deployments"]}, {"空中单位","战术单位"})
        self.assertEqual(result["clothing"][0]["parts"]["top"]["type"], "夹克")

    def test_unknown_location_source_is_not_filled_with_officer(self):
        result = self.apply(effect("location", {"place":"街道","source":"unknown","role":"reported"}))
        self.assertEqual(result["location"]["source"], "")
        self.assertEqual(result["_uiFactMeta"]["location"]["evidence_source"], "unknown")

    def test_scoped_retraction_does_not_clear_unrelated_facts(self):
        self.apply(effect("visual", {"state":"suspected"}), effect("mobility", {"mode":"car","vehicleClass":"汽车"}))
        result = self.apply(effect("clear", {"scope":["suspected_visual"]}, operation="clear"))
        self.assertNotIn("visual", result)
        self.assertEqual(result["mobility"]["vehicleClass"], "汽车")

    def test_standdown_clears_without_inventing_inactive(self):
        self.apply(effect("visual", {"state":"visual"}))
        result = self.apply(effect("clear", {"scope":"all"}, operation="clear"),
                            effect("search", {"state":"standdown"}))
        self.assertNotIn("visual", result)
        self.assertNotIn("wantedPhase", result)
        self.assertEqual(result["search"]["state"], "standdown")

    def test_specific_other_shooter_does_not_clear_the_current_target_visual(self):
        self.apply(effect("visual", {"state":"visual"}, source="officer"))
        result = self.apply(effect("visual", {"state":"lost"}, source="officer", subject_scope="shooter"))
        self.assertEqual(result["visual"]["state"], "visual")

    def test_officers_own_movement_does_not_become_suspect_movement(self):
        self.apply(effect('mobility',{'mode':'car','model':'嫌犯车辆'}))
        result=self.apply(effect('mobility',{'mode':'foot'},subject_scope='speaker_unit'))
        self.assertEqual(result['mobility']['mode'],'car')

    def test_unattributed_player_updates_known_suspects_vehicle(self):
        self.apply(effect("appearance", {"subjectId":"suspect_a","description":"嫌犯A外观"}),
                   effect("mobility", {"mode":"vehicle","vehicleClass":"汽车"}))
        result = self.apply(effect("mobility", {"mode":"on_foot"}, operation="replace", subject_scope="unassigned_male"))
        self.assertEqual(result["mobility"]["mode"], "foot")

    def test_partial_vehicle_description_preserves_known_mode_and_model(self):
        self.apply(effect("mobility", {"mode":"vehicle","model":"已通报车型"}))
        result = self.apply(effect("mobility", {"modifier":"破损"}))
        self.assertEqual(result["mobility"]["model"], "已通报车型")
        self.assertIn("破损", result["mobility"]["description"])

    def test_swimming_and_airborne_display_without_guessing_a_boat_or_aircraft(self):
        result = self.apply(effect("mobility", {"mode":"swimming"}, operation="replace"))
        self.assertEqual(result["mobility"]["description"], "游泳")
        self.assertEqual(result['mobility']['mode'],'foot')
        self.assertEqual(result['mobility']['reportedMode'],'swimming')
        self.assertEqual(self.state.status['mobility']['mode'],'swimming')
        result = self.apply(effect("mobility", {"mode":"airborne"}, operation="replace"))
        self.assertEqual(result["mobility"]["description"], "空中移动")
        self.assertEqual((result["mobility"]["mode"], result["mobility"]["reportedMode"]), ("foot", "airborne"))
        self.assertEqual(self.state.status["mobility"]["mode"], "airborne")
        result = self.apply(effect("mobility", {"mode":"aircraft", "model":"直升机"}, operation="replace"))
        self.assertEqual(result["mobility"]["mode"], "aircraft")
        self.assertNotIn("reportedMode", result["mobility"])
        self.assertIn("直升机", result["mobility"]["description"])

    def test_appearance_attributes_merge_and_clear_locally_for_explicit_person(self):
        self.apply(effect("appearance", {"subjectId":"suspect_a","description":"健壮"}),
                   effect("appearance", {"subjectId":"suspect_a","description":"太阳镜","attribute":"eyewear"}),
                   effect("appearance", {"subjectId":"suspect_a","description":"秃头","attribute":"hair"}))
        result = self.apply(effect("appearance", {"subjectId":"suspect_a","attribute":"eyewear"}, operation="clear"))
        person = result["appearances"][0]
        self.assertEqual(person["description"], "健壮 · 秃头")
        self.assertNotIn("eyewear", person["attributes"])

    def test_unattributed_appearance_combines_single_player_reports(self):
        self.apply(effect("appearance", {"subjectId":"unattributed","description":"秃头","attribute":"hair"}))
        result = self.apply(effect("appearance", {"subjectId":"unattributed","description":"太阳镜","attribute":"eyewear"}))
        self.assertEqual(result["appearance"]["description"], "秃头 · 太阳镜")

    def test_confirmed_named_people_keep_separate_appearance_updates(self):
        self.apply(effect("appearance", {"subjectId":"jason_duval", "identityConfirmed":True, "name":"杰森"}))
        self.apply(effect("appearance", {"subjectId":"lucia_caminos", "identityConfirmed":True, "name":"露西娅"}))
        result = self.apply(effect("appearance", {"subjectId":"jason_duval", "attribute":"eyewear", "description":"太阳镜"}))
        people = {p["subjectId"]:p for p in result.get("appearances", [])}
        self.assertEqual(set(people), {"jason_duval", "lucia_caminos"})
        self.assertEqual(people["jason_duval"]["description"], "太阳镜")
        self.assertEqual(people["lucia_caminos"]["description"], "")
        self.assertEqual(people["lucia_caminos"]["updatedAt"], 2)

    def test_single_disabled_air_unit_does_not_erase_fleet_on_scene(self):
        self.apply(effect("deployment", {"unit":"空中单位","stage":"on_scene"}))
        result = self.apply(effect("deployment", {"unit":"空中单位","stage":"unavailable", "instanceScope":"single_unspecified","label":"一架直升机受损"}))
        self.assertEqual(result["deployments"][0]["stage"], "on_scene")
        self.assertEqual(result["majorEvent"]["label"], "一架直升机受损")

    def test_future_arrival_does_not_become_arrived(self):
        result = self.apply(effect("deployment", {"unit":"战术单位","stage":"on_scene"}, scope="future"))
        self.assertNotIn("deployments", result)

    def test_suspect_destination_does_not_become_current_location(self):
        self.apply(effect("location", {"place":"当前路段","role":"reported"}))
        result = self.apply(effect("location", {"place":"正在前往的机场","role":"suspect_destination"}))
        self.assertEqual(result["location"]["place"], "当前路段")

    def test_missing_reporter_does_not_retract_another_units_backup(self):
        self.apply(effect("deployment", {"unit":"空中单位","stage":"en_route"}))
        result = self.apply(effect("clear", {"scope":"deployment","unit":"空中单位","reference":"speaker_last_backup_request"}, operation="clear"))
        self.assertEqual(result["deployments"][0]["stage"], "en_route")

    def test_possible_report_cannot_replace_asserted_vehicle_or_location(self):
        self.apply(effect("mobility", {"mode":"car","model":"已确认车型"},source="officer"),
                   effect("location", {"place":"已确认位置","source":"officer"},source="officer"))
        result = self.apply(effect("mobility", {"mode":"foot"},operation="replace",certainty="possible"),
                            effect("location", {"place":"可能匹配位置"},certainty="possible"))
        self.assertEqual(result["mobility"]["model"],"已确认车型")
        self.assertEqual(result["location"]["place"],"已确认位置")

    def test_same_utterance_unattributed_hair_and_colour_both_survive(self):
        result = self.apply(effect("appearance", {"subjectId":"unattributed","attribute":"hair","description":"短发"}),
                            effect("appearance", {"subjectId":"unattributed","attribute":"hair_color","description":"黑色"}))
        self.assertEqual(result["appearance"]["description"],"短发 · 黑色")

    def test_same_utterance_unattributed_garments_both_survive(self):
        result = self.apply(effect("clothing", {"subjectId":"unattributed","parts":{"headgear":{"type":"帽子"}}}),
                            effect("clothing", {"subjectId":"unattributed","parts":{"top":{"type":"夹克"}}}))
        self.assertEqual(set(result["clothing"][0]["parts"]),{"headgear","top"})

    def test_native_standdown_scope_clears_all_police_hud(self):
        self.apply(effect("mobility", {"mode":"car"}),effect("threat", {"label":"确认持械"}))
        result = self.apply(effect("clear", {"scope":"all_police_hud"},operation="clear"))
        self.assertNotIn("mobility",result)
        self.assertNotIn("threat",result)

    def test_first_direction_only_report_is_retained_without_inventing_place(self):
        result = self.apply(effect("location", {"role":"route","direction":"向北"}))
        self.assertEqual(result["location"]["direction"],"向北")
        self.assertFalse(result["location"]["place"])

    def test_severe_vehicle_damage_description_is_preserved(self):
        self.apply(effect("mobility", {"mode":"car","model":"已通报车型"}))
        result = self.apply(effect("mobility", {"description":"车辆严重受损"}))
        self.assertIn("车辆严重受损",result["mobility"]["description"])
        self.assertIn("已通报车型",result["mobility"]["description"])

    def test_ordinary_unit_notice_does_not_cut_off_active_officer_casualty(self):
        self.apply(effect("majorEvent", {"kind":"officer_killed","label":"警员阵亡"}),at=10)
        result = self.apply(effect("deployment", {"unit":"空中单位","stage":"unavailable","instanceScope":"single_unspecified"}),at=11)
        self.assertEqual(result["majorEvent"]["kind"],"officer_killed")

    def test_possible_identity_does_not_create_a_confirmed_badge(self):
        result=self.apply(effect('appearance',{'subjectId':'unattributed','identityConfirmed':True},certainty='possible'))
        self.assertFalse(result['appearance'].get('identityConfirmed'))
        self.assertTrue(result['appearance']['identityCandidate'])

    def test_third_suspect_is_kept_in_data_but_not_in_two_person_hud(self):
        result=self.apply(effect('appearance',{'subjectId':'suspect_c','description':'第三人原生描述'}))
        self.assertEqual(result['appearances'],[])
        self.assertEqual(self.state.status['appearances'][0]['subjectId'],'suspect_c')

    def test_possibility_reaches_existing_hud_value_without_mutating_raw_facts(self):
        result=self.apply(effect('location',{'place':'某街道'},certainty='possible'))
        self.assertEqual(result['location']['place'],'可能：某街道')
        self.assertEqual(self.state.status['location']['place'],'某街道')


class BindingTests(unittest.TestCase):
    def test_single_agent_policy_requires_explicit_policy_and_real_annotation(self):
        initial=dict(review_status='annotated',ui_relevance='update',effects=[effect('visual',{'state':'reported'})])
        doc=document(initial['effects'],reviewers=['author-A'])
        self.assertFalse(annotation_is_accepted(doc))
        doc['ui_annotation']['review_policy']='single_agent'
        self.assertTrue(annotation_is_accepted(doc))
        doc['ui_annotation']['review_status']='pending'
        self.assertFalse(annotation_is_accepted(doc))

    def test_untyped_clothing_is_reported_before_reaching_the_reducer(self):
        values,issues=materialize_effects({'effects':[effect('clothing',{'subjectId':'unattributed','parts':{'top':['浅灰色T恤']}})]},{})
        self.assertFalse(values)
        self.assertIn('typed objects',issues[0]['reason'])

    def test_legacy_literal_garment_is_wrapped_without_inventing_a_colour(self):
        values,issues=materialize_effects({'effects':[effect('clothing',{'subjectId':'unattributed','parts':{'headgear':'面罩'}})]},{})
        self.assertFalse(issues)
        part=values[0]['values']['parts']['headgear']
        self.assertEqual(part['type'],'面罩')
        self.assertNotIn('colorKey',part)

    def test_duplicate_different_slot_values_are_not_arbitrarily_selected(self):
        params = [{"slot_name":"street","value_en":s,"value_zh":s,"value_basis":"verified_original_grammar_expansion"} for s in ("First","Second")]
        effects, issues = materialize_effects({"effects":[effect("location", {"place":{"slot":["street"]}})]},
                                             {"confirmed":{"parameters":params}})
        self.assertEqual(effects, [])
        self.assertIn("Conflicting", issues[0]["reason"])

    def test_missing_weak_effect_does_not_drop_unambiguous_fact(self):
        record = {"effects":[effect("mobility", {"vehicleClass":"警用车辆"}),
                             effect("location", {"place":{"slot":["street"]}})]}
        effects, issues = materialize_effects(record, {})
        self.assertEqual(effects[0]["values"]["vehicleClass"], "警用车辆")
        self.assertEqual(len(effects), 1)
        self.assertEqual(len(issues), 1)

    def test_colour_uses_verified_english_key_and_place_keeps_native_value(self):
        params = [dict(slot_name="a color",value_en="a gold",value_zh="金色",value_basis="verified_original_grammar_expansion"),
                  dict(slot_name="street",value_en="Main St",value_zh="主街",value_basis="verified_original_grammar_expansion")]
        record = {"effects":[effect("mobility", {"colorKey":{"slot":["a color"],"transform":"color_key"}}),
                             effect("location", {"place":{"slot":["street"],"transform":"place_name"}})]}
        effects, issues = materialize_effects(record, {"confirmed":{"parameters":params}})
        self.assertFalse(issues)
        self.assertEqual(effects[0]["values"]["colorKey"], "gold")
        self.assertEqual(effects[1]["values"]["place"], "主街")

    def test_alias_intersection_keeps_only_common_facts(self):
        visual, phase = effect("visual", {"state":"visual"}), effect("wantedPhase", {"state":"pursuit"})
        self.assertEqual(common_effects([[visual,phase],[visual]]), [visual])

    def test_reported_and_observed_verbs_do_not_remove_the_same_fact(self):
        a=effect('visual',{'state':'lost'},action_phase='reported')
        b=effect('visual',{'state':'lost'},action_phase='observed')
        self.assertEqual(common_effects([[a],[b]]),[a])
        b['qualifiers']['time_scope']='historical'
        self.assertEqual(common_effects([[a],[b]]),[])

    def test_shared_boat_mode_survives_different_generic_display_names(self):
        a=effect('mobility',{'mode':'boat','vehicleClass':'船'},action_phase='reported')
        b=effect('mobility',{'mode':'boat','vehicleClass':'船只'},action_phase='observed')
        self.assertEqual(common_effects([[a],[b]])[0]['values'],{'mode':'boat'})

    def test_same_place_uses_native_english_when_chinese_labels_differ(self):
        a=effect('location',{'place':'译名A','placeKey':'jiffirent','placeLabelEn':'JiffiRent','role':'reported'},action_phase='reported')
        b=effect('location',{'place':'译名B','placeKey':'jiffirent','placeLabelEn':'JiffiRent','role':'observed'},action_phase='observed')
        value=common_effects([[a],[b]])[0]['values']
        self.assertEqual(value['place'],'JiffiRent')
        self.assertEqual(value['role'],'reported')

    def test_english_display_capitalization_is_not_a_fact_conflict(self):
        a=effect('location',{'place':'加油站','placeKey':'gas station','placeLabelEn':'Gas Station','role':'passed_landmark'})
        b=effect('location',{'place':'加油站','placeKey':'gas station','placeLabelEn':'gas station','role':'passed_landmark'})
        self.assertEqual(common_effects([[a],[b]]),[a])

    def test_exact_weapon_condition_uses_verified_leaf_value(self):
        heavy = effect("threat", {"certainty":"confirmed","label":"重武装嫌犯"})
        record = {"effects":[],"conditional_effects":[{"when":{"slot_equals":{
            "slot":"a weapon class","values":["a heavy machine gun","an RPG"]}},"effects":[heavy]}]}
        doc = {"confirmed":{"parameters":[dict(slot_name="outer",value_en="weapon",value_basis="verified_original_grammar_expansion",
            children=[dict(slot_name="a weapon class",value_en="an RPG")])]}}
        effects, issues = materialize_effects(record,doc)
        self.assertFalse(issues)
        self.assertEqual(effects,[heavy])
        doc["confirmed"]["parameters"][0]["children"][0]["value_en"]="a pistol"
        self.assertEqual(materialize_effects(record,doc)[0],[])

    def test_composed_subject_binding_requires_real_native_parent(self):
        record = {"effects":[effect("clothing", {"subjectId":"inherit_composed_subject","parts":["top"]}, operation="clear")]}
        values, _ = materialize_effects(record,{"confirmed":{"parameters":[dict(slot_name="second suspect is",value_en="Second suspect is",value_basis="verified_original_grammar_expansion")]}})
        self.assertEqual(values[0]["values"]["subjectId"],"suspect_b")
        values, _ = materialize_effects(record,{})
        self.assertEqual(values[0]["values"]["subjectId"],"unattributed")

    def test_localized_display_metadata_does_not_make_aliases_disagree(self):
        a = effect('appearance', {'description':'短发', 'descriptionEn':'Short hair'})
        b = effect('appearance', {'description':'短发', 'descriptionEn':'Short haircut'})
        common, = common_effects([[a], [b]])
        self.assertEqual(common['values'], {'description':'短发'})
        same, = common_effects([[a], [a]])
        self.assertEqual(same['values']['descriptionEn'], 'Short hair')

    def test_composite_road_vehicle_uses_actual_bicycle_leaf(self):
        params=[dict(slot_name="a road vehicle class",value_en="on a bicycle",value_basis="verified_original_grammar_expansion",children=[
            dict(slot_name="a bicycle class",value_en="a bicycle",value_zh="一辆自行车")])]
        record={"effects":[effect("mobility",{"mode":"vehicle","vehicleClass":{"slot":["a road vehicle class"],"transform":"vehicle_name"}})]}
        values,issues=materialize_effects(record,{"confirmed":{"parameters":params}})
        self.assertFalse(issues)
        self.assertEqual(values[0]["values"]["mode"],"bicycle")
        self.assertEqual(values[0]["values"]["vehicleClass"],"自行车")
        self.assertEqual(values[0]["values"]["vehicleClassKey"],"bicycle")
        self.assertEqual(values[0]["values"]["vehicleClassEn"],"bicycle")


class CatalogTests(unittest.TestCase):
    def catalog(self, docs):
        base = Path(os.environ.get("POLICE_METADATA_TEST_DIR", Path(__file__).resolve().parents[1]/"local/police-ui-metadata-tests"))
        base.mkdir(parents=True, exist_ok=True)
        tmp = tempfile.TemporaryDirectory(dir=base)
        self.addCleanup(tmp.cleanup)
        path = Path(tmp.name)/"catalog.sqlite"
        with closing(sqlite3.connect(path)) as db, db:
            db.executescript("pragma user_version=3; create table audio_metadata(asset_id text primary key,metadata_json text not null);")
            db.executemany("insert into audio_metadata values(?,?)", [(k,json.dumps(v)) for k,v in docs.items()])
        catalog = PoliceCatalog(path)
        self.addCleanup(catalog.close)
        return catalog

    def test_semantic_review_does_not_forge_native_association(self):
        cat = self.catalog({"a":document([effect("visual", {"state":"visual"}, source="officer")])})
        report = cat.resolve(("a",))
        self.assertTrue(report["confirmed"])
        self.assertTrue(report["semantic_review_verified"])
        self.assertFalse(report["native_association_verified"])
        self.assertEqual(report["metadata_status"], ["agent_reviewed_resource_subtitle"])

    def test_one_agent_without_independent_review_cannot_activate_metadata(self):
        cat = self.catalog({"a":document([effect("visual", {"state":"visual"})], reviewers=["author-A"])})
        report = cat.resolve(("a",))
        self.assertFalse(report["confirmed"])
        self.assertEqual(report["updates"], {})

    def test_unconfirmed_audio_never_applies_even_accepted_metadata(self):
        cat = self.catalog({"a":document([effect("visual", {"state":"visual"})])})
        result = update_from_audio_id(cat, PoliceState(), "a", confirmed=False, timestamp=1, occurrence="a")
        self.assertIsNone(result["status"])

    def test_current_public_interface_reads_reviewed_effects(self):
        cat = self.catalog({"a":document([effect("mobility", {"mode":"unknown","vehicleClass":"警用车辆"}, operation="replace")])})
        result = update_from_audio_id(cat, PoliceState(), "a", confirmed=True, timestamp=1, occurrence="a")
        self.assertEqual(result["status"]["mobility"]["vehicleClass"], "警用车辆")

    def test_aliases_with_distinct_updates_apply_only_the_shared_effect(self):
        seen = effect("visual", {"state":"visual"}, source="officer")
        cat = self.catalog({"a":document([seen,effect("wantedPhase", {"state":"pursuit"})]),
                            "b":document([seen])})
        report = cat.resolve(("a","b"))
        self.assertEqual(report["updates"]["_ui_effects"], [seen])
        self.assertFalse(report["alias_metadata_agrees"])

    def test_caption_only_still_has_an_explicit_reviewed_record(self):
        cat = self.catalog({"a":document([], relevance="caption_only")})
        report = cat.resolve(("a",))
        self.assertTrue(report["semantic_review_verified"])
        self.assertEqual(report["updates"], {"_ui_effects":[]})

    def test_complete_native_identity_reports_apply_the_reviewed_identity(self):
        for subject, name in (("jason_duval", "杰森"), ("lucia_caminos", "露西娅")):
            for with_priors in (False, True):
                rule = "dispatch: suspect known" + (" with priors" if with_priors else "") + " - " + subject.replace("_", " ")
                with self.subTest(rule=rule):
                    item = effect("appearance", {"subjectId":subject, "identityConfirmed":True, "name":name})
                    doc = document([])
                    doc["metadata_status"] = "verified_event"
                    doc["confirmed"]["events"] = [{"event_id":442,"native_rule_name":rule}]
                    doc["ui_annotation"].update(application_scope="composed_only", contextual_effects=[item])
                    cat = self.catalog({"a":doc})
                    report = dict(cat.resolve(("a",)), updatedAt=10, occurrence=1)
                    state = PoliceState()
                    state.apply(report)
                    snapshot = state.snapshot()
                    people = snapshot.get("appearances", []) + [snapshot.get("appearance", {})]
                    self.assertTrue(any(p.get("name") == name and p.get("identityConfirmed") for p in people))

    def test_contextual_identity_fragment_without_the_native_identity_rule_stays_inert(self):
        item = effect("appearance", {"subjectId":"jason_duval", "identityConfirmed":True, "name":"杰森"})
        for rule in (None, "dispatch: suspect spotted in location"):
            doc = document([])
            doc["metadata_status"] = "verified_event"
            doc["confirmed"]["events"] = [{"event_id":442,"native_rule_name":rule}] if rule else []
            doc["ui_annotation"].update(application_scope="composed_only", contextual_effects=[item])
            self.assertEqual(self.catalog({"a":doc}).resolve(("a",))["updates"], {"_ui_effects":[]})

    def test_native_identity_rule_cannot_promote_a_conflicting_or_unverified_subject(self):
        for status, subject in (("agent_reviewed_resource_subtitle", "jason_duval"),
                                ("verified_event", "lucia_caminos")):
            doc = document([])
            doc["metadata_status"] = status
            doc["confirmed"]["events"] = [{"event_id":442,"native_rule_name":"dispatch: suspect known - jason duval"}]
            doc["ui_annotation"].update(application_scope="composed_only", contextual_effects=[
                effect("appearance", {"subjectId":subject, "identityConfirmed":True, "name":"姓名"})])
            self.assertEqual(self.catalog({"a":doc}).resolve(("a",))["updates"], {"_ui_effects":[]})


if __name__ == "__main__":
    unittest.main()
