"""Reviewed sentence-scope corrections and limited implied facts for police HUD.

The 2026-12-06 relation audit reviewed all 448 native rules / 2,550 source
templates. These 488 complete-proposition branches already have accepted,
bound facts in contextual_effects. The three location-only fragment rules
are deliberately absent. This registry never recognizes audio or guesses
new values from a matching word. Canonical PCM aliases still use consensus.
"""
from copy import deepcopy

# Exact reviewed utterances, not live keyword triggers. Some were originally
# caption-only even though they explicitly report ongoing visual pursuit.
PERSON_FOLLOWING = frozenset(('speech:035162', 'speech:030177',
    'speech:030470', 'speech:030807'))
VISIBLE_FOLLOWING = PERSON_FOLLOWING | {'speech:002158'}
PERSON_CONTACT = frozenset(('speech:000459', 'speech:003655', 'speech:005031',
    'speech:005676', 'speech:015124', 'speech:019944', 'speech:021104',
    'speech:022847', 'speech:023591', 'speech:029471', 'speech:029476',
    'speech:029485', 'speech:029490', 'speech:029496', 'speech:032841',
    'speech:032854', 'speech:032860', 'speech:021105'))
UNKNOWN_SHOOTER = frozenset(('speech:000551', 'speech:021844', 'speech:023096'))


def _native_branch(reference):
    if not str(reference).startswith('native:'):
        return None
    try:
        archive, rule, index = reference[7:].rsplit(':', 2)
        return archive, rule, int(index)
    except (ValueError, AttributeError):
        return None


def _standalone(reference):
    key = _native_branch(reference)
    return bool(key and key[2] in STANDALONE_NATIVE_BRANCHES.get(key[0], {}).get(key[1], ()))


def _unbound(value):
    if isinstance(value, dict):
        return 'slot' in value or any(_unbound(v) for v in value.values())
    if isinstance(value, list):
        return any(_unbound(v) for v in value)
    return value == 'inherit_composed_subject'


