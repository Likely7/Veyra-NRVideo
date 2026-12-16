"""Read verified radio metadata and project reported facts into HUD interface 1.

This is downstream of acoustic confirmation. Context glosses are report labels,
never verbatim subtitles. Numeric dispatch IDs and speech-context IDs stay separate.
"""
from copy import deepcopy
from functools import lru_cache
import json
import re
from math import isfinite
from pathlib import Path
import sqlite3

from .police_clothing import clothing_update, merge_clothing
from .police_support import support_update, unit_identity
from .police_semantics import normalize_reviewed_effects
from .police_ui_metadata import (annotation_is_accepted, common_effects, apply_reviewed_effects,
                                project_display_location, merge_single_person, report_fields, shared_labels)


VERIFIED = {'verified_event', 'verified_speech_context', 'verified_grammar_no_event_id'}
ROLES = {'dispatch_central': 'dispatcher', 'dispatch_heli': 'air_dispatch',
         'police_radio': 'officer'}
NATIVE_NAMED_IDENTITIES = {
    f'dispatch: suspect known{priors} - {name}': name.replace(' ', '_')
    for name in ('jason duval', 'lucia caminos') for priors in ('', ' with priors')}

# These native descriptors do not identify a single paint hue.
COLOR_DESCRIPTORS = {'branded', 'wrapped', 'multi-colored', 'brightly colored',
                     'dark colored', 'light colored'}


def _vehicle_name(text):
    """Remove the grammar's article/measure word, retaining the actual name."""
    text = text.strip()
    inside = text.startswith('在一')
    text = re.sub(r'^(?:驾驶|在)?一[辆架艘台]', '', text)
    if inside:
        text = text.removesuffix('内')
    return re.sub(r'^(?:(?:driving|in) )?(?:an? )?', '', text, flags=re.I)


def _mobility_description(fact):
    name = fact.get('model') or fact.get('vehicleClass') or {
        'foot': '徒步', 'motorcycle': '摩托车', 'bicycle': '自行车',
        'aircraft': '航空器', 'boat': '船只', 'parachute': '降落伞',
        'swimming': '游泳', 'train': '列车', 'airborne': '空中移动',
        'vehicle': '载具'}.get(fact.get('mode'), fact.get('movementDetail') or fact.get('description') or '未知车辆')
    qualifiers = [fact.get('movementDetail', ''), fact.get('modifier', '')]
    if fact.get('colorKey') in COLOR_DESCRIPTORS:
        qualifiers.append(fact.get('colorLabel', ''))
    if fact.get('model'):
        qualifiers.append(fact.get('era', ''))
    return ' · '.join(dict.fromkeys(v for v in (*qualifiers, name) if v))


def _important_alert(report):
    """Short, explicit alerts; ordinary reports remain in the normal captions."""
    if 'dispatch: officer down' in report.get('rule_names', []):
        return dict(kind='officer_down', label='警员倒地')
    return None


def project(document):
    """An audio shared by several rules contributes only facts common to all."""
    if "ui_annotation" in document:
        annotation = document["ui_annotation"]
        if not annotation_is_accepted(document):
            return {}
        effects = list(annotation.get("effects", [])) if annotation.get("ui_relevance") == "update" else []
        # These complete, verified native identity events were exported with
        # their reviewed identities in contextual_effects. Unlike vocabulary
        # fragments, the event itself already confirms the named suspect.
        if (annotation.get("ui_relevance") == "update" and document.get("metadata_status") in VERIFIED
                and not annotation.get('review_refs')):
            confirmed = document.get("confirmed", {})
            subjects = {NATIVE_NAMED_IDENTITIES[row["native_rule_name"]]
                        for key in ("events", "grammar_expansions") for row in confirmed.get(key, [])
                        if row.get("native_rule_name") in NATIVE_NAMED_IDENTITIES}
            if len(subjects) == 1:
                subject = next(iter(subjects))
                for item in annotation.get("contextual_effects", []):
                    values, qualifiers = item.get("values", {}), item.get("qualifiers", {})
                    if (item.get("target") == "appearance" and item.get("operation", "set") == "set"
                            and values.get("subjectId") == subject and values.get("identityConfirmed") is True
                            and isinstance(values.get("name"), str) and values["name"].strip()
                            and qualifiers.get("time_scope") == "current"
                            and qualifiers.get("certainty") == "asserted" and item not in effects):
                        effects.append(item)
        return {"_ui_effects": normalize_reviewed_effects(document, effects)}
    c = document.get('confirmed', {})
    names = {e['native_rule_name'] for e in c.get('events', []) if e.get('native_rule_name')}
    names.update(e['native_rule_name'] for e in c.get('grammar_expansions', []) if e.get('native_rule_name'))
    if len(names) <= 1:
        return _project_rule(document)
    alternatives = []
    for name in sorted(names):
        selected = dict(c)
        for key in ('events', 'grammar_expansions'):
            selected[key] = [e for e in c.get(key, []) if e.get('native_rule_name') == name]
        alternatives.append(_project_rule(dict(document, confirmed=selected)))
    return {k: shared_labels(v, [a[k] for a in alternatives[1:]])
            for k, v in alternatives[0].items()
            if all(k in a and report_fields(a[k]) == report_fields(v) for a in alternatives[1:])}


