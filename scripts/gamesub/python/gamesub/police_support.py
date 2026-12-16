"""Reported support states from verified native rules and original grammar text."""
import re


# Keep legacy unit labels for existing HUDs; use stable IDs to merge reports.
UNIT_IDS = {
    '警力':'police', '特警':'swat', '战术单位':'tactical', '国安局':'noose', '空中单位':'air_unit',
    '军方':'military', '军方增援':'military', '路障':'roadblock', '警犬':'k9', '警犬单位':'k9',
    '水上单位':'maritime', '海岸警卫队':'coast_guard', '坦克':'tank', '坦克支援':'tank',
    '增援':'support', '急救':'emt', '消防':'fire', '绳降单位':'rappel',
}


def unit_identity(fact):
    unit = fact.get('unit', '')
    return fact.get('unitId') or UNIT_IDS.get(unit, unit)


DISPATCH_UNITS = {
    'any available units to location': '警力',
    'any available units to location - major incident': '警力',
    'unit to location': '警力', 'swat units to location': '特警',
    'tactical units to location': '战术单位', 'air unit to location': '空中单位',
    'emt to location': '急救', 'fire to location': '消防', 'k9 unit to location': '警犬单位',
    'copy unit requests emt': '急救', 'response to k9 unit dispatch': '警犬单位',
    'reinforcements': '增援', 'requesting tactical units': '战术单位',
    'six star reinforcements - armed noose': '国安局',
    'six star reinforcements - coastguard': '海岸警卫队',
    'six star reinforcements - tank': '坦克支援', 'rappeling reinforcements': '绳降单位',
    'boat reinforcements': '水上单位', 'military sending reinforcements': '军方增援',
    'swat units arriving': '特警', 'noose units arriving': '国安局',
    'tactical units arriving': '战术单位', 'additional cop units arriving': '警力',
    'additional reinforcements arriving': '增援',
}
REQUESTS = {
    'request_aviation_search': ('空中单位', '已请求航空搜索'),
    'request_emt': ('急救', '已请求急救'),
    'request_emt_lowkey': ('急救', '已请求急救'),
    'update_request_air': ('空中单位', '空中支援请求'),
    'update_request_backup': ('增援', '已请求增援'),
    'update_request_swat': ('特警', '已请求特警'),
    'update_request_noose_overwhelmed': ('国安局', '已请求国安局支援'),
}


def _stage(text):
    # A single native rule can contain both requests and arrival confirmations.
    # Interpret its verified original line instead of promoting the rule title.
    if re.search(r'\b(?:should|expected|expect)\b.*\b(?:soon|shortly)\b', text):
        return 'expected'
    if re.search(r'\b(?:required|needed|requested) on[ -]?scene\b', text):
        return 'requested'
    if re.search(r'\barriving\b|\bapproaching\b|\balmost (?:there|on scene)\b', text):
        return 'arriving'
    if re.search(r'\bon[ -]?scene\b|\b(?:have|has) arrived\b|\bnow here\b', text):
        return 'on_scene'
    if re.search(r'\ben[ -]?route\b|\binbound\b|\bincoming\b|\bcoming in\b|\bhead(?:ed|ing)\b|\bon the move\b|\bon (?:the|their|our) way\b|\bresponding\b', text):
        return 'en_route'
    if re.search(r'\bdispatch(?:ing|ed)?\b|\bsending\b|\bbeing (?:sent|deployed)\b|\bdeploy(?:ing|ed)\b', text):
        return 'dispatched'
    if re.search(r'\brequest(?:ing|ed)?\b|\bneed(?:ed)?\b|\brequired\b', text):
        return 'requested'
    if re.search(r'\bplease respond\b|\brespond (?:to|immediately)\b|\breport to\b', text):
        return 'ordered'
    return 'reported'


def support_update(confirmed, rules, context):
    """Return one explicit support fact, with no action-result or vehicle state."""
    short_context = context.removeprefix('dispatch_')
    if short_context.startswith('call_for_backup'):
        return dict(unit='增援', stage='requested', label='已请求增援')
    if short_context in REQUESTS:
        unit, label = REQUESTS[short_context]
        return dict(unit=unit, stage='requested', label=label)
    if short_context.startswith('roadblock_set'):
        kind = {'highway': '公路', 'highway_ramp': '匝道', 'intersection': '路口',
                'exit': '出口', 'perpendicular': '横向', 'ahead': '前方'}.get(
                    short_context.removeprefix('roadblock_set').lstrip('_'), '')
        return dict(unit='路障', stage='on_scene', label=kind+'路障已设置')

    native = {r.removeprefix('dispatch: ') for r in rules if r.startswith('dispatch: ')}
    text = confirmed.get('utterance_en', '').lower().replace('’', "'")
    if any(r.startswith('roadblock on street') or r == 'six star reinforcements - armed vehicle roadblocks' for r in native):
        working = bool(re.search(r'\bbeing (?:implemented|stopped|set)\b|\bare stopping\b|\bin progress\b|\bsetting up\b', text))
        return dict(unit='路障', stage='deploying' if working else 'ordered',
                    label='路障部署中' if working else '路障部署指令')
    if 'air unit not available' in native:
        return dict(unit='空中单位', stage='unavailable', label='空中单位暂不可用')
    if 'air unit return to base' in native:
        return dict(unit='空中单位', stage='returning', label='空中单位返航')
    if 'air unit refuelling' in native or 'air unit our of fuel' in native:
        if 'return' in text or 'base' in text:
            return dict(unit='空中单位', stage='returning', label='空中单位返回加油')
        if 'refuel' in text:
            label = '空中单位加油中' if re.search(r'currently refuel|(?:is|are) refuel', text) else '空中单位前往加油'
            return dict(unit='空中单位', stage='refueling', label=label)
        return dict(unit='空中单位', stage='unavailable', label='空中单位燃油不足')

    units = {DISPATCH_UNITS[r] for r in native if r in DISPATCH_UNITS}
    if len(units) != 1:
        return None
    unit = next(iter(units))
    # Remove location parameters before looking for an explicit spoken unit name.
    for parameter in confirmed.get('parameters', []):
        if parameter.get('slot_name') in ('area', 'in area', 'at location', 'street'):
            text = text.replace(parameter.get('value_en', '').lower(), '<place>')
    if re.search(r'\bswat\b', text):
        unit = '特警'
    elif re.search(r'\bnoose\b', text):
        unit = '国安局'
    stage = _stage(text)
    label = unit+'支援通报' if stage == 'reported' else ''
    if stage == 'requested' and unit == '增援':
        label = '已请求增援'
    result = dict(unit=unit, stage=stage)
    if label:
        result['label'] = label
    return result
