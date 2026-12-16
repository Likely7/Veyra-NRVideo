"""Bind reviewed sentence facts and apply their limited HUD effects.

This module does not recognize audio, infer a wanted level, or execute model
output. The catalog supplies reviewed records after acoustic confirmation.
"""
from collections import Counter
from copy import deepcopy
import json
import re

from .police_clothing import clothing_update, merge_clothing

TARGETS = frozenset(("visual", "wantedPhase", "search", "mobility", "location",
    "appearance", "clothing", "threat", "suspects", "deployment", "majorEvent",
    "tracker", "clear"))
OPERATIONS = frozenset(("set", "replace", "clear", "extract_native_clothing"))
TIME_SCOPES = frozenset(("current", "historical", "future", "unspecified", "event_time"))
SOURCES = frozenset(("officer", "witness", "cctv", "tracker", "unknown"))
PARAMETER_BASES = frozenset(("verified_original_grammar_expansion", "exact_resource_text_native_grammar_match"))
NON_SUSPECT_LOCATIONS = frozenset(("unit_destination", "police_destination",
    "deployment_destination", "support_destination", "officer_incident",
    "officer_incident_site", "abandoned_vehicle_site", "departed_from",
    "unit_approach", "search_area", "unit_position", "police_route",
    "police_origin", "roadblock_site", "evidence_tampering_site",
    "passed_landmark", "passed_obstacle", "collision_site", "vehicle_takeover_site",
    "suspect_destination", "destination", "entered_building", "caller_origin", "report_origin",
    "located_vehicle_site", "last_seen_vehicle_site", "business_lockdown_area", "police_search_area",
    "suspect_vehicle_route", "mass_casualty_site", "body_found", "vehicle_found",
    "intended_hiding_place", "intended_movement", "intended_destination", "event_origin"))
DEPLOYMENT_LOCATIONS = frozenset(("unit_destination", "police_destination",
    "deployment_destination", "support_destination", "search_area", "police_search_area",
    "roadblock_site", "business_lockdown_area", "unit_area", "police_operating_area",
    "police_road_closure", "police_breach_target", "unit_search_area", "unit_response_area",
    "police_watch_area", "police_response_site", "perimeter_area", "road_closure",
    "roadblock_location", "police_operation", "verification_area", "unit_position",
    "unit_location", "police_position"))
KNOWN_LOCATIONS = frozenset(("reported", "observed", "last_seen", "last_sighting", "last_reported",
    "possible_sighting", "possible_vicinity", "recorded_sighting", "last_reported_vicinity",
    "nearby", "last_seen_generic_site", "possible_presence", "outside", "beyond",
    "suspect_at_large_area", "camera_sighting", "entered_area", "reported_inside",
    "caller_reported", "alarm_site", "relative_position", "possible_location",
    "incident", "incident_site", "last_reported_incident_site", "possible_incident_site"))
SUBJECT_ALIASES = {"unassigned": "unattributed", "unknown": "unattributed",
    "suspect": "suspect_single", "first": "suspect_a", "second": "suspect_b"}
VEHICLE_SLOTS = {name:mode for stem,mode in (("automobile class","car"),
    ("automobile model","car"),("bicycle class","bicycle"),("motorcycle class","motorcycle"),
    ("aircraft class","aircraft"),("boat class","boat")) for name in (stem,'a '+stem)}
APPEARANCE_SLOTS = {'a ethnicity presenting gender':'demographics','ethnicity presenting gender':'demographics',
    'presenting gender':'gender','suspect build':'build','suspect age':'age',
    'suspect height':'height','suspect descriptor':'descriptor'}
MODE_ALIASES = {'on_foot':'foot','parachuting':'parachute'}
VALUE_ENUMS = {
    ('visual','state'):frozenset(('visual','regained','lost','reported','suspected')),
    ('wantedPhase','state'):frozenset(('reported','responding','pursuit','visual_lost','heat','inactive')),
    ('search','state'):frozenset(('active','ordered','requested','standdown')),
    ('mobility','mode'):frozenset(('unknown','vehicle','car','foot','bicycle','motorcycle','boat','aircraft',
        'airborne','parachute','train','swimming')),
    ('threat','certainty'):frozenset(('suspected','confirmed')),
    ('suspects','state'):frozenset(('identified','multiple','split')),
    ('tracker','state'):frozenset(('active','lost','restored')),
    ('deployment','stage'):frozenset(('requested','ordered','authorized','dispatched','en_route','arriving',
        'on_scene','expected','withdrawing','withdrawn','unavailable','returning','refueling','deploying','reported')),
    ('majorEvent','kind'):frozenset(('officer_down','officer_injured','officer_killed','radio_report','unit_report')),
}


class AnnotationError(ValueError):
    pass


def annotation_is_accepted(document):
    value = document.get("ui_annotation", {})
    required = 1 if value.get('review_policy') == 'single_agent' else 2
    return (value.get("review_status") == "accepted"
        and len(set(value.get("reviewers", []))) >= required
        and value.get("ui_relevance") in ("update", "caption_only", "needs_evidence"))


def _key(value):
    return json.dumps(value, ensure_ascii=False, sort_keys=True, separators=(",", ":"))


def _place_key(value):
    value=re.sub(r'^(?:(?:in|on|at|near)\s+)?(?:the\s+)?','',str(value).strip(),flags=re.I)
    return ' '.join(value.casefold().split())


# Optional original-language labels are presentation data, not independent
# evidence about the suspect or vehicle. Keep them only when aliases agree.
ORIGINAL_LABELS = frozenset(('typeEn', 'colorEn', 'modelEn', 'vehicleClassEn', 'descriptionEn',
    'modifierEn', 'eraEn', 'colorLabelEn', 'markingEn', 'nameEn', 'labelEn', 'movementDetailEn'))


def report_fields(value):
    if isinstance(value, dict):
        return {k: report_fields(v) for k, v in value.items() if k not in ORIGINAL_LABELS}
    if isinstance(value, list):
        return [report_fields(v) for v in value]
    return value


def shared_labels(value, others):
    if isinstance(value, dict):
        return {k: shared_labels(v, [x[k] for x in others if isinstance(x, dict) and k in x])
                for k, v in value.items() if k not in ORIGINAL_LABELS or
                all(isinstance(x, dict) and x.get(k) == v for x in others)}
    if isinstance(value, list):
        return [shared_labels(v, [x[i] for x in others if isinstance(x, list) and len(x) > i])
                for i, v in enumerate(value)]
    return value