def _project_rule(document):
    """Only explicit native rule/context meanings and verified top-level values."""
    if document.get('metadata_status') not in VERIFIED:
        return {}
    c = document.get('confirmed', {})
    rules = {e['native_rule_name'] for e in c.get('events', []) if e.get('native_rule_name')}
    rules.update(e['native_rule_name'] for e in c.get('grammar_expansions', []) if e.get('native_rule_name'))
    context = c.get('speech_context_name', '')
    grouped = {}
    for v in c.get('parameters', []):
        if v.get('value_basis') == 'verified_original_grammar_expansion':
            grouped.setdefault(v['slot_name'], []).append(v)
    # Repeated slots can describe different people, colors or streets. Preserve
    # them in the report, but do not arbitrarily select a value for one HUD row.
    p = {n: values[0] for n, values in grouped.items()
         if len({(v.get('value_en'), v.get('value_zh')) for v in values}) == 1}

    def value(*names):
        return next((p[n].get('value_zh') or p[n].get('value_en', '') for n in names if n in p), '')

    def original(*names):
        return next((p[n].get('value_en', '') for n in names if n in p), '')

    result = {}
    alert = _important_alert(dict(rule_names=rules, speech_context_name=context,
                                  action_phase=document.get('semantic_annotation', {}).get('action_phase')))
    if alert:
        result['majorEvent'] = alert
    lost = any(r in ('commentary: lost eyes on suspect', 'dispatch: copy unit lost visual')
               or r.startswith('commentary: lost visual ') for r in rules)
    lost |= context.startswith(('dispatch_lost_visual', 'dispatch_lost_suspect', 'dispatch_lost_subject',
                                'dispatch_update_lost_suspect', 'dispatch_update_lost_vehicle'))
    regained = any(r.startswith('commentary: regained visual ') for r in rules)
    visual = ('dispatch: suspect spotted in location' in rules or context == 'dispatch_arrival_visual'
              or context.startswith(('dispatch_confirm_wanted_suspect', 'dispatch_confirm_wanted_vehicle'))
              or c.get('utterance_en', '').startswith('Visual ID on our '))
    if lost or regained or visual:
        result['visual'] = dict(state='lost' if lost else 'regained' if regained else 'visual', source='officer')
    if 'dispatch: suspect spotted via cctv tapes' in rules:
        result['visual'] = dict(state='reported', source='cctv')
    if any(r.startswith('dispatch: possible suspect') for r in rules):
        result['visual'] = dict(state='suspected', source='witness')
    if 'dispatch: all units stand down' in rules:
        result['clear'] = True
        result['search'] = dict(state='standdown')
    elif 'dispatch: search around suspect vehicle' in rules:
        result['search'] = dict(state='ordered')

    # Match the native wanted-star phases, independently of threat/support.
    # Different star-count aliases still agree on the phase; do not guess a
    # numerical wanted level from an audio shared by several native rules.
    if any(r.startswith('dispatch: transition from wanted to heat ') for r in rules) or (
            rules & {'commentary: lack of activity heat', 'dispatch: heat reminder suspect last seen driving'}):
        result['wantedPhase'] = dict(state='heat')
    elif any(r.startswith('dispatch: transition from heat to wanted ') for r in rules):
        result['wantedPhase'] = dict(state='pursuit')
        result['visual'] = dict(state='visual', source='officer')
        visual = True
    elif lost:
        result['wantedPhase'] = dict(state='visual_lost')
    elif regained or visual:
        result['wantedPhase'] = dict(state='pursuit')
    elif 'dispatch: crime reported by alarm' in rules:
        result['wantedPhase'] = dict(state='visual_lost')
    elif rules & {'dispatch: crime near location', 'dispatch: crime outside location',
                  'dispatch: crime report in area', 'dispatch: crime suspect in area'}:
        result['wantedPhase'] = dict(state='reported')
    elif rules & {'dispatch: search around suspect vehicle', 'dispatch: response to arrival robbery in progress'}:
        result['wantedPhase'] = dict(state='responding')

    # A deployment address describes the deployment, not the suspect's position.
    place_slots = ('in area', 'at location', 'specific building with address - enterable only',
                  'specific building - enterable only', 'specific building', 'building name on street',
                  'building name', 'street crossing', 'street', 'area')
    place = value(*place_slots)
    direction = value('direction bound', 'direction')
    suspect_location = lost or regained or visual or any(r.startswith((
        'commentary: suspect ', 'commentary: tracking location', 'dispatch: suspect spotted',
        'dispatch: last known location', 'dispatch: ping from')) for r in rules)
    incident_location = any(r.startswith(('dispatch: crime ', 'dispatch: reports of ')) for r in rules)
    if place and (suspect_location or incident_location):
        source = 'tracker' if any('tracker' in r or r == 'commentary: tracking location update' for r in rules) else (
            'cctv' if 'dispatch: suspect spotted via cctv tapes' in rules else
            'witness' if incident_location or 'dispatch: last known location from caller' in rules else 'officer')
        role = 'incident' if incident_location else 'destination' if any('heading to location' in r for r in rules) else 'reported'
        if 'parking structure' in p:
            place = value('parking structure') + ' · ' + place
        place_en = ' · '.join(filter(None, (original('parking structure'), original(*place_slots))))
        result['location'] = dict(place=place, placeLabelEn=place_en, source=source, role=role)
        if direction:
            result['location']['direction'] = direction
    vehicle_rules = any(r.startswith(('dispatch: suspect automobile description',
                                     'commentary: update - found suspect in a new vehicle'))
                        or r in ('dispatch: heat reminder suspect last seen driving',
                                 'dispatch: suspect driving a special vehicle',
                                 'dispatch: suspect in a special vehicle',
                                 'commentary: suspect heading in a vehicle',
                                 'commentary: suspect heading in a road vehicle') for r in rules)
    vehicle_mode = 'car' if vehicle_rules else None
    for fragment, mode in [('on foot', 'foot'), ('on motorcycle', 'motorcycle'),
                           ('on bicycle', 'bicycle'), ('in aircraft', 'aircraft'), ('in boat', 'boat')]:
        if any(r in ('dispatch: suspect ' + fragment, 'commentary: suspect ' + fragment) for r in rules):
            vehicle_mode = mode
    if 'commentary: suspect abandoned vehicle' in rules:
        vehicle_mode = 'foot' if 'on foot' in c.get('utterance_en', '').lower() else 'unknown'
    if vehicle_mode:
        mobility = dict(mode=vehicle_mode)
        if vehicle_mode != 'foot':
            for field, slots in [('model', ('automobile model', 'a automobile model')),
                                 ('vehicleClass', ('automobile class', 'a automobile class', 'road vehicle class',
                                  'a road vehicle class', 'driving a road vehicle class', 'in a road vehicle class',
                                  'motorcycle class', 'a motorcycle class', 'bicycle class', 'a bicycle class',
                                  'aircraft class', 'a aircraft class', 'boat class', 'a boat class', 'a special vehicle'))]:
                entry = next((p[n] for n in slots if n in p), None)
                if entry:
                    mobility[field] = _vehicle_name(entry.get('value_zh') or entry.get('value_en', ''))
                    mobility[field + 'En'] = _vehicle_name(entry.get('value_en', ''))
                    mobility[field + 'Key'] = mobility[field + 'En'].lower()
            for slot in ('a color', 'color'):
                if slot in p:
                    mobility['colorKey'] = re.sub(r'^an? ', '', p[slot].get('value_en', '').lower())
                    mobility['colorLabel'] = value(slot)
                    mobility['colorLabelEn'] = original(slot)
                    break
            if value('a vehicle adjective'):
                mobility['modifier'] = _vehicle_name(value('a vehicle adjective'))
                mobility['modifierEn'] = _vehicle_name(original('a vehicle adjective'))
            if value('vehicle era'):
                mobility['era'] = value('vehicle era')
                mobility['eraEn'] = original('vehicle era')
            if 'commentary: update - found suspect in a new vehicle' in rules:
                mobility['newVehicle'] = True
        mobility['description'] = _mobility_description(mobility)
        result['mobility'] = mobility
        if direction:
            result['mobility']['direction'] = direction
            if 'location' not in result:
                result['location'] = dict(place='', direction=direction, source='officer', role='reported')

    if 'dispatch: lost tracker ping' in rules:
        result['tracker'] = dict(active=False, state='lost', hasNewLocation=False, label='追踪器信号中断')
    elif any(r.startswith('dispatch: ping from') or r == 'dispatch: regained tracker ping' for r in rules):
        result['tracker'] = dict(active=True, state='active', hasNewLocation=bool(place), label='收到追踪器通报')
    if 'dispatch: suspect may be armed' in rules:
        result['threat'] = dict(label='可能携带武器', certainty='suspected')
    elif any(r in ('dispatch: suspect confirmed armed', 'dispatch: suspect armed and dangerous',
                    'dispatch: suspects armed and dangerous', 'dispatch: suspect confirmed heavily armed') for r in rules):
        result['threat'] = dict(label='重武装嫌犯' if 'dispatch: suspect confirmed heavily armed' in rules else '武装嫌犯', certainty='confirmed')
    if 'dispatch: suspects have split up' in rules:
        result['suspects'] = dict(state='split', label='多名嫌犯已分开')
    known = {'dispatch: suspect known - jason duval': ('jason', '杰森'),
             'dispatch: suspect known with priors - jason duval': ('jason', '杰森'),
             'dispatch: suspect known - lucia caminos': ('lucia', '露西娅'),
             'dispatch: suspect known with priors - lucia caminos': ('lucia', '露西娅')}
    for rule in rules & known.keys():
        _, name = known[rule]
        result['suspects'] = dict(state='identified', label=name, identified=True)
    appearance_slots = ('a ethnicity presenting gender', 'presenting gender', 'ethnicity presenting gender',
                        'suspect age', 'suspect build', 'suspect height', 'hair color')
    clothing = [value(n) for n in appearance_slots]
    garments = clothing_update(c, rules)
    if garments:
        result['clothing'] = garments
    if any('suspect description' in r or 'new look' in r for r in rules) and any(clothing):
        # No implicit A/B or named-character assignment from voice or pronouns.
        result['appearance'] = dict(description=' · '.join(v for v in clothing if v),
                                    descriptionEn=' · '.join(filter(None, map(original, appearance_slots))),
                                    subjectId='unattributed')

    deployment = support_update(c, rules, context)
    if deployment:
        result['deployment'] = deployment
    return result


