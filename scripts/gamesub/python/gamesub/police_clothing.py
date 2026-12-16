"""Verified clothing descriptions and part-local updates for the police HUD."""
from copy import deepcopy
import re

PARTS = {'top': ('clothing top type',), 'bottom': ('clothing bottom type',),
         'fullBody': ('clothing full body type',), 'headgear': ('a headgear', 'headgear')}


def bare(value):
    return re.sub(r'^(?:an? |一[顶条个件套])', '', value.strip(), flags=re.I)


def clothing_update(confirmed, rules, *, parameter_bases=('verified_original_grammar_expansion',)):
    parameters = [p for p in confirmed.get('parameters', [])
                  if p.get('value_basis') in parameter_bases]
    sentence = confirmed.get('utterance_en', '').lower()
    parts = {}
    for part, slots in PARTS.items():
        candidates = [p for p in parameters if p['slot_name'] in slots]
        distinct = {p.get('value_en') for p in candidates}
        if len(distinct) != 1:
            continue
        p = candidates[0]
        kind = bare(p.get('value_zh') or p['value_en'])
        original = bare(p['value_en'])
        item = dict(type=kind, typeKey=original.lower(), typeEn=original)
        colors = [v for v in parameters if v['slot_name'] ==
                  ('a clothing full body colors' if part == 'fullBody' else 'a clothing colors')]
        # A shared color slot can occur before several different garments. Bind
        # only the color immediately describing this type in the verified line.
        matches = [v for v in colors if re.search(
            r'(?<!\w)' + re.escape(bare(v['value_en']).lower()) + r'\s+(?:colored\s+)?'
            + re.escape(item['typeKey']) + r'(?!\w)', sentence)]
        if len({v['value_en'] for v in matches}) == 1:
            item.update(colorLabel=bare(matches[0].get('value_zh') or matches[0]['value_en']),
                        colorKey=bare(matches[0]['value_en']).lower(), colorEn=bare(matches[0]['value_en']))
        item['description'] = ' · '.join(v for v in (item.get('colorLabel'), kind) if v)
        suffix = {'top': 'top', 'bottom': 'bottom', 'fullBody': 'full body', 'headgear': 'headgear'}[part]
        if any(r == 'commentary: update found suspect in a new look ' + suffix for r in rules):
            item['replacement'] = True
        parts[part] = item
    if not parts:
        return None
    # Pronouns, gender and voice alone never bind reports to a named person.
    subject = 'unattributed'
    subjects = set()
    for marker, key in [('first suspect', 'suspect_a'), ('second suspect', 'suspect_b'),
                        ('third suspect', 'suspect_c')]:
        if any(p['slot_name'].startswith(marker) for p in parameters):
            subjects.add(key)
    if len(subjects) == 1:
        subject = next(iter(subjects))
    if not subjects and any(r.startswith('dispatch: singular suspect description') for r in rules):
        subject = 'suspect_single'
    return dict(subjectId=subject, parts=parts)


def merge_clothing(previous, update, stamp, subject_id=None):
    """Only explicitly attributed reports share a person's clothing history."""
    subject = subject_id or update['subjectId']
    old_people = deepcopy(previous or [])
    # Unattributed parts are one independent report, never a composite person.
    old = next((p for p in old_people if p['subjectId'] == subject), {}) if subject != 'unattributed' else {}
    parts = dict(old.get('parts', {}))
    if update['parts'].get('fullBody', {}).get('replacement'):
        parts.pop('top', None)
        parts.pop('bottom', None)
    for part, value in update['parts'].items():
        prior = parts.get(part, {})
        replace = value.get('replacement') or prior.get('typeKey') != value.get('typeKey')
        fact = {} if replace else dict(prior)
        fact.update({k: v for k, v in value.items() if k not in ('replacement', 'description')})
        fact['typeUpdatedAt'] = stamp
        if 'colorKey' in value:
            fact['colorUpdatedAt'] = stamp
        fact['description'] = ' · '.join(v for v in (fact.get('colorLabel'), fact.get('type')) if v)
        fact['updatedAt'] = min(stamp, fact.get('colorUpdatedAt', stamp))
        parts[part] = fact
    person = dict(subjectId=subject, parts=parts)
    return [p for p in old_people if p['subjectId'] != subject] + [person]