def common_effects(projections):
    """Keep only facts that every alias independently supports, including counts."""
    if not projections:
        return []
    if len(projections)==1:
        return deepcopy(projections[0])
    def signature(effect):
        value=report_fields(effect)
        value.setdefault('operation','set')
        label=value.get('values',{}).get('placeLabelEn')
        if value.get('target')=='location' and isinstance(label,str):
            value['values']['placeLabelEn']=label.casefold()
        qualifiers=value.get('qualifiers',{})
        # Both annotations express the same fact, with the same time,
        # certainty and source. This reporting verb is not a different fact.
        if qualifiers.get('action_phase') in ('reported','observed'):
            qualifiers['action_phase']='reported'
        return _key(value)
    counts = Counter(signature(x) for x in projections[0])
    for effects in projections[1:]:
        counts &= Counter(signature(x) for x in effects)
    result = []
    unmatched=[]
    for effect in projections[0]:
        key = signature(effect)
        if counts[key]:
            matching = [e for effects in projections for e in effects if signature(e) == key]
            shared = shared_labels(effect, matching)
            phases={e.get('qualifiers',{}).get('action_phase') for e in matching}
            if len(phases)>1 and phases <= {'reported','observed'}:
                shared.setdefault('qualifiers',{})['action_phase']='reported'
            result.append(shared)
            counts[key] -= 1
        else:
            unmatched.append(effect)
    # Some native archive variants use different display names for the same
    # boat/place. Keep their identical factual fields, never a conflicting
    # time, source, subject or replacement instruction.
    def qualifiers(effect):
        value=deepcopy(effect.get('qualifiers',{}))
        if value.get('action_phase') in ('reported','observed'):
            value['action_phase']='reported'
        return value
    for first in unmatched:
        target=first.get('target')
        if target not in ('mobility','location'):
            continue
        selected=[first]
        for effects in projections[1:]:
            options=[e for e in effects if e.get('target')==target
                and e.get('operation','set')==first.get('operation','set')
                and qualifiers(e)==qualifiers(first)
                and e.get('values',{}).get('subjectId')==first.get('values',{}).get('subjectId')]
            if target=='location':
                place=first.get('values',{}).get('placeKey')
                options=[e for e in options if place and e.get('values',{}).get('placeKey')==place
                    and e.get('values',{}).get('role','reported') in ('reported','observed')
                    and first.get('values',{}).get('role','reported') in ('reported','observed')]
            elif first.get('values',{}).get('mode'):
                options=[e for e in options if e.get('values',{}).get('mode')==first['values']['mode']]
            if len(options)!=1:
                selected=[];break
            selected.extend(options)
        if not selected:
            continue
        values={k:v for k,v in first.get('values',{}).items()
                if all(e.get('values',{}).get(k)==v for e in selected[1:])}
        if target=='location':
            if not values.get('placeKey'):
                continue
            if not values.get('place'):
                values['place']=first['values'].get('placeLabelEn') or values['placeKey']
            if any(e['values'].get('role','reported')!=first['values'].get('role','reported') for e in selected[1:]):
                values['role']='reported'
        elif not any(values.get(k) for k in ('mode','model','vehicleClass','colorKey','description','modifier','era')):
            continue
        result.append(dict(target=target,operation=first.get('operation','set'),values=values,qualifiers=qualifiers(first)))
    return result


def _clean(value, transform):
    value = str(value).strip()
    if transform in ("strip_article", "vehicle_name"):
        value = re.sub(r"^(?:驾驶|在)?一[辆架艘台顶条个件套]", "", value).removesuffix("内")
        value = re.sub(r"^(?:(?:driving|riding|in|on) )?(?:an? )?", "", value, flags=re.I)
    elif transform == "color_key":
        value = re.sub(r"^an? ", "", value, flags=re.I).lower()
    elif transform not in ("identity", "place_name"):
        raise AnnotationError("Unknown slot transform: "+str(transform))
    return value


def bind_value(spec, parameters, *, original=False):
    if isinstance(spec, list):
        return [bind_value(x, parameters, original=original) for x in spec]
    if not isinstance(spec, dict):
        return spec
    if "literal" in spec:
        return deepcopy(spec["literal"])
    if "slot" in spec:
        names = spec["slot"] if isinstance(spec["slot"], list) else [spec["slot"]]
        for name in names:
            rows = [x for x in parameters if x.get("slot_name") == name
                    and x.get("value_basis") in PARAMETER_BASES]
            if spec.get("transform") == "vehicle_name":
                rows = [_vehicle_leaf(row) for row in rows]
            english = original or spec.get("language") == "en" or spec.get("transform") == "color_key"
            values = {x.get("value_en", "") if english else x.get("value_zh") or x.get("value_en", "")
                      for x in rows}
            values.discard("")
            if len(values) > 1:
                raise AnnotationError("Conflicting values for slot: "+name)
            if values:
                return _clean(next(iter(values)), spec.get("transform", "identity"))
        if "default" in spec:
            return spec["default"]
        raise AnnotationError("Missing verified slot: "+str(names))
    if "join_slots" in spec:
        values = []
        for name in spec["join_slots"]:
            try:
                value = bind_value({"slot": [name], "language": spec.get("language")}, parameters, original=original)
            except AnnotationError as exc:
                if str(exc).startswith("Missing verified slot:"):
                    continue
                raise
            if value:
                values.append(value)
        if not values:
            raise AnnotationError("No verified values for joined slots")
        return spec.get("separator", " · ").join(values)
    return {key: bind_value(value, parameters, original=original) for key, value in spec.items()}


def original_slot(spec, parameters):
    # Display metadata is optional. An untranslated or ambiguous English value
    # must not invalidate a fact that was already accepted in the source pack.
    if isinstance(spec, dict) and ('slot' in spec or 'join_slots' in spec):
        try:
            return bind_value(spec, parameters, original=True)
        except AnnotationError:
            pass
    return ''


def _vehicle_leaf(parameter):
    leaves = []
    def visit(row):
        children = row.get("children", [])
        if row.get("slot_name") in VEHICLE_SLOTS and not children:
            leaves.append(row)
        for child in children:
            visit(child)
    visit(parameter)
    identities = {(p.get("slot_name"),p.get("value_en")) for p in leaves}
    if len(identities) > 1:
        raise AnnotationError('Ambiguous native vehicle leaf ownership')
    return leaves[0] if leaves else parameter