_SUSPECT_DOWN_NATIVE_HASHES = frozenset(('42f6722a', '6ff3ab17'))
_SUSPECT_DOWN_NATIVE_NAMES = frozenset(('dispatch: one suspect down', 'dispatch: final suspect down'))


def _native_suspect_down(document):
    if document.get('category') != 'dispatch_central':
        return False
    known = document.get('confirmed', {})
    expansions = known.get('grammar_expansions', [])
    raw_hashes = list(known.get('native_rule_hashes', []))
    raw_hashes.extend(h for e in expansions if (h := e.get('native_rule_hash')))
    names = {name for g in expansions if (name := g.get('native_rule_name'))}
    annotation = document.get('ui_annotation', {})
    if document.get('metadata_status') not in VERIFIED:
        if annotation.get('association_basis') != 'exact_resource_text_native_grammar_match' or not annotation_is_accepted(document):
            return False
        refs = [str(ref).split(':') for ref in annotation.get('review_refs', [])]
        if not refs or any(len(ref) != 4 or ref[0] != 'native' for ref in refs):
            return False
        raw_hashes.extend(ref[2] for ref in refs)
    hashes = {str(h).lower().removeprefix('0x') for h in raw_hashes}
    # A document can have multiple native associations. Require agreement
    # rather than treating one possible association as a terminal report.
    return bool(hashes or names) and hashes <= _SUSPECT_DOWN_NATIVE_HASHES and names <= _SUSPECT_DOWN_NATIVE_NAMES