def normalize_reviewed_effects(document, effects):
    """Repair reviewed scope/actor errors before alias consensus and state merge."""
    annotation = document['ui_annotation']
    refs = set(annotation.get('review_refs', []))
    result = deepcopy(effects)
    if annotation.get('schema_version', 1) >= 2:
        global_heat = any(e.get('target') == 'wantedPhase' and e.get('values', {}).get('state') == 'heat'
                          for e in result)
        for item in result:
            if (global_heat and item.get('target') == 'visual'
                    and item.get('values', {}).get('state') == 'lost'
                    and not item.get('values', {}).get('observerId')
                    and not item.get('qualifiers', {}).get('observer_id')):
                item.setdefault('qualifiers', {})['observer_scope'] = 'all'
        return sanitize_player_effects(result)
    # A complete sentence must be linked to its exact reviewed source branch.
    # Do not pick a convenient branch from several incompatible associations.
    verified = document.get('metadata_status') in (
        'verified_event', 'verified_speech_context', 'verified_grammar_no_event_id')
    linked = set(document.get('confirmed',{}).get('native_rule_hashes',[]))
    exact_source = annotation.get('association_basis') == 'exact_resource_text_native_grammar_match'
    if (annotation.get('ui_relevance') == 'update' and (verified or exact_source)
            and refs and annotation.get('contextual_effects')
            and all(_standalone(ref) and (exact_source or _native_branch(ref)[1] in linked) for ref in refs)
            and not annotation.get('issues')):
        # Old catalogs concatenated contextual alternatives and discarded
        # their boundaries. Rebind each reviewed branch independently before
        # taking common facts; never promote that concatenation wholesale.
        from .police_scope_recipes import RECIPES, BRANCH_RECIPES, RECOVERED_PARAMETERS
        from .police_ui_metadata import materialize_effects, common_effects
        alternatives=[]
        if exact_source and len(refs) == 1:
            # With one reviewed parent there is no alternative boundary to
            # reconstruct. Keep its already-bound official parameter values.
            alternatives.append([deepcopy(e) for e in annotation['contextual_effects']
                                 if not _unbound(e.get('values',{}))])
        else:
            recovered=RECOVERED_PARAMETERS.get((tuple(sorted(refs)),document.get('confirmed',{}).get('utterance_en','')), {})
            for ref in sorted(refs):
                archive,rule,index=_native_branch(ref)
                record=RECIPES[BRANCH_RECIPES[archive][rule][index]]
                view=document
                if ref in recovered:
                    view=deepcopy(document)
                    view['confirmed']['parameters']=deepcopy(recovered[ref])
                facts,issues=materialize_effects(record,view)
                alternatives.append([] if issues else [e for e in facts if not _unbound(e.get('values',{}))])
        for item in common_effects(alternatives):
            if item not in result:
                result.append(item)

    def observed(target, values):
        return dict(target=target, operation='set', values=values,
                    qualifiers=dict(time_scope='current', certainty='asserted',
                        evidence_source='officer', subject_scope='suspect', action_phase='observed'))

    if annotation.get('ui_relevance') in ('update', 'caption_only'):
        if refs and refs <= VISIBLE_FOLLOWING:
            # An explicit no-visual statement in the same sentence wins.
            if not any(e.get('target') == 'visual' and e.get('values', {}).get('state') == 'lost'
                       for e in result):
                values = dict(state='visual')
                if refs & PERSON_FOLLOWING:
                    values['targetKind'] = 'person'
                result.append(observed('visual', values))
        if refs and refs <= PERSON_CONTACT:
            result.append(observed('appearance', dict(subjectId='unattributed', known=True,
                                                      knowledgeKind='person_contact')))

    native = {_native_branch(ref)[1] for ref in refs if _native_branch(ref)}
    global_heat = any(e.get('target') == 'wantedPhase' and e.get('values',{}).get('state') == 'heat'
                      for e in result)
    for item in result:
        target = item.get('target')
        values = item.setdefault('values', {})
        q = item.setdefault('qualifiers', {})
        if refs & UNKNOWN_SHOOTER and target in ('visual', 'threat'):
            q['subject_scope'] = 'shooter'
        if 'a6a3d11a' in native and target in ('visual', 'appearance', 'clear'):
            # Not seeing the driver says nothing about sight of the vehicle,
            # or the already known identity of a different person.
            q['subject_scope'] = 'unidentified_driver'
        if refs == {'speech:000525'} and target == 'visual':
            values['observerId'] = 'air_1'
        if (global_heat and target == 'visual' and values.get('state') == 'lost'
                and not values.get('observerId') and not q.get('observer_id')):
            q['observer_scope'] = 'all'
        if target == 'deployment':
            if native == {'0a4bfc64'}:
                values['additional'] = True
            if native == {'f9868186'} or values.get('label') in ('空中单位奉命返航','空中单位奉命停止行动'):
                values.update(direction='outbound', action='stand_down' if any(
                    _native_branch(ref) and _native_branch(ref)[1:] == ('f9868186', 2)
                    for ref in refs) or values.get('label') == '空中单位奉命停止行动' else 'return_to_base')
            elif native == {'0c365c72'} or values.get('label') in ('准许脱离追捕','命令脱离追捕'):
                values.update(direction='outbound',action='stand_down')
            elif values.get('stage') in ('returning', 'withdrawing', 'withdrawn'):
                values['direction'] = 'outbound'
        if target == 'tracker' and native == {'07f42b49'}:
            values['trackedObject'] = 'vehicle'
    # A request to confirm an action is not an order or proof it happened.
    if refs and all(_native_branch(ref) and _native_branch(ref)[1:] == ('f9868186', 4) for ref in refs):
        result = [e for e in result if e.get('target') != 'deployment']
    return normalize_player_effects(document, result)


MELEE_RULES = frozenset(('2fc5c9b8','51c895a1','73ec6e80','59e083fc','6a9e92d1',
    '7311ddbc','8c5aee90','9a388664','c99bcd0c','e76fb975'))
MICRO_LOCATIONS = frozenset(('草丛','灌木丛','树林','屋顶','电梯内','楼下','楼上','楼梯',
    '车后','车道','水里','水中','草地','死胡同','高架下'))