def materialize_effects(record, document):
    """Return concrete effects and precise binding issues, without guessing slots."""
    confirmed = document.get("confirmed", {})
    parameters = list(confirmed.get("parameters", []))
    # Composite native slots retain their actual leaves. Never re-expand a
    # lookup from its name or choose a value from a different archive variant.
    def add_children(rows, inherited=None):
        for row in rows:
            children = row.get("children", [])
            basis = row.get("value_basis", inherited)
            for child in children:
                value = dict(child)
                value.setdefault("value_basis", basis)
                parameters.append(value)
            add_children(children,basis)
    add_children(confirmed.get("parameters", []))
    effects, issues = [], []
    items = list(record.get("effects", []))
    for branch in record.get("conditional_effects", []):
        condition = branch.get("when", {}).get("slot_equals")
        if not isinstance(condition, dict):
            issues.append({"effect_index":"conditional", "reason":"Unsupported condition"})
            continue
        rows = [p.get("value_en", "") for p in parameters
                if p.get("slot_name") == condition.get("slot")
                and p.get("value_basis") in PARAMETER_BASES]
        values = {" ".join(str(v).casefold().split()) for v in rows}
        allowed = {" ".join(str(v).casefold().split()) for v in condition.get("values", [])}
        if len(values) == 1 and values <= allowed:
            items.extend(branch.get("effects", []))
    for index, item in enumerate(items):
        try:
            target, operation = item.get("target"), item.get("operation", "set")
            if target not in TARGETS or operation not in OPERATIONS:
                raise AnnotationError("Unsupported target/operation")
            effect = deepcopy(item)
            effect.setdefault('operation',operation)
            if operation == "extract_native_clothing":
                rules = {x.get("native_rule_name", "") for x in confirmed.get("events", [])}
                rules.update(x.get("native_rule_name", "") for x in confirmed.get("grammar_expansions", []))
                value = clothing_update(dict(confirmed, parameters=parameters), rules, parameter_bases=PARAMETER_BASES)
                if value is None:
                    raise AnnotationError("No unambiguous native clothing values")
                effect["values"] = value
                effect["operation"] = "set"
            else:
                effect["values"] = bind_value(item.get("values", {}), parameters)
            values = effect["values"]
            if not isinstance(values,dict):
                raise AnnotationError('Effect values must be an object')
            if target == 'clothing' and effect.get('operation','set') != 'clear':
                # Six accepted legacy sentence annotations contain a literal
                # garment label instead of a typed object. Wrap that same
                # text losslessly; never infer a colour or clothing type.
                if isinstance(values.get('parts'),dict):
                    for key,part in list(values['parts'].items()):
                        if isinstance(part,str):
                            values['parts'][key] = dict(type=part,typeKey=part.casefold(),description=part)
                if not isinstance(values.get('parts'),dict) or any(
                        key not in ('headgear','top','bottom','fullBody') or not isinstance(part,dict)
                        for key,part in values.get('parts',{}).items()):
                    raise AnnotationError('Clothing parts must be typed objects or literal labels')
            if target == 'mobility' and 'mode' in values:
                values['mode'] = MODE_ALIASES.get(values['mode'],values['mode'])
            if target == 'majorEvent' and 'kind' not in values and values.get('state') in VALUE_ENUMS[target,'kind']:
                values['kind'] = values.pop('state')
            display_fields = {
                'mobility': ('model', 'vehicleClass', 'description', 'modifier', 'era', 'colorLabel'),
                'appearance': ('description', 'marking', 'name'),
                'suspects': ('label',),
                'threat': ('label',),
            }
            specs = item.get('values', {})
            for field in display_fields.get(target, ()):
                label = original_slot(specs.get(field), parameters) if values.get(field) else ''
                if label:
                    values[field+'En'] = label
            if target=='location' and values.get('place'):
                label=original_slot(specs.get('place'),parameters)
                if label:
                    values['placeKey']=_place_key(label)
                    values['placeLabelEn']=re.sub(r'^(?:(?:in|on|at|near)\s+)?(?:the\s+)?','',str(label),flags=re.I)
            if target == "appearance" and not values.get('attribute'):
                spec = item.get('values',{}).get('description')
                if isinstance(spec,dict):
                    names = spec.get('join_slots') or spec.get('slot') or []
                    names = names if isinstance(names,list) else [names]
                    if names and all(name in APPEARANCE_SLOTS for name in names):
                        attributes = {}
                        for name in names:
                            try:
                                description = bind_value({'slot':[name]},parameters)
                            except AnnotationError as exc:
                                if str(exc).startswith('Missing verified slot:'):
                                    continue
                                raise
                            attributes[APPEARANCE_SLOTS[name]] = {
                                'description':description, 'descriptionEn':original_slot({'slot':[name]},parameters)}
                        if attributes:
                            values.pop('description',None)
                            values.pop('descriptionEn',None)
                            values['attributes'] = attributes
            if target == 'clothing' and values.get('removedItem'):
                spec = item.get('values',{}).get('removedItem')
                if isinstance(spec,dict) and 'slot' in spec:
                    values['removedItemKey'] = bind_value(dict(spec,language='en',transform='strip_article'),parameters).casefold()
            if values.get("subjectId") == "inherit_composed_subject":
                subjects = {row.get("subject_binding") for row in parameters
                            if row.get("subject_binding") in ("suspect_a", "suspect_b", "suspect_c", "suspect_single")}
                subjects.update(key for marker, key in (("first suspect", "suspect_a"),
                    ("second suspect", "suspect_b"), ("third suspect", "suspect_c")) if any(
                        row.get("slot_name", "").startswith(marker) for row in parameters))
                if not subjects and any(row.get("native_rule_name", "").startswith(
                        'dispatch: singular suspect description') for row in confirmed.get('grammar_expansions', [])):
                    subjects.add("suspect_single")
                values["subjectId"] = next(iter(subjects)) if len(subjects) == 1 else "unattributed"
            if target == "mobility":
                # Only the actual native subtree for this bound field may
                # refine a generic mode. Other parameters can describe a
                # different target vehicle in the same utterance.
                spec = item.get("values", {}).get("vehicleClass") or item.get("values", {}).get("model")
                if isinstance(spec,dict) and "slot" in spec:
                    names = spec['slot'] if isinstance(spec['slot'],list) else [spec['slot']]
                    matching = [p for p in parameters if p.get('slot_name') in names and p.get('value_basis') in PARAMETER_BASES]
                    modes = {VEHICLE_SLOTS.get(_vehicle_leaf(p).get('slot_name')) for p in matching}
                    modes.discard(None)
                    if len(modes) == 1 and values.get('mode') in (None,'unknown','vehicle'):
                        values['mode'] = next(iter(modes))
                for field in ("model", "vehicleClass"):
                    if field in values and field+'Key' not in values:
                        spec = item.get("values", {}).get(field)
                        if isinstance(spec, dict) and "slot" in spec:
                            values[field+'Key'] = str(values.get(field+'En') or values[field]).casefold()
                        else:
                            values[field+'Key'] = str(values[field]).casefold()
            qualifiers = effect.setdefault("qualifiers", {})
            scope = qualifiers.setdefault("time_scope", "unspecified")
            if scope not in TIME_SCOPES:
                raise AnnotationError("Unsupported time scope: "+str(scope))
            qualifiers.setdefault("certainty", "unknown")
            qualifiers.setdefault("evidence_source", "unknown")
            if qualifiers["evidence_source"] not in SOURCES:
                raise AnnotationError("Unsupported fact source")
            for (enum_target,field), allowed in VALUE_ENUMS.items():
                if target == enum_target and field in values and values[field] not in allowed:
                    raise AnnotationError('Unsupported '+target+'.'+field+': '+str(values[field]))
            effects.append(effect)
        except (AnnotationError, TypeError, ValueError) as exc:
            issues.append({"effect_index": index, "reason": str(exc)})
    return effects, issues