class PoliceCatalog:
    def __init__(self, path):
        self.db = sqlite3.connect(Path(path).resolve().as_uri() + '?mode=ro', uri=True)
        if self.db.execute('PRAGMA user_version').fetchone()[0] != 3:
            self.db.close()
            raise ValueError('Police metadata requires database schema 3')
        self.translations = {}
        self.suspect_down_audio = frozenset()
        if self.db.execute("SELECT 1 FROM sqlite_master WHERE type='table' AND name='pursuit_reset_audio'").fetchone():
            self.suspect_down_audio = frozenset(asset_id for asset_id, in self.db.execute(
                "SELECT asset_id FROM pursuit_reset_audio WHERE event='suspect_down'"))
        if self.db.execute("SELECT 1 FROM sqlite_master WHERE type='table' AND name='official_parameter_translations'").fetchone():
            for slot, en, zh, originals, evidence, method in self.db.execute(
                    'SELECT slot_name,value_en,value_zh,original_zh_variants_json,evidence_json,method FROM official_parameter_translations'):
                self.translations[slot, en] = dict(value_zh=zh, originals=json.loads(originals),
                                                   evidence=json.loads(evidence), method=method)

    def close(self):
        self.resolve.cache_clear()
        self.db.close()

    @lru_cache(maxsize=128)
    def resolve(self, asset_ids):
        documents = []
        for aid in asset_ids:
            row = self.db.execute('SELECT metadata_json FROM audio_metadata WHERE asset_id=?', (aid,)).fetchone()
            if row is None:
                return None  # A canonical PCM alias without metadata is not independent evidence.
            d = self._translate(json.loads(row[0]))
            if d.get('category') not in ROLES:
                return None
            documents.append(d)
        if not documents:
            return None
        native_verified = all(d.get('metadata_status') in VERIFIED for d in documents)
        semantic_verified = all(annotation_is_accepted(d) for d in documents)
        verified = native_verified or semantic_verified
        projections = [project(d) for d in documents]
        common = {k: v for k, v in projections[0].items() if all(p.get(k) == v for p in projections[1:])}
        if semantic_verified:
            common = {"_ui_effects": common_effects([p.get("_ui_effects", []) for p in projections])}
        suspect_down = verified and all(aid in self.suspect_down_audio or _native_suspect_down(doc)
                                       for aid,doc in zip(asset_ids,documents))
        if suspect_down:
            common = {}
        first = documents[0]
        c = first.get('confirmed', {})
        a = first.get('semantic_annotation', {})
        meanings = {d.get('semantic_annotation', {}).get('meaning_zh') or
                    d.get('source_interpretation', {}).get('meaning_zh', '') for d in documents}
        roles = {d.get("ui_annotation", {}).get("speaker_role") or ROLES[d['category']] for d in documents}
        utterances = {d.get('confirmed', {}).get('utterance_en', '') for d in documents}
        return dict(asset_id=asset_ids[0], candidate_asset_ids=list(asset_ids), confirmed=verified,
                    native_association_verified=native_verified, semantic_review_verified=semantic_verified,
                    metadata_status=sorted({d.get('metadata_status', '') for d in documents}),
                    category=first.get('category'), event_system=first.get('event_system'),
                    event_ids=sorted({e['event_id'] for d in documents for e in d.get('confirmed', {}).get('events', [])}),
                    native_rule_hashes=sorted({h for d in documents for h in d.get('confirmed', {}).get('native_rule_hashes', [])}),
                    rule_names=sorted({e['native_rule_name'] for d in documents
                                       for e in d.get('confirmed', {}).get('grammar_expansions', []) if e.get('native_rule_name')}),
                    speech_context_hash=c.get('speech_context_hash'), speech_context_name=c.get('speech_context_name'),
                    audio_group=first.get('audio_group'), speaker_role=next(iter(roles)) if len(roles) == 1 else '',
                    parameters=c.get('parameters', []) if len(documents) == 1 else [],
                    utterance_en=next(iter(utterances)) if len(utterances) == 1 else '',
                    message_intent=a.get('message_intent'), action_phase=a.get('action_phase'),
                    meaning_zh=next(iter(meanings)) if len(meanings) == 1 else '',
                    normalized_effects=deepcopy(common.get('_ui_effects', [])),
                    schema_version=min((d.get('ui_annotation', {}).get('schema_version', 1) for d in documents), default=1),
                    semantic_review_refs=[d.get('ui_annotation', {}).get('review_refs', []) for d in documents],
                    updates=common if verified else {}, alias_metadata_agrees=all(p == projections[0] for p in projections),
                    **({'pursuit_reset':'suspect_down'} if suspect_down else {}))

    def _translate(self, document):
        substitutions = {}

        def parameters(value):
            if isinstance(value, dict):
                repair = self.translations.get((value.get('slot_name'), value.get('value_en')))
                old = value.get('value_zh')
                if repair and old in repair['originals'] and old != repair['value_zh']:
                    value.update(value_zh=repair['value_zh'], original_value_zh=old,
                                 translation_basis=repair['method'], translation_evidence=repair['evidence'])
                    substitutions[old] = repair['value_zh']
                for key, child in list(value.items()):
                    if key != 'translation_evidence':
                        parameters(child)
            elif isinstance(value, list):
                for child in value:
                    parameters(child)

        parameters(document)
        # Keep Chinese glosses consistent. Native English and stored source JSON
        # retain their original contents and verification.
        for key in ('source_interpretation', 'semantic_annotation'):
            gloss = document.get(key, {})
            if isinstance(gloss.get('meaning_zh'), str):
                original = gloss['meaning_zh']
                for old, new in sorted(substitutions.items(), key=lambda pair: -len(pair[0])):
                    gloss['meaning_zh'] = gloss['meaning_zh'].replace(old, new)
                if original != gloss['meaning_zh']:
                    gloss['original_meaning_zh'] = original
        return document

    def for_track(self, lib, audio_id):
        public_aliases = getattr(lib, 'source_aliases_for', None)
        if public_aliases is not None:
            return self.resolve(public_aliases(audio_id))
        n = lib.by_id[audio_id]
        aliases = [audio_id]
        if lib.db.execute("SELECT 1 FROM sqlite_master WHERE name='aliases'").fetchone():
            aliases += [r[0] for r in lib.db.execute('SELECT id FROM aliases WHERE n=? ORDER BY id', (n,)) if r[0] != audio_id]
        return self.resolve(tuple(aliases))