SUPPORT_UNITS = frozenset(('空中单位','特警','战术单位','国安局','军方','坦克','路障',
    '警犬','水上单位','海岸警卫队'))


def sanitize_player_effects(effects, names=()):
    """Enforce HUD display vocabulary without synthesizing V1-era inferred facts."""
    import re
    result = deepcopy(effects)
    for e in result:
        v = e.setdefault('values', {})
        e.setdefault('qualifiers', {})
        if e.get('target') == 'appearance' and isinstance(v.get('name'), str) and v['name'].strip():
            v['name'] = {'杰森·杜瓦尔': '杰森', 'jason duval': '杰森',
                         '露西娅·卡米诺斯': '露西娅', 'lucia caminos': '露西娅'}.get(v['name'].strip().casefold(), v['name'])
        if e.get('target') == 'threat' and e.get('operation', 'set') != 'clear':
            v['label'] = ('重武器' if any(w in v.get('label', '') for w in ('重武', 'RPG', '榴弹', '爆炸', '手雷', '燃烧瓶'))
                          else '确认持械' if v.get('certainty') == 'confirmed' else '疑似持械')
        if e.get('target') == 'appearance' and '染料' in v.get('marking', ''):
            v.update(dyeMarked=True, marking='染料包墨迹')
        if e.get('target') == 'deployment':
            unit = v.get('unit', '')
            if unit.startswith('空中') or re.search(r'\bair\b', unit, re.I):
                unit = '空中单位'
            unit = {'军方增援': '军方', '坦克支援': '坦克', '警犬单位': '警犬', '绳降单位': '战术单位', '狙击单位': '战术单位'}.get(unit, unit)
            v['unit'] = unit
            if v.get('stage') in ('returning', 'withdrawing', 'withdrawn'):
                v['direction'] = 'outbound'
        if e.get('target') == 'location' and isinstance(v.get('place'), str) and v['place']:
            v['place'] = re.sub(r'^(?:at the\s+|at\s+|在|位于)+', '', v.get('place', ''), flags=re.I).strip()
    filtered = [e for e in result if not (
        e.get('target') == 'deployment' and e.get('values', {}).get('unit') not in SUPPORT_UNITS
        or e.get('target') == 'location' and e.get('values', {}).get('place') in MICRO_LOCATIONS
        or e.get('target') == 'mobility' and any('vehicle badly damaged' in n or 'suspect driving recklessly' in n or 'suspect driving against traffic' in n for n in names))]
    unique = []
    for e in filtered:
        if e not in unique:
            unique.append(e)
    return unique