def _subject(value):
    value = str(value or "unattributed")
    if value.startswith(("unassigned_", "unattributed_")):
        return "unattributed"
    return SUBJECT_ALIASES.get(value, value)


def _applies_to_suspect(effect):
    q = effect.get("qualifiers", {})
    scope = str(q.get("subject_scope", effect.get("subject", ""))).lower()
    return not (scope in ("police", "officer", "police_unit", "support_unit",
                          "unidentified_driver", "bystander", "victim", "civilian",
                          "speaker_officer", "speaker_unit", "addressed_units", "addressed_police_units",
                          "all_police_units", "responding_police_units", "pursuit_units", "canine", "canine_unit",
                          "swat_officers", "rappel_officers", "ems", "fire_department", "emergency_response")
                or scope.startswith(("police_", "officer_", "support_")))


def _unbound_against_known_person(state, effect, report):
    scope = str(effect.get("qualifiers", {}).get("subject_scope", ""))
    explicit = effect.get("values", {}).get("subjectId") or report.get("subject_id")
    if explicit and _subject(explicit) != "unattributed":
        return False
    if not (scope.startswith(("unassigned", "unattributed")) or explicit == "unattributed"):
        return False
    people = state.status.get("appearances", []) + state.status.get("clothing", [])
    return (any(_subject(p.get("subjectId")) not in ("unattributed", "inherit_composed_subject") for p in people)
            or state.status.get("suspects", {}).get("state") == "identified")


def _appearance_description(person, *, original=False):
    suffix = 'En' if original else ''
    items = [person.get("baseDescription"+suffix, "")]
    items.extend(fact.get("description"+suffix, "") for fact in person.get("attributes", {}).values())
    return " · ".join(dict.fromkeys(x for x in items if x))


def merge_single_person(status, incoming=(), multiple=False):
    """Bind anonymous person facts only while exactly one explicit person exists."""
    if multiple or status.get('suspects',{}).get('state') in ('multiple','split'):
        status['_multiplePeople'] = True
    if status.get('_multiplePeople'):
        return None
    people = (status.get('appearances',[]) + status.get('clothing',[]) + [status.get('appearance',{})]
              + list(status.get('_appearanceKnowledge',{}).values()))
    subjects = {_subject(p.get('subjectId')) for p in people if p}
    subjects.update(_subject(s) for s in incoming)
    subjects -= {'unattributed','inherit_composed_subject'}
    if len(subjects) > 1:
        status['_multiplePeople'] = True
    if len(subjects) != 1:
        return None
    subject = next(iter(subjects))
    appearances = status.get('appearances',[])
    anonymous = status.get('appearance',{})
    if anonymous and _subject(anonymous.get('subjectId')) == 'unattributed':
        matches = [p for p in appearances if _subject(p.get('subjectId')) == subject]
        combined = {}
        for person in sorted([anonymous]+matches,key=lambda p:p.get('updatedAt',-1)):
            for key,value in person.items():
                if key == 'attributes':
                    attributes = combined.setdefault(key,{})
                    for name,fact in value.items():
                        if name not in attributes or fact.get('updatedAt',-1) >= attributes[name].get('updatedAt',-1):
                            attributes[name] = deepcopy(fact)
                elif value is not None and value != '':
                    combined[key] = deepcopy(value)
            if person.get('description') and not person.get('baseDescription') and not person.get('attributes'):
                combined['baseDescription'] = person['description']
                combined['baseDescriptionEn'] = person.get('descriptionEn', '')
        combined.update(subjectId=subject, description=_appearance_description(combined),
                        descriptionEn=_appearance_description(combined, original=True))
        status['appearances'] = [p for p in appearances if _subject(p.get('subjectId')) != subject]+[combined]
        status.pop('appearance',None)
    clothing = status.get('clothing',[])
    bound = [p for p in clothing if _subject(p.get('subjectId')) in (subject,'unattributed')]
    if any(_subject(p.get('subjectId')) == 'unattributed' for p in bound):
        parts = {}
        for person in bound:
            for key,part in person.get('parts',{}).items():
                if key not in parts or part.get('updatedAt',-1) >= parts[key].get('updatedAt',-1):
                    parts[key] = deepcopy(part)
        status['clothing'] = [p for p in clothing if p not in bound]+[dict(subjectId=subject,parts=parts)]
    knowledge = status.get('_appearanceKnowledge',{})
    if 'unattributed' in knowledge:
        anonymous = knowledge.pop('unattributed')
        if anonymous.get('updatedAt',-1) >= knowledge.get(subject,{}).get('updatedAt',-1):
            knowledge[subject] = dict(anonymous,subjectId=subject)
    meta = status.get('_uiFactMeta',{})
    for target in ('appearance','clothing'):
        old = meta.pop(target+':unattributed',None)
        if old and old.get('reportedAt',-1) >= meta.get(target+':'+subject,{}).get('reportedAt',-1):
            meta[target+':'+subject] = old
    return subject


def _same_values(old, new):
    if not isinstance(old, dict):
        return False
    return all(report_fields(old.get(key)) == report_fields(value) for key, value in new.items()
               if key not in ORIGINAL_LABELS and key not in ("updatedAt", "description", "newVehicle"))