class PoliceState:
    def __init__(self, *, after=-1):
        self.status = {}
        self.tokens = {}
        self._pursuit_boundary = after
        # Recognition lanes can finish in different polls. Retain a bounded
        # recent window so a late independent fact is reduced in event order,
        # while newer changes and explicit clears still take precedence.
        self._history = []
        self._seen = set()
        self._checkpoint = {}
        self._cutoff = -1
        self._serial = 0

    def end_pursuit(self, stamp):
        if not isfinite(stamp) or stamp <= self._pursuit_boundary:
            return False
        later = [report for _,_,_,report in self._history if report.get('startedAt', report['updatedAt']) > stamp]
        self.__init__(after=stamp)
        for report in later:
            self.apply(report)
        return True

    def apply(self, report):
        if not report or not report.get('confirmed'):
            return
        token = report['occurrence']
        channel = report.get('channel', '')
        key = (channel,json.dumps(token,sort_keys=True))
        stamp = report['updatedAt']
        if key in self._seen or stamp <= self._cutoff or not isfinite(stamp):
            return
        # Recognition can finish after a WASTED cue for a radio call that
        # started before it. The audio onset identifies the old pursuit.
        if self._pursuit_boundary >= 0 and report.get('startedAt', stamp) <= self._pursuit_boundary:
            return
        if report.get('pursuit_reset') == 'suspect_down' and self.end_pursuit(stamp):
            return 'suspect_down'
        self.tokens[channel] = token
        self._seen.add(key)
        self._serial += 1
        late = bool(self._history and stamp < self._history[-1][0])
        self._history.append((stamp,self._serial,key,deepcopy(report)))
        if late:
            self._history.sort(key=lambda item:(item[0],item[1]))
            self.status = deepcopy(self._checkpoint)
            for _,_,_,item in self._history:
                self._reduce(item)
        else:
            self._reduce(report)
        if len(self._history) > 128:
            old_stamp,_,old_key,old_report = self._history.pop(0)
            current = self.status
            self.status = deepcopy(self._checkpoint)
            self._reduce(old_report)
            self._checkpoint = deepcopy(self.status)
            self.status = current
            self._seen.discard(old_key)
            self._cutoff = old_stamp

    def _reduce(self, report):
        stamp = report['updatedAt']
        delta = report.get('updates', {})
        if "_ui_effects" in delta:
            apply_reviewed_effects(self, delta["_ui_effects"], stamp, report)
        else:
            if delta.get('clear'):
                self.status.clear()
            for k, v in delta.items():
                if k not in ('clear', 'deployment', 'identity', 'clothing'):
                    self.status[k] = self._mobility(v, stamp) if k == 'mobility' else dict(v, updatedAt=stamp)
            if 'location' in delta:
                project_display_location(self, delta['location'], stamp)
            if 'clothing' in delta:
                self.status['clothing'] = merge_clothing(self.status.get('clothing'), delta['clothing'], stamp, report.get('subject_id'))
            if 'deployment' in delta:
                item = dict(delta['deployment'], updatedAt=stamp, assetId=report.get('asset_id',''))
                old = self.status.get('deployments', [])
                if item.get('stage') != 'reported':
                    self.status['deployments'] = [i for i in old if unit_identity(i) != unit_identity(item)] + [item]
        self._refresh_wanted_style(stamp)
        self._refresh_action(stamp)
        # Keep the complete recognized information, even where no HUD fact is defined.
        self.status['lastReport'] = {k: deepcopy(v) for k, v in report.items() if k != 'updates'}

    def _refresh_wanted_style(self, stamp):
        phase_fact = self.status.get('wantedPhase', {})
        phase = phase_fact.get('state')
        visual = self.status.get('visual',{})
        if (phase not in ('heat','inactive') or phase_fact.get('updatedAt',-1) < visual.get('updatedAt',-1)):
            if visual.get('state') in ('visual','regained'):
                phase = 'pursuit'
            elif visual.get('state') == 'lost':
                phase = 'visual_lost'
        if phase:
            vehicle = self.status.get('mobility', {})
            def reliable(fact):
                return fact.get('certainty') != 'possible'
            people = self.status.get('appearances',[]) + [self.status.get('appearance',{})]
            known = (self.status.get('suspects', {}).get('state') == 'identified'
                     or any(reliable(p) and any(p.get(k) for k in ('description','marking','known','identityConfirmed'))
                            for p in people if p.get('subjectId') != 'suspect_c')
                     or any(reliable(p) and p.get('known') for p in self.status.get('_appearanceKnowledge',{}).values()
                            if p.get('subjectId') != 'suspect_c')
                     or any(reliable(part) and part.get('description') for person in self.status.get('clothing', [])
                            if person.get('subjectId') != 'suspect_c'
                            for part in person.get('parts', {}).values())
                     or (reliable(vehicle) and vehicle.get('mode') != 'foot' and any(vehicle.get(k) for k in
                             ('model', 'vehicleClass', 'colorKey'))))
            style = ('heat_known' if known else 'heat_unknown') if phase == 'heat' else (
                'responding' if phase == 'pursuit' and visual.get('state') not in ('visual','regained') else phase)
            previous = self.status.get('wantedStyle', {})
            self.status['wantedStyle'] = dict(state=style, traitsKnown=bool(known),
                updatedAt=stamp if previous.get('state') != style else previous['updatedAt'])

    def _refresh_action(self, stamp):
        visual=self.status.get('visual',{})
        search=self.status.get('search',{})
        style=self.status.get('wantedStyle',{})
        state=style.get('state','responding')
        if not style and visual.get('state') in ('reported','suspected'):
            state='reported'
        if search.get('state') == 'standdown' and search.get('updatedAt',-1) >= max(
                visual.get('updatedAt',-1),style.get('updatedAt',-1)):
            state='inactive'
        if state == 'inactive':
            for key in ('mobility','location','displayLocation','knownLocation','deploymentLocation',
                        'appearance','appearances','clothing','deployments','deploymentPlans',
                        'deploymentNotice','threat','_threats','_appearanceKnowledge','tracker',
                        '_directVisual','_visualContacts','_multiplePeople'):
                self.status.pop(key,None)
        labels={'heat_known':'区域警戒 · 特征已知','heat_unknown':'区域警戒 · 特征未知',
                'inactive':'各单位撤回','responding':'正在响应','reported':'接到报案',
                'visual_lost':'失去目视','pursuit':'重新目视' if visual.get('state') == 'regained' else '目视追捕'}
        if state == 'pursuit' or state != 'inactive' and search.get('state') == 'standdown':
            self.status.pop('search',None)
        if state == 'visual_lost' and search.get('state') in ('active','ordered'):
            labels[state]='失去目视 · 搜寻中'
        if state == 'reported' and visual.get('state') == 'suspected': labels[state]='疑似发现'
        if not (style or visual or search): return
        clock=max(style.get('updatedAt',-1),visual.get('updatedAt',-1),
                  search.get('updatedAt',-1) if state in ('inactive','visual_lost') else -1)
        self.status['action'] = dict(state=state,label=labels.get(state,'正在响应'),updatedAt=clock)
        self.status['wantedStyle']=dict(style,state=state,updatedAt=clock)

    def _mobility(self, update, stamp, *, replace_conflicts=True):
        old = self.status.get('mobility', {})
        # Description pt 1 and pt 2 can supply class/color and model separately.
        # An explicit replacement or conflicting description starts a new vehicle.
        refinement = (not replace_conflicts and update.get('mode') == 'car'
                      and old.get('mode') in (None, 'unknown', 'vehicle'))
        replace = (update.get('newVehicle') or (old.get('mode') != update.get('mode') and not refinement)
                   or update.get('mode') == 'foot'
                   or (replace_conflicts and any(old.get(k) and update.get(k) and old[k] != update[k]
                          for k in ('modelKey', 'vehicleClassKey', 'colorKey'))))
        fact = {} if replace else dict(old)
        for field in ('model', 'vehicleClass', 'colorLabel', 'movementDetail', 'modifier', 'era'):
            if field in update and field+'En' not in update:
                fact.pop(field+'En', None)
        fact.update({k: v for k, v in update.items() if k not in ('description', 'descriptionEn', 'newVehicle')})
        for key in ('model', 'vehicleClass', 'colorKey', 'modifier', 'era'):
            if key in update:
                fact[key + 'UpdatedAt'] = stamp
        fact['description'] = _mobility_description(fact)
        # The single row clock is the oldest displayed component. A model-only
        # supplement must not make an older paint report appear newly confirmed.
        label_key = 'model' if fact.get('model') else 'vehicleClass'
        clocks = [fact.get(label_key + 'UpdatedAt', stamp)]
        clocks.extend(fact[k + 'UpdatedAt'] for k in ('colorKey', 'modifier', 'era')
                      if fact.get(k) and k + 'UpdatedAt' in fact)
        fact['updatedAt'] = min(clocks)
        return fact

    def snapshot(self):
        if not self.status:
            return None
        result = deepcopy(self.status)
        merge_single_person(result)
        # Generic observed appearance is a knowledge fact, never a fabricated
        # description. Prefer actual descriptions/garments in the same space.
        for subject,knowledge in result.get('_appearanceKnowledge',{}).items():
            if subject == 'suspect_c' or knowledge.get('certainty') == 'possible':
                continue
            if subject == 'unattributed':
                if not (result.get('appearance') or result.get('appearances') or any(
                        p.get('parts') for p in result.get('clothing',[]))):
                    if 'appearances' in result:
                        result['appearances'].append(deepcopy(knowledge))
                    else:
                        result['appearance'] = deepcopy(knowledge)
            else:
                people = result.setdefault('appearances',[])
                match = next((p for p in people if p.get('subjectId') == subject),None)
                if match:
                    match.update(known=True,knownUpdatedAt=knowledge['updatedAt'])
                elif not any(p.get('subjectId') == subject and p.get('parts') for p in result.get('clothing',[])):
                    people.append(deepcopy(knowledge))
        merge_single_person(result)
        # Native data also contains unused third-suspect sentences. Preserve
        # their canonical facts, while the approved HUD only has two people.
        for key in ('appearances','clothing'):
            if key in result:
                result[key] = [person for person in result[key] if person.get('subjectId') != 'suspect_c']
        if result.get('appearance',{}).get('subjectId') == 'suspect_c':
            result.pop('appearance')
        for group in ('deployments', 'deploymentPlans'):
            for report in result.get(group, []):
                report['unitId'] = unit_identity(report)
        movement = result.get('mobility',{})
        if movement.get('mode') in ('swimming','parachute','airborne'):
            # The approved HUD has a movement bucket and vehicle buckets.
            # Keep the precise mode in data; reuse its existing movement row.
            movement['reportedMode'] = movement['mode']
            movement['mode'] = 'foot'
        # Interface 1 renders these existing text fields. Preserve a sentence's
        # possibility in its value without adding QML rows or new HUD states.
        def qualify(fact, field):
            text = fact.get(field)
            if fact.get('certainty') == 'possible' and text and not str(text).startswith(('可能','疑似')):
                fact[field] = '可能：'+str(text)
        qualify(result.get('mobility',{}),'description')
        qualify(result.get('location',{}),'place')
        qualify(result.get('displayLocation',{}),'place')
        qualify(result.get('appearance',{}),'description')
        for person in result.get('appearances',[]):
            qualify(person,'description')
        for person in result.get('clothing',[]):
            for part in person.get('parts',{}).values():
                qualify(part,'type')
                qualify(part,'description')
        return result


def update_from_audio_id(catalog, state, audio_id, *, confirmed, timestamp, occurrence, aliases=(), subject_id=None):
    """Public boundary for a recognizer: IDs in, metadata and HUD snapshot out.

    timestamp uses the audio playout clock in seconds. occurrence identifies a
    particular broadcast; repeated notifications of that broadcast keep its age.
    """
    if confirmed is not True:
        return dict(report=None, status=state.snapshot())
    if not isfinite(timestamp) or timestamp < 0:
        raise ValueError('A confirmed audio ID requires a finite nonnegative playout timestamp')
    if occurrence is None:
        raise ValueError('A confirmed audio ID requires a broadcast occurrence ID')
    ids = tuple(dict.fromkeys((audio_id, *aliases)))
    metadata = catalog.resolve(ids)
    report = dict(metadata, updatedAt=timestamp, occurrence=occurrence) if metadata else None
    if report is not None and subject_id is not None:
        report['subject_id'] = subject_id
    state.apply(report)
    return dict(report=report, status=state.snapshot())