def normalize_player_effects(document, effects):
    """Project accepted game combat reports into the player HUD vocabulary."""
    import re
    result = deepcopy(effects)
    annotation = document.get('ui_annotation', {})
    refs = set(annotation.get('review_refs', []))
    native = {_native_branch(ref)[1] for ref in refs if _native_branch(ref)}
    confirmed = document.get('confirmed', {})
    native.update(confirmed.get('native_rule_hashes', []))
    names = {r.get('native_rule_name','').lower() for key in ('events','grammar_expansions')
             for r in confirmed.get(key,[])}
    if annotation.get('schema_version', 1) >= 2:
        return sanitize_player_effects(result, names=names)
    text = confirmed.get('utterance_en','').lower().replace('’', "'")
    def fact(target, values):
        return dict(target=target, operation='set', values=values,
                    qualifiers=dict(time_scope='current',certainty='asserted',
                                    evidence_source='officer',subject_scope='suspect'))
    lost = bool(refs & UNKNOWN_SHOOTER or re.search(r"can't see|cannot see|lost visual|no visual|lost sight", text)
                or any(e.get('target') == 'visual' and e.get('values',{}).get('state') == 'lost' for e in result))
    melee = bool(native) and native <= MELEE_RULES
    def ensure_visual(kind=None):
        if not any(e.get("target") == "visual" and e.get("values",{}).get("state") in ("visual","regained") for e in result):
            result.append(fact("visual",dict(state="visual",**({"targetKind":kind} if kind else {}))))
    if (melee or refs & UNKNOWN_SHOOTER) and not any(
            e.get("target") == "threat" and e.get("values",{}).get("certainty") == "confirmed" for e in result):
        result.append(fact("threat",dict(certainty="confirmed",label="确认持械")))
    vehicle_found = "commentary: update - found suspect in a new vehicle" in names
    if result and not lost and vehicle_found:
        for e in result:
            if e.get("target") == "visual":
                e["values"]["targetKind"] = "vehicle"
        ensure_visual("vehicle")
    scene_actions=("commentary: update found suspect in a new look", "commentary: suspect put on a ",
        "commentary: suspect took off a ", "commentary: suspect has drawn ",
        "commentary: suspect has equipped heavy weapon", "commentary: suspect now using weapon",
        "commentary: suspect is aiming firearm", "commentary: suspect is firing at",
        "commentary: suspect is shooting at", "commentary: suspect throwing ",
        "commentary: suspect climbing ", "commentary: suspect jumped the fence",
        "commentary: suspect running across ", "commentary: suspect using a parachute")
    if result and not lost and annotation.get("ui_relevance") == "update" and any(
            n.startswith(action) for n in names for action in scene_actions):
        ensure_visual("person")
    if melee and not lost:
        ensure_visual("person")
    if result and any("transition from heat to wanted" in n for n in names) and not lost:
        result = [e for e in result if not (e.get("target") == "visual"
                  and e.get("values",{}).get("state") in ("reported","suspected"))]
        ensure_visual()
    if not lost and not vehicle_found and any(e.get("target") in ("appearance","clothing","threat")
            and e.get('qualifiers',{}).get('subject_scope') not in ('shooter','unidentified_driver')
            and e.get("qualifiers",{}).get("evidence_source") == "officer"
            and e.get("qualifiers",{}).get("action_phase") == "observed"
            and e.get("qualifiers",{}).get("time_scope") == "current"
            and e.get("qualifiers",{}).get("certainty") == "asserted"
            for e in result):
        ensure_visual("person")
    if any('suspect abandoned vehicle' in n for n in names):
        result = [e for e in result if e.get('target') != 'mobility']
        result.append(fact('mobility',dict(mode='foot')))
    if any('suspect runs through roadblock' in n for n in names):
        result.append(dict(target='deployment',operation='clear',values=dict(unit='路障')))
    return sanitize_player_effects(result, names=names)