def _person_fact(state, target, values):
    subject = _subject(values.get('subjectId'))
    if target == 'appearance':
        return next((p for p in state.status.get('appearances', [])
                     if _subject(p.get('subjectId')) == subject), {}) if subject != 'unattributed' else state.status.get('appearance', {})
    if target == 'clothing':
        return next((p for p in state.status.get('clothing', [])
                     if _subject(p.get('subjectId')) == subject), {})
    if target == 'threat':
        return state.status.get('_threats', {}).get(subject, {})
    return state.status.get(target, {})


def _observer(value):
    value = str(value or 'unknown')
    return {'空中一号':'air_1', '空中二号':'air_2', '空中三号':'air_3'}.get(value, value)


def _contact(state, values, stamp, q, report):
    """Retain explicitly named observers; ASR lanes are never observer IDs."""
    visual = values.get('state')
    direct = state.status.get('_directVisual', {})
    subject = _subject(values.get('subjectId') or report.get('subject_id'))
    observer = _observer(values.get('observerId') or q.get('observer_id'))
    contacts = state.status.setdefault('_visualContacts', {})
    if visual == 'lost' and (q.get('observer_scope') == 'all' or observer == 'unknown'):
        contacts = {key:fact for key,fact in contacts.items()
                    if subject != 'unattributed' and fact.get('subjectId') != subject}
    elif visual == 'lost' and observer != 'unknown':
        # An earlier anonymous observer might be this very unit. It is not
        # independent proof of a second unit still holding visual contact.
        contacts.pop(subject+'|unknown',None)
    if visual == 'visual' and direct.get('state') == 'lost' and (
            not direct.get('subjectId') or subject == 'unattributed' or direct['subjectId'] == subject):
        values['state'] = visual = 'regained'
    key = subject+'|'+observer
    contacts[key] = dict(values, subjectId=subject, observerId=observer, updatedAt=stamp,
                         reportId=str(report.get('asset_id',''))+':'+str(stamp),
                         timeScope=q.get('time_scope','unspecified'), certainty=q.get('certainty','unknown'))
    contacts = dict(sorted(contacts.items(),key=lambda pair:pair[1]['updatedAt'])[-32:])
    state.status['_visualContacts'] = contacts
    active = [f for f in contacts.values() if f.get('state') in ('visual','regained')]
    chosen = max(active,key=lambda f:f['updatedAt']) if active else contacts[key]
    state.status['visual'] = deepcopy(chosen)
    state.status['_directVisual'] = dict(state='visual' if active else 'lost',
        subjectId=chosen.get('subjectId'),updatedAt=chosen['updatedAt'])
    if visual in ('visual','regained') and values.get('targetKind') == 'person':
        state.status.setdefault('_appearanceKnowledge', {})[subject] = dict(
            subjectId=subject, known=True, updatedAt=stamp, knownUpdatedAt=stamp,
            timeScope=q.get('time_scope','unspecified'),certainty=q.get('certainty','unknown'),
            knowledgeKind='person_observation', reportId=str(report.get('asset_id',''))+':'+str(stamp))


def _summarize_threats(state):
    facts = [f for subject,f in state.status.get('_threats', {}).items() if subject != 'suspect_c']
    if facts:
        state.status['threat'] = deepcopy(max(facts,key=lambda f:(f.get('certainty')=='confirmed',f['updatedAt'])))
    else:
        state.status.pop('threat',None)


def project_display_location(state, values, stamp, qualifiers=None):
    """Update the single HUD row without changing the canonical suspect position."""
    q = qualifiers or {}
    role = values.get("role", "reported")
    if not str(values.get("place", "")).strip():
        return
    deployment = role in DEPLOYMENT_LOCATIONS
    if not deployment and (role not in KNOWN_LOCATIONS or q.get("time_scope") == "future"):
        return
    value = dict(values, kind="deployment" if deployment else "known", updatedAt=stamp, reportedAt=stamp,
                 timeScope=q.get("time_scope", "unspecified"), certainty=q.get("certainty", "unknown"))
    if not value.get("source") or value["source"] == "unknown":
        value["source"] = q.get("evidence_source", "unknown")
    old = state.status.get("displayLocation", {})
    if value["timeScope"] == "historical" and all(old.get(k) == value.get(k)
            for k in ("kind", "place", "role", "source")):
        value["updatedAt"] = old["updatedAt"]
    elif value["timeScope"] == "historical" and not deployment:
        known = state.status.get("location", {})
        if known.get("place") == value["place"] and known.get("updatedAt") is not None:
            value["updatedAt"] = known["updatedAt"]
    state.status["deploymentLocation" if deployment else "knownLocation"] = deepcopy(value)
    state.status["displayLocation"] = value


def _clear(state, effect, report):
    values = effect.get("values", {})
    reference = values.get("reference")
    reporter = report.get("reporter_id")
    if str(reference or "").startswith("speaker_"):
        if not reporter:
            return False
        previous = state.status.get("lastReport", {})
        if previous.get("reporter_id") != reporter:
            return False
    scopes = values.get("scope", [])
    if isinstance(scopes, str):
        scopes = [scopes]
    if not scopes and values.get("all") is True:
        scopes = ["all"]
    if not scopes and effect.get("target") != "clear":
        scopes = [effect["target"]]
    if effect.get("target") == "appearance" and values.get("attribute"):
        subject = _subject(values.get("subjectId") or report.get("subject_id"))
        people = state.status.get("appearances", []) + [state.status.get("appearance", {})]
        for person in people:
            if _subject(person.get("subjectId")) == subject:
                person.get("attributes", {}).pop(values["attribute"], None)
                person["description"] = _appearance_description(person)
                person["descriptionEn"] = _appearance_description(person, original=True)
        return
    if effect.get("target") == "clothing" and values.get("parts"):
        subject = _subject(values.get("subjectId") or report.get("subject_id"))
        # A composed subject must be resolved from actual parameters first.
        if subject == "inherit_composed_subject":
            return
        for person in state.status.get("clothing", []):
            if _subject(person.get("subjectId")) != subject:
                continue
            for part in values["parts"]:
                removed = values.get('removedItemKey') or values.get('removedItem')
                existing = person.get('parts',{}).get(part,{})
                if removed and not any(_clean(str(existing.get(k,'')),'strip_article').casefold()
                        == _clean(str(removed),'strip_article').casefold() for k in ('typeKey','type')):
                    continue
                person.get("parts", {}).pop(part, None)
        return
    for scope in scopes:
        if scope in ("all", "pursuit", "all_police_hud"):
            state.status.clear()
        elif scope in ("suspected_visual", "visual.candidate_match"):
            if state.status.get("visual", {}).get("state") in ("reported", "suspected"):
                state.status.pop("visual", None)
        elif scope == "current_report":
            # Retraction without a referenced ID never clears unrelated facts.
            state.status.pop("lastReport", None)
        elif scope in ("visual", "appearance", "mobility", "location", "threat",
                       "suspects", "search", "tracker", "clothing"):
            if scope == "visual" and not reference and state.status.get("visual", {}).get("state") in ("visual","regained"):
                # An unbound retraction cannot erase another unit's live sight.
                continue
            if scope != 'appearance' or not values.get('subjectId') or _subject(
                    state.status.get('appearance',{}).get('subjectId')) == _subject(values['subjectId']):
                state.status.pop(scope, None)
            if scope == "location":
                for key in ('displayLocation','knownLocation','deploymentLocation'):
                    state.status.pop(key,None)
            if scope == 'appearance':
                subject = values.get('subjectId')
                if subject:
                    state.status['appearances'] = [p for p in state.status.get('appearances',[])
                                                  if _subject(p.get('subjectId')) != _subject(subject)]
                    state.status.get('_appearanceKnowledge',{}).pop(_subject(subject),None)
                else:
                    state.status.pop('appearances',None)
                    state.status.pop('_appearanceKnowledge',None)
            if scope == 'threat':
                if values.get('subjectId'):
                    state.status.get('_threats',{}).pop(_subject(values['subjectId']),None)
                    _summarize_threats(state)
                else:
                    state.status.pop('_threats',None)
            state.status.get("_uiFactMeta", {}).pop(scope, None)
            if scope == "visual":
                state.status.pop("_directVisual", None)
                state.status.pop('_visualContacts',None)
        elif scope in ("appearance.identityConfirmed", "appearance.name"):
            key = scope.split(".", 1)[1]
            state.status.get("appearance", {}).pop(key, None)
            subject = _subject(values.get("subjectId"))
            for person in state.status.get("appearances", []):
                if _subject(person.get("subjectId")) == subject:
                    person.pop(key, None)
        elif scope == "deployment":
            unit = values.get("unit")
            if unit:
                state.status["deployments"] = [x for x in state.status.get("deployments", [])
                    if x.get("unit") != unit or (reference == "speaker_last_backup_request"
                        and x.get("stage") not in ("requested", "ordered", "authorized"))]
                state.status['deploymentPlans'] = [x for x in state.status.get('deploymentPlans',[])
                                                   if x.get('unit') != unit]
    return True