# Archive and original template index are both part of the reviewed key.
STANDALONE_NATIVE_BRANCHES = {
    'data.rpf@1ad43000': {
        '04e24135': (1, 6),
        '06425230': (0, 1, 2, 3),
        '07f42b49': (0, 1, 2),
        '0a4bfc64': (0, 1, 2, 3, 4, 5),
        '0bddd2d7': (0, 1, 2, 3, 4, 5),
        '0c17625e': (0, 1, 2, 3, 4, 5),
        '0c365c72': (0, 1, 2, 3),
        '0f4d83c4': (0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11),
        '109ef3d5': (0, 1, 2),
        '10a2802d': (0, 1),
        '118b061d': (0, 1, 2),
        '13f58e43': (0, 1, 2),
        '184947ac': (0, 1, 2, 3, 4, 5),
        '1e63fc3f': (0, 1, 2, 3, 4, 5),
        '1f27f941': (0, 1, 2),
        '20aa4f5a': (0, 1, 2, 3, 4),
        '20d907d0': (0, 1, 2, 3, 4, 5, 6),
        '21ff50c9': (0, 1, 2, 3),
        '231751cb': (0, 2, 4),
        '23c95471': (0, 1, 2, 3, 4),
        '262092b5': (0, 1, 2, 3, 4, 5, 6),
        '2ae830eb': (0, 1, 2, 3, 4, 5),
        '2e2a8ada': (0, 1, 2),
        '303a3a2b': (0, 1, 2, 3, 4),
        '370558c0': (0, 1, 2, 3, 4),
        '3a32eabf': (0, 1),
        '3b45c04d': (0, 1, 2, 3),
        '407936e8': (3,),
        '438daaf9': (0, 1, 2, 3),
        '47c518e0': (0, 1, 2, 3, 4),
        '4c8c10e5': (0, 1, 2, 3, 4, 5),
        '4c8f6e7f': (0, 1, 2, 3, 4),
        '509de175': (0, 1, 2, 3, 4, 5, 6),
        '531b5dd5': (0, 1, 2, 3, 4),
        '54cea6be': (0, 1, 2, 3, 4, 5, 6, 7, 8),
        '57f7ebb5': (0, 1, 2, 3, 4),
        '5b32738f': (0, 1, 2),
        '5b8b48e0': (0, 1, 2, 3, 4, 5),
        '5baf7674': (0, 1, 2, 3, 4),
        '5da5d9ac': (0, 1, 2, 3, 4),
        '5e6df800': (0, 1, 2, 3, 4, 5, 6, 7, 8, 9),
        '5f495d17': (0, 1, 2, 3, 4, 5, 6),
        '6a0471fe': (0, 1, 2, 3),
        '6d3e05f1': (0, 1, 2, 3, 4, 5, 6, 7, 8),
        '6eed6a2d': (0, 1, 2, 3),
        '70cdecd9': (0, 1, 2, 3, 4, 5, 6),
        '70f59909': (0, 1, 2, 3),
        '71ffb8ca': (0, 1, 2, 3, 4, 5),
        '75c672d8': (0, 1, 2, 3, 4, 5, 6, 7, 8),
        '7d6e578c': (0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11),
        '7ef5a559': (0, 1, 2, 3, 4, 5, 6, 7),
        '83cb0576': (0, 1, 2, 3, 4),
        '84f8f17f': (0, 1, 2, 3),
        '8b7125ec': (0, 1, 2),
        '91fc8bc3': (0, 1, 2),
        '9a9a387c': (0, 1, 2, 3),
        '9b129635': (0, 1, 2, 3),
        '9db45c2d': (0, 1, 2, 3, 4, 5),
        '9e6e5308': (0, 1, 2, 3, 4, 5, 6, 7, 8, 9),
        '9f26cbb0': (0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12),
        'a13a77a8': (0, 1, 2, 3, 4),
        'a42ce6b4': (0, 1, 2, 3, 4, 5),
        'a4b1f090': (5,),
        'a9237e19': (0, 1, 2, 3),
        'ac14f3e6': (0, 1, 2),
        'b35b2a60': (0, 1, 2, 3, 4),
        'bd964180': (0, 1, 2),
        'bf1c6c32': (0, 1, 2, 3, 4),
        'c0fc6d0e': (0, 1, 2, 3, 4, 5, 6),
        'c31ef2f8': (0, 1, 2, 3, 4),
        'c4251b2c': (0, 1, 2, 3),
        'c5834636': (0, 1, 2),
        'cb0f158b': (1, 2, 4),
        'd07298da': (0, 1, 2),
        'd192ef00': (0, 1, 2, 3, 4, 5, 6),
        'd258c479': (0, 1, 2, 3, 4, 5, 6),
        'dc1d731d': (0, 1, 2, 3, 4),
        'e7d1b232': (0, 1, 2, 3, 4, 5, 6),
        'eaa586a8': (0, 1, 2, 3),
        'ebdaf402': (0, 1, 2, 3, 4, 5, 6),
        'edf57901': (0, 1, 2, 3, 4, 5, 6),
        'ef638a0a': (0, 1, 2),
        'f0a7ca24': (3, 9),
        'f1c7e5fe': (0, 1, 2, 3, 4),
        'f3d21b12': (0, 1, 2, 3, 4),
        'f51a4cf3': (0, 1, 2, 3),
    },
    'data.rpf@1ad85000': {
        '2e2a8ada': (0, 1, 2, 3),
        '4c8f6e7f': (0, 1, 2, 3),
        '6303c71f': (0, 1, 2, 3, 4, 5),
        '6eed6a2d': (0, 1, 2),
        '7525dc4d': (0, 1, 2, 3, 4, 5),
        '85acb5a1': (0, 1, 2, 3, 4),
        '88e3ba11': (0, 1, 2, 3),
        'afd4c30e': (0, 1, 2, 3),
        'bdf5dbcc': (0, 1, 2, 3, 4),
        'e08e4c01': (0, 1, 2, 3),
    },
}