def apply_reviewed_effects(state, effects, stamp, report):
    """Apply a sentence's ordered facts through the existing state object."""
    from .police_semantics import normalize_player_effects, sanitize_player_effects
    effects = sanitize_player_effects(effects) if report.get('schema_version', 1) >= 2 else normalize_player_effects({}, effects)
    single = merge_single_person(state.status,
        [e.get('values',{}).get('subjectId') for e in effects if e.get('target') in ('appearance','clothing')
         and e.get('operation') != 'clear' and _applies_to_suspect(e)],
        any(e.get('target') == 'suspects' and e.get('values',{}).get('state') in ('multiple','split') for e in effects))
    for original in effects:
        effect = deepcopy(original)
        target = effect.get("target")
        if target not in TARGETS:
            continue
        values = effect.get("values", {})
        if not isinstance(values, dict):
            continue
        q = effect.get("qualifiers", {})
        if single and target in ('appearance','clothing') and _subject(values.get('subjectId')) == 'unattributed':
            values['subjectId'] = single
        time_scope = q.get("time_scope", "unspecified")
        if q.get('subject_scope') == 'unidentified_driver' or (q.get('subject_scope') == 'shooter' and target != 'threat'):
            continue
        if target == 'location' and values.get('role') in DEPLOYMENT_LOCATIONS and effect.get('operation') != 'clear':
            old_display = state.status.get('displayLocation',{})
            if old_display and ((q.get('certainty') == 'possible' and old_display.get('certainty') == 'asserted')
                    or time_scope == 'historical' and old_display.get('timeScope') != 'historical'):
                continue
            project_display_location(state,values,stamp,q)
            continue
        if target in ("mobility", "appearance", "clothing", "visual", "location",
                      "threat", "suspects", "tracker") and not _applies_to_suspect(effect):
            continue
        if target == "tracker" and _unbound_against_known_person(state, effect, report):
            continue
        if target == 'location' and time_scope == 'future' and values.get('role') in (
                'suspect_destination','destination','intended_destination') and values.get('place'):
            state.status['destination'] = dict(values,updatedAt=stamp,timeScope='future',certainty=q.get('certainty'))
            continue
        if time_scope == "future" and target not in ("deployment", "search"):
            continue
        if target == "clear" or effect.get("operation") == "clear":
            if time_scope == "historical" or q.get("certainty") == "possible":
                continue
            previous = deepcopy(state.status)
            applied = _clear(state, effect, report)
            raw_scopes = values.get('scope',[])
            if isinstance(raw_scopes,str):
                raw_scopes=[raw_scopes]
            whole_clear = values.get('all') is True or bool(set(raw_scopes) & {'all','pursuit','all_police_hud'})
            if state.status != previous or applied and whole_clear:
                state.status['intelligenceUpdate'] = dict(updatedAt=stamp)
                scopes = values.get('scope') or (['all'] if values.get('all') else [target])
                if isinstance(scopes,str):
                    scopes=[scopes]
                barriers=state.status.setdefault('_clearedFacts',{})
                for scope in scopes:
                    key='all' if scope in ('all','pursuit','all_police_hud') else scope
                    if values.get('subjectId'):
                        key+=':'+_subject(values['subjectId'])
                    if target == 'clothing' and values.get('parts'):
                        for part in values['parts']:
                            barriers[key+':'+part]=stamp
                    elif target == 'appearance' and values.get('attribute'):
                        barriers[key+':'+values['attribute']]=stamp
                    else:
                        barriers[key]=stamp
            continue
        old = _person_fact(state,target,values)
        meta = state.status.setdefault("_uiFactMeta", {})
        subject = _subject(values.get('subjectId'))
        meta_key = target+':'+subject if target in ('appearance','clothing','threat') else target
        if time_scope == 'historical':
            barriers=state.status.get('_clearedFacts',{})
            keys={'all',target,meta_key}
            if target == 'appearance':
                if values.get('attribute'):
                    keys.add(meta_key+':'+values['attribute'])
                for field in ('identityConfirmed','name'):
                    if field in values:
                        keys.update((target+'.'+field,target+'.'+field+':'+subject))
            if keys & barriers.keys():
                continue
            if target == 'clothing':
                values['parts']={part:fact for part,fact in values.get('parts',{}).items()
                    if meta_key+':'+part not in barriers and target+':'+part not in barriers}
                if not values['parts']:
                    continue
        if target in ("mobility", "location", "threat", "appearance") and old and q.get("certainty") == "possible":
            previous_q = meta.get(meta_key, meta.get(target,{}))
            if previous_q.get("certainty") == "asserted" or old.get("certainty") in ("asserted", "confirmed"):
                continue
        if target == "location":
            role = values.get("role", "reported")
            if role in NON_SUSPECT_LOCATIONS or role.startswith(("victim_", "officer_", "unit_", "police_")):
                continue
            if role in ("incident", "incident_site"):
                # A report address can seed an empty panel; never displace a
                # separately known suspect location.
                if old and old.get("role") not in ("incident", "incident_site"):
                    if time_scope != 'historical' and q.get('certainty') != 'possible':
                        project_display_location(state,values,stamp,q)
                    continue
            if q.get("evidence_source") in ("cctv", "witness") and old:
                if state.status.get("_directVisual", {}).get("state") == "visual":
                    continue
            if values.get("source") == "unknown":
                values["source"] = ""
            if not str(values.get("place", "")).strip():
                if role in ("suspect_travel_direction", "lane", "route") and values.get("direction"):
                    value = dict(old, direction=values["direction"], directionUpdatedAt=stamp,
                                 directionFact=dict(timeScope=time_scope,certainty=q.get("certainty")))
                    if not old.get("place"):
                        value.update(updatedAt=stamp,role=role,place="",source=values.get("source", ""))
                    state.status["location"] = value
                continue
        if target in ("mobility", "location", "appearance", "clothing", "threat") and time_scope == "historical" and old:
            # A newly spoken reminder is not a new observation. Keep an existing
            # vehicle/location instead of allowing report-time to defeat fact-time.
            if _same_values(old, values):
                if target == 'location' and old.get('timeScope') == 'historical':
                    project_display_location(state,values,stamp,q)
                continue
            if meta.get(meta_key, meta.get(target,{})).get("time_scope") != "historical":
                continue
        if target == "visual":
            visual = values.get("state", "")
            if time_scope == "historical":
                continue
            if q.get("certainty") == "possible" and visual in ("visual", "regained"):
                values["state"] = visual = "suspected"
            direct = state.status.get("_directVisual") or state.status.get("visual", {})
            if visual in ("reported", "suspected") and direct.get("state") in ("visual", "regained", "lost"):
                continue
            if visual in ("visual", "regained", "lost"):
                _contact(state,values,stamp,q,report)
                meta[target] = dict(q,reportedAt=stamp)
                continue
        if target == "wantedPhase" and q.get("certainty") == "possible":
            continue
        if target == "mobility":
            if 'mode' in values:
                values["mode"] = MODE_ALIASES.get(values['mode'],values['mode'])
            if "mode" not in values and old.get("mode"):
                values["mode"] = old["mode"]
            if values.get("mode") == "vehicle" and old.get("mode") in (
                    "car", "bicycle", "motorcycle", "boat", "aircraft", "train") and effect.get("operation") != "replace":
                values["mode"] = old["mode"]
            if effect.get("operation") == "replace":
                values["newVehicle"] = True
            if effect.get('operation') == 'replace' or values.get('mode') == 'foot':
                tracker = state.status.get('tracker',{})
                if (tracker and tracker.get('trackedObject') not in ('person','suspect')
                        and tracker.get('reportId') != str(report.get('asset_id',''))+':'+str(stamp)):
                    state.status.pop('tracker',None)
            if values.get("description"):
                values["movementDetail"] = values["description"]
                values["movementDetailEn"] = values.get("descriptionEn", "")
            values['reportId'] = str(report.get('asset_id',''))+':'+str(stamp)
            value = state._mobility(values, stamp, replace_conflicts=False)
        elif target == "clothing":
            values["subjectId"] = _subject(values.get("subjectId"))
            report_id = str(report.get("asset_id", ""))+":"+str(stamp)
            if values["subjectId"] == "unattributed":
                same = next((p for p in state.status.get("clothing", [])
                             if p.get("subjectId") == "unattributed" and p.get("reportId") == report_id), None)
                if same:
                    values["parts"] = dict(same.get("parts", {}), **values.get("parts", {}))
            for part in values.get("parts", {}).values():
                part.setdefault("type", part.get("description", ""))
                part.setdefault("typeKey", part.get("type", "").lower())
                if not part.get("description"):
                    part["description"] = part.get("type", "")
                part.update(timeScope=time_scope, certainty=q.get("certainty", "unknown"))
            if q.get('certainty') == 'possible':
                values['parts'] = {key:part for key,part in values.get('parts',{}).items()
                    if old.get('parts',{}).get(key,{}).get('certainty') != 'asserted'}
                if not values['parts']:
                    continue
            state.status["clothing"] = merge_clothing(
                state.status.get("clothing"), values, stamp)
            for person in state.status["clothing"]:
                if person.get("subjectId") == values["subjectId"]:
                    person["reportId"] = report_id
            meta[meta_key] = dict(q, reportedAt=stamp)
            continue
        elif target == "appearance":
            values["subjectId"] = _subject(values.get("subjectId"))
            if q.get('certainty') == 'possible' and values.get('identityConfirmed'):
                # Possible recognition is not a confirmed-identity badge.
                values.pop('identityConfirmed')
                values['identityCandidate'] = True
            subject = values["subjectId"]
            if subject == 'inherit_composed_subject':
                continue
            people = state.status.get("appearances", [])
            report_id = str(report.get("asset_id", ""))+":"+str(stamp)
            if values.get('known') and not any(values.get(key) for key in (
                    'description','marking','attributes','attribute','identityConfirmed','name')):
                state.status.setdefault('_appearanceKnowledge',{})[subject] = dict(
                    values,updatedAt=stamp,knownUpdatedAt=stamp,timeScope=time_scope,
                    certainty=q.get('certainty','unknown'),reportId=report_id)
                meta[meta_key] = dict(q,reportedAt=stamp)
                continue
            previous = next((p for p in people if p.get("subjectId") == subject), {}) if subject != "unattributed" else state.status.get("appearance", {})
            value = deepcopy(previous)
            value.update({k:v for k,v in values.items() if k not in ("description", "descriptionEn", "attribute", "attributes")})
            for attribute, fact in values.get('attributes',{}).items():
                value.setdefault('attributes',{})[attribute] = dict(fact,updatedAt=stamp,certainty=q.get('certainty'))
            if values.get("attribute"):
                value.setdefault("attributes", {})[values["attribute"]] = dict(
                    description=values.get("description", ""), descriptionEn=values.get("descriptionEn", ""),
                    updatedAt=stamp, certainty=q.get("certainty"))
            elif "description" in values:
                value["baseDescription"] = values["description"]
                value["baseDescriptionEn"] = values.get("descriptionEn", "")
            if value.get('identityConfirmed'):
                value['known'] = True
            if values.get('dyeMarked'):
                value['markingUpdatedAt'] = stamp
            value.update(description=_appearance_description(value),
                         descriptionEn=_appearance_description(value, original=True), updatedAt=stamp)
            value.update(timeScope=time_scope, certainty=q.get("certainty", "unknown"),
                         reportId=report_id)
            if subject != "unattributed":
                people = [x for x in state.status.get("appearances", [])
                          if x.get("subjectId") != values["subjectId"]]
                state.status["appearances"] = people+[value]
                meta[meta_key] = dict(q, reportedAt=stamp)
                continue
        elif target == "deployment":
            if time_scope == "future" and values.get("stage") in (
                    "on_scene", "withdrawn", "en_route", "arriving", "withdrawing", "returning", "deploying", "refueling", "unavailable"):
                continue
            value = dict(values, updatedAt=stamp, assetId=report.get("asset_id", ""),
                         timeScope=time_scope, certainty=q.get("certainty", "unknown"),actionPhase=q.get('action_phase',''))
            if values.get("instanceScope") in ("single_unspecified", "multiple_subset"):
                # A disabled helicopter does not make every air unit unavailable.
                # Keep this distinct message without replacing the fleet phase.
                state.status["deploymentNotice"] = value
                existing = state.status.get("majorEvent", {})
                if existing.get("kind") not in ("officer_down", "officer_injured", "officer_killed") or (
                        stamp - existing.get("updatedAt", -1) >= 6.5):
                    prefix = "部分" if values.get("instanceScope") == "multiple_subset" else "单个"
                    stages = {"unavailable":"不可用","on_scene":"已到场","withdrawing":"撤离中",
                              "withdrawn":"已撤离","en_route":"在途","reported":"通报"}
                    state.status["majorEvent"] = dict(kind="unit_report", updatedAt=stamp,
                        label=values.get("label") or prefix+str(values.get("unit", "单位"))+stages.get(values.get("stage"),"通报"),
                        timeScope=time_scope,certainty=q.get('certainty','unknown'))
                continue
            if values.get("stage") == "reported":
                # A mention without an action is subtitle-only; it cannot
                # replace a previously confirmed fleet phase.
                continue
            old_unit = next((x for x in state.status.get('deployments',[])
                             if x.get('unit') == value.get('unit')), {})
            if (value.get('stage') in ('requested','ordered','authorized','expected')
                    and old_unit.get('stage') in ('dispatched','en_route','arriving','on_scene','deploying')):
                # A plan for more/recalled units is not a new observation of
                # where the already dispatched units actually are.
                state.status['deploymentPlans'] = [p for p in state.status.get('deploymentPlans',[])
                    if p.get('unit') != value.get('unit')]+[dict(value,noticeOnly=True)]
                state.status['deploymentPlans'] = state.status['deploymentPlans'][-32:]
                meta['deploymentPlan:'+str(value.get('unit',''))] = dict(q,reportedAt=stamp)
                continue
            state.status["deployments"] = [
                x for x in state.status.get("deployments", []) if x.get("unit") != value.get("unit")]+[value]
            state.status['deploymentPlans'] = [p for p in state.status.get('deploymentPlans',[])
                                               if p.get('unit') != value.get('unit')]
            meta["deployment:"+str(value.get("unit", ""))] = dict(q, reportedAt=stamp)
            continue
        elif target == "suspects":
            if q.get('certainty') == 'possible' and values.get('state') == 'identified':
                state.status['suspectCandidate'] = dict(values,updatedAt=stamp,certainty='possible')
                continue
            if values.get("state") == "multiple" and old.get("state") in ("identified", "split"):
                continue
            value = dict(values, updatedAt=stamp)
        elif target == "majorEvent":
            if q.get("certainty") == "possible" and not str(values.get("label", "")).startswith(("疑似", "可能")):
                values["label"] = "疑似"+str(values.get("label", "警情"))
            value = dict(values, updatedAt=stamp)
        elif target == "threat":
            certainty = 'suspected' if q.get('certainty') == 'possible' else values.get('certainty','suspected')
            if certainty != 'confirmed' and old.get('certainty') == 'confirmed':
                continue
            value = dict(values,subjectId=subject,certainty=certainty,updatedAt=stamp,timeScope=time_scope)
            state.status.setdefault('_threats',{})[subject] = value
            _summarize_threats(state)
            meta[meta_key] = dict(q,reportedAt=stamp)
            continue
        else:
            value = dict(values, updatedAt=stamp)
        value["timeScope"] = time_scope
        value["certainty"] = q.get("certainty", "unknown") if target != "threat" else values.get("certainty", "suspected")
        state.status[target] = value
        if target == 'location':
            project_display_location(state,values,stamp,q)
        if target == 'tracker':
            value['reportId'] = str(report.get('asset_id',''))+':'+str(stamp)
        meta[meta_key] = dict(q, reportedAt=stamp)

    # A currently seen pedestrian in this same accepted sentence supports
    # generic appearance knowledge. A past foot report or a different lane's
    # vehicle sight cannot provide this implication.
    visual, movement = state.status.get('visual',{}), state.status.get('mobility',{})
    report_id = str(report.get('asset_id',''))+':'+str(stamp)
    if (visual.get('state') in ('visual','regained') and visual.get('targetKind') != 'vehicle'
            and visual.get('reportId') == movement.get('reportId') == report_id
            and movement.get('mode') == 'foot' and movement.get('timeScope') != 'historical'
            and movement.get('certainty') != 'possible'
            and _subject(visual.get('subjectId')) == _subject(movement.get('subjectId'))):
        subject = _subject(visual.get('subjectId'))
        state.status.setdefault('_appearanceKnowledge',{})[subject] = dict(
            subjectId=subject,known=True,updatedAt=stamp,knownUpdatedAt=stamp,
            timeScope=visual.get('timeScope','current'),certainty=visual.get('certainty','unknown'),
            knowledgeKind='person_observation',reportId=report_id)
