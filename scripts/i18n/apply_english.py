"""Rewrite Simplified Chinese UI strings to English and drop language switching.

usage:
  python -B scripts/i18n/apply_english.py
  python -B scripts/i18n/apply_english.py --check

The English text comes from i18n/catalog.json (column "en") plus
scripts/i18n/hand_en.json. Run it again after a merge that brings Chinese
source back: strings that are already English are left alone, and the language
selector and catalog loader are removed only when they are present.

Strings compared with == / != stay in Chinese when they are also shown through
tr()/qsTr(). Those are stored ids (the default controller profile is one).
The label is translated; the saved id is not. Subtitle-language tokens
(简 / 繁 / 中) and the Douyin process name stay as the bytes the code matches.

--check writes nothing. It exits 1 when Chinese UI text still has no English
line, or when the language selector or the catalog loader is still wired up.
"""
import json
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import extract  # noqa: E402

ROOT = Path(__file__).resolve().parents[2]
HAN = extract.HAN
KEEP_HAN = {'简', '繁', '直播伴侣.exe'}
# Saved ids. The label is translated through qsTr/tr; the stored value stays.
PERSISTED = {'默认'}
# Model prompts, not interface text. The file says they are independent of UI language.
SKIP_FILES = {'include/veyra/ui/LiveTranslationPrompt.h'}
# Language names written in their own script, used as visible labels.
LABEL_NAMES = {
    '日本語': 'Japanese',
    '한국어': 'Korean',
    'Français': 'French',
    'Deutsch': 'German',
    'Español': 'Spanish',
    'Português (Brasil)': 'Portuguese (Brazil)',
    'Русский': 'Russian',
    'Türkçe': 'Turkish',
    'Italiano': 'Italian',
    'العربية': 'Arabic',
    'ไทย': 'Thai',
    'Tiếng Việt': 'Vietnamese',
}
WRAPPERS = ('QStringLiteral', 'QLatin1String', 'QLatin1StringView')
UI_LANGUAGE_CPP = r'''#include "veyra/ui/UiLanguage.h"

namespace veyra::ui::i18n {

QString resolve(const QString&) {
    return QStringLiteral("en");
}

bool apply(const QString&) {
    return true;
}

QString current() {
    return QStringLiteral("en");
}

QString text(const QString& source) {
    return source;
}

QString text(const std::wstring& source) {
    return QString::fromWCharArray(source.data(), int(source.size()));
}

} // namespace veyra::ui::i18n
'''
UI_LANGUAGE_H = r'''#pragma once
// CodyKoInABox Edition is English-only. qsTr() and tr() source strings are
// English, so the interface does not load i18n/catalog.json. The catalog stays
// in the tree as the map scripts/i18n/apply_english.py uses when Chinese source
// text shows up again.
#include <QString>
#include <string>

namespace veyra::ui::i18n {

// Ignored. This edition always runs in English.
QString resolve(const QString& preference);
// Does not install a translator. Returns true.
bool apply(const QString& code);
QString current();

// Status and error text used to be translated here. The source is English now.
QString text(const QString& source);
QString text(const std::wstring& source);

} // namespace veyra::ui::i18n
'''
UI_LANGUAGE_TEST = r'''// English-only interface. apply() does not load a catalog.
#include "veyra/ui/UiLanguage.h"

#include <QCoreApplication>
#include <cstdio>
#include <string>

namespace {
int failures = 0;
void expect(const QString& got, const QString& want, const char* what) {
    if (got == want) return;
    ++failures;
    std::printf("FAIL %s\n  got:  %s\n  want: %s\n", what, got.toUtf8().constData(), want.toUtf8().constData());
}
} // namespace

int main(int argc, char** argv) {
    QCoreApplication app(argc, argv);
    using namespace veyra::ui;
    expect(i18n::resolve(QStringLiteral("zh-CN")), QStringLiteral("en"), "preference ignored");
    expect(i18n::resolve(QStringLiteral("ja")), QStringLiteral("en"), "named language ignored");
    expect(i18n::resolve(QString()), QStringLiteral("en"), "empty preference");
    if (!i18n::apply(QStringLiteral("zh-TW"))) {
        std::printf("FAIL apply\n");
        return 1;
    }
    expect(i18n::current(), QStringLiteral("en"), "current stays English");
    expect(QCoreApplication::translate("Any", "Export finished"), QStringLiteral("Export finished"), "source text is English");
    expect(i18n::text(QStringLiteral("Export finished")), QStringLiteral("Export finished"), "text passthrough");
    expect(i18n::text(std::wstring(L"Capture card")), QStringLiteral("Capture card"), "wide passthrough");
    std::printf("ui i18n tests: %d failures\n", failures);
    return failures ? 1 : 0;
}
'''


def unescape(body):
    out, i = [], 0
    while i < len(body):
        c = body[i]
        if c == '\\' and i + 1 < len(body):
            nxt = body[i + 1]
            if nxt == 'u' and i + 5 < len(body):
                out.append(chr(int(body[i + 2:i + 6], 16)))
                i += 6
                continue
            out.append({'n': '\n', 'r': '\r', 't': '\t', '"': '"', "'": "'", '\\': '\\', '0': '\0'}.get(nxt, nxt))
            i += 2
            continue
        out.append(c)
        i += 1
    return ''.join(out)


def escape(value, quote):
    out = []
    for ch in value:
        if ch == '\\':
            out.append('\\\\')
        elif ch == quote:
            out.append('\\' + quote)
        elif ch == '\n':
            out.append('\\n')
        elif ch == '\r':
            out.append('\\r')
        elif ch == '\t':
            out.append('\\t')
        elif ord(ch) < 32:
            out.append('\\u%04x' % ord(ch))
        else:
            out.append(ch)
    return quote + ''.join(out) + quote


def scan_literals(text, qml, where=''):
    """Yield dicts for each string literal, then each adjacent run."""
    i, n = 0, len(text)
    tokens = []
    while i < n:
        if text.startswith('//', i):
            j = text.find('\n', i)
            i = n if j < 0 else j + 1
            continue
        if text.startswith('/*', i):
            j = text.find('*/', i + 2)
            i = n if j < 0 else j + 2
            continue
        if not qml and text[i] == "'":
            j = i + 1
            while j < n and text[j] != "'":
                j += 2 if text[j] == '\\' else 1
            i = min(n, j + 1)
            continue
        if text[i] in '"\'':
            quote = text[i]
            prefix_at = i
            prefix = ''
            if quote == '"':
                for name in ('u8R', 'uR', 'UR', 'LR', 'R', 'u8', 'u', 'U', 'L'):
                    if i >= len(name) and text[i - len(name):i] == name and (i == len(name) or not (text[i - len(name) - 1].isalnum() or text[i - len(name) - 1] == '_')):
                        # Raw strings are not UI text we rewrite.
                        if name.endswith('R') or name == 'R':
                            prefix = None
                        else:
                            prefix = name
                            prefix_at = i - len(name)
                        break
            if prefix is None:
                # R"delim( ... )delim"  — delim may be empty.
                d = i + 1
                while d < n and text[d] not in '(\n"':
                    d += 1
                if d >= n or text[d] != '(':
                    line = text[:i].count('\n') + 1
                    raise SystemExit(f'bad raw string in {where} line {line}')
                delim = text[i + 1:d]
                end_mark = ')' + delim + '"'
                end = text.find(end_mark, d + 1)
                if end < 0:
                    line = text[:i].count('\n') + 1
                    raise SystemExit(f'unclosed raw string in {where} line {line}')
                i = end + len(end_mark)
                continue
            j = i + 1
            while j < n and text[j] != quote:
                j += 2 if text[j] == '\\' else 1
            if j >= n:
                line = text[:i].count('\n') + 1
                raise SystemExit(f'unclosed string in {where} line {line} offset {i}')
            tokens.append({
                'start': prefix_at,
                'end': j + 1,
                'value': unescape(text[i + 1:j]),
                'prefix': prefix,
                'quote': quote,
            })
            i = j + 1
            continue
        i += 1
    runs = []
    run = []
    for tok in tokens:
        if run and text[run[-1]['end']:tok['start']].strip() == '':
            run.append(tok)
            continue
        if run:
            runs.append(run)
        run = [tok]
    if run:
        runs.append(run)
    merged = []
    for run in runs:
        merged.append({
            'start': run[0]['start'],
            'end': run[-1]['end'],
            'value': ''.join(tok['value'] for tok in run),
            'prefix': run[0]['prefix'],
            'quote': run[0]['quote'],
            'parts': len(run),
        })
    return merged


def skip_ws_back(text, i):
    while i > 0 and text[i - 1] in ' \t\r\n':
        i -= 1
    return i


def ident_before(text, paren):
    i = paren
    while i > 0 and (text[i - 1].isalnum() or text[i - 1] in '_:'):
        i -= 1
    return text[i:paren]


def call_of(text, start):
    """Return (name, argument_index) when this literal is a call argument."""
    i = start
    arg = 0
    guard = 0
    while guard < 8:
        guard += 1
        j = skip_ws_back(text, i)
        if j > 0 and text[j - 1] == ',':
            arg += 1
            i = j - 1
            # The previous argument of tr/qsTr/translate is itself a string.
            k = skip_ws_back(text, i)
            if k > 0 and text[k - 1] in '"\'':
                q = text[k - 1]
                p = k - 1
                while p > 0:
                    p -= 1
                    if text[p] == q:
                        slashes = 0
                        s = p - 1
                        while s >= 0 and text[s] == '\\':
                            slashes += 1
                            s -= 1
                        if slashes % 2 == 0:
                            break
                i = p
                # Drop a u8/L prefix so the next walk sees the paren.
                i = skip_ws_back(text, i)
                for name in ('u8', 'u', 'U', 'L'):
                    if i >= len(name) and text[i - len(name):i] == name:
                        i -= len(name)
                        break
            continue
        if j > 0 and text[j - 1] == '(':
            return ident_before(text, j - 1), arg
        return '', -1
    return '', -1


def is_source_arg(name, arg):
    leaf = name.split('::')[-1]
    if leaf in ('tr', 'qsTr') and arg == 0:
        return True
    if leaf == 'translate' and arg == 1:
        return True
    return False


def disambiguation(text, end):
    j = end
    while j < len(text) and text[j] in ' \t\r\n':
        j += 1
    if j >= len(text) or text[j] != ',':
        return ''
    j += 1
    while j < len(text) and text[j] in ' \t\r\n':
        j += 1
    if j >= len(text) or text[j] not in '"\'':
        return ''
    q = text[j]
    k = j + 1
    while k < len(text) and text[k] != q:
        k += 2 if text[k] == '\\' else 1
    return unescape(text[j + 1:k])


def is_key_like(text, start):
    j = skip_ws_back(text, start)
    if j > 0 and text[j - 1] == '(':
        name = ident_before(text, j - 1)
        if name in WRAPPERS:
            j = skip_ws_back(text, j - 1 - len(name))
    tail = text[max(0, j - 3):j]
    return tail.endswith('===') or tail.endswith('!==') or tail.endswith('==') or tail.endswith('!=')


def in_token_list(text, start):
    window = text[max(0, start - 160):start + 80]
    return any(mark in window for mark in ('L"zh"', 'L"chi"', 'L"chs"', 'L"en"', 'L"zho"'))


def label_before(text, start):
    j = skip_ws_back(text, start)
    return text[max(0, j - 6):j] == 'label:'


def source_files():
    files = []
    qml = ROOT / 'qml' / 'Veyra'
    files += list(qml.rglob('*.qml'))
    files += list(qml.rglob('*.js'))
    for folder in ('src', 'include', 'apps', 'tests'):
        for path in (ROOT / folder).rglob('*'):
            if path.suffix.lower() in {'.cpp', '.h', '.hpp', '.qml', '.js'} and 'third_party' not in path.parts:
                files.append(path)
    return sorted(set(files))


def load_maps():
    catalog = {}
    data = json.loads((ROOT / 'i18n' / 'catalog.json').read_text(encoding='utf-8'))
    for entry in data.get('entries', []):
        catalog[(entry['zh'], entry.get('ctx', ''))] = entry.get('en', '')
    overrides = {}
    for name in ('hand_en.json', 'extra_en.json'):
        path = ROOT / 'scripts' / 'i18n' / name
        if not path.exists():
            continue
        hand = json.loads(path.read_text(encoding='utf-8'))
        for entry in hand.get('overrides', []):
            overrides[(entry['zh'], entry.get('ctx', ''))] = entry['en']
    return catalog, overrides


def english_tail(value):
    """Bilingual 'Chinese\\nEnglish' messages already carry an English sentence."""
    if '\n' not in value:
        return ''
    lines = value.split('\n')
    start = len(lines)
    while start > 0:
        line = lines[start - 1]
        if line.strip() and HAN.search(line):
            break
        start -= 1
    if start == 0 or start == len(lines):
        return ''
    tail = '\n'.join(lines[start:])
    if not tail.strip() or HAN.search(tail) or not any(ch.isalpha() for ch in tail):
        return ''
    return tail


def lookup(catalog, overrides, zh, ctx):
    if (zh, ctx) in overrides:
        return overrides[(zh, ctx)]
    if ctx and (zh, '') in overrides and (zh, ctx) not in catalog:
        return overrides[(zh, '')]
    if (zh, ctx) in catalog and catalog[(zh, ctx)]:
        return catalog[(zh, ctx)]
    if ctx and (zh, '') in catalog and catalog[(zh, '')]:
        return catalog[(zh, '')]
    if (zh, '') in overrides:
        return overrides[(zh, '')]
    return ''


def usable(zh, ctx, en):
    if not en or HAN.search(en):
        return False
    return extract.placeholders(en) == extract.placeholders(zh)


def code_mask(text):
    mask = list(text)
    i, n = 0, len(text)
    while i < n:
        if text.startswith('//', i):
            j = text.find('\n', i)
            j = n if j < 0 else j
            for k in range(i, j):
                mask[k] = ' '
            i = j
            continue
        if text.startswith('/*', i):
            j = text.find('*/', i + 2)
            j = n if j < 0 else j + 2
            for k in range(i, min(j, n)):
                mask[k] = ' '
            i = j
            continue
        if text[i] in '"\'':
            q = text[i]
            mask[i] = ' '
            i += 1
            while i < n and text[i] != q:
                if text[i] == '\\' and i + 1 < n:
                    mask[i] = mask[i + 1] = ' '
                    i += 2
                    continue
                mask[i] = ' '
                i += 1
            if i < n:
                mask[i] = ' '
                i += 1
            continue
        i += 1
    return ''.join(mask)


def match_brace(mask, open_at):
    depth = 0
    for k in range(open_at, len(mask)):
        if mask[k] == '{':
            depth += 1
        elif mask[k] == '}':
            depth -= 1
            if depth == 0:
                return k + 1
    return None


def remove_language_row(text):
    needle = 'objectName: "set-language"'
    idx = text.find(needle)
    if idx < 0:
        return text, False
    mask = code_mask(text)
    best = None
    start = 0
    while True:
        at = text.find('VRow', start)
        if at < 0 or at > idx:
            break
        if at and (text[at - 1].isalnum() or text[at - 1] == '_'):
            start = at + 4
            continue
        j = at + 4
        while j < len(text) and text[j] in ' \t\r\n':
            j += 1
        if j >= len(text) or mask[j] != '{':
            start = at + 4
            continue
        end = match_brace(mask, j)
        if end and at <= idx < end and (best is None or end - at < best[1] - best[0]):
            best = (at, end)
        start = at + 4
    if not best:
        return text, False
    a, b = best
    while a > 0 and text[a - 1] in ' \t':
        a -= 1
    if a > 0 and text[a - 1] == '\n':
        a -= 1
    return text[:a] + text[b:], True


def english_gallery(text):
    if '"zh-CN"' not in text:
        return text
    found = None
    for line_block in text.split('"en":'):
        pass
    import re
    match = re.search(r'"en": \{[^}]*\}', text)
    files = re.search(r'var files = \[[^\]]*\]', text)
    if not match or not files:
        return text
    return (
        '.pragma library\n\n'
        + files.group(0) + '\n\n'
        + 'var translations = {\n    ' + match.group(0) + '\n}\n\n'
        + 'function words(locale) {\n'
        + '    // English-only edition. locale is unused.\n'
        + '    return translations.en\n'
        + '}\n'
    )


def insert_after_brace(text, key, insertion, marker):
    if marker in text or key not in text:
        return text
    idx = text.find(key)
    brace = text.rfind('{', 0, idx)
    end = match_brace(code_mask(text), brace)
    if end is None:
        return text
    return text[:end] + '\n' + insertion + text[end:]


def apply_branding(path, text):
    rel = path.relative_to(ROOT).as_posix()
    if rel == 'qml/Veyra/Main.qml':
        old = 'title: "Veyra " + veyra.version + " · CodyKoInABox experimental"'
        new = 'title: "Veyra - CodyKoInABox Edition (experimental) " + veyra.version'
        text = text.replace(old, new)
    if rel == 'qml/Veyra/HomePage.qml':
        text = insert_after_brace(text, 'id: classicTitle', '''            Text {
                objectName: "home-edition"
                Layout.alignment: Qt.AlignHCenter
                Layout.maximumWidth: 560
                visible: !root.introHold
                text: "Veyra - CodyKoInABox Edition (experimental)"
                color: Theme.t2
                font.family: Theme.fontUi
                font.pixelSize: Theme.fsBody
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.WordWrap
            }
''', 'objectName: "home-edition"')
    if rel == 'qml/Veyra/SettingsPage.qml' and 'objectName: "about-edition"' not in text:
        anchor = 'VH1 { text: "Veyra" }'
        at = text.find(anchor)
        if at >= 0:
            line = text.find('\n', at)
            text = text[:line] + '''
                            Text {
                                objectName: "about-edition"
                                text: "Veyra - CodyKoInABox Edition (experimental)"
                                color: Theme.t2
                                font.family: Theme.fontUi
                                font.pixelSize: Theme.fsBody
                                wrapMode: Text.WordWrap
                                Layout.fillWidth: true
                            }''' + text[line:]
    if rel == 'qml/Veyra/Theme.qml' and 'Qt.uiLanguage === "ja"' in text:
        text = text.replace(
            '''    readonly property string fontUi: Qt.uiLanguage === "ja" ? "Yu Gothic UI"
                                   : Qt.uiLanguage === "ko" ? "Malgun Gothic"
                                   : Qt.uiLanguage === "zh-TW" ? "Microsoft JhengHei UI" : "Noto Sans SC"''',
            '    readonly property string fontUi: "Noto Sans SC"')
    if rel == 'apps/veyra/ui/SourceTitle.h':
        for old, new in (
            ('L"Veyra — 本地实验版"', 'L"Veyra - CodyKoInABox Edition (experimental)"'),
            ('L"Veyra — 采集卡 · LIVE"', 'L"Veyra - CodyKoInABox Edition — Capture card · LIVE"'),
            ('L"Veyra — PS5 Remote Play"', 'L"Veyra - CodyKoInABox Edition — PS5 Remote Play"'),
            ('L"Veyra — 屏幕采集 · LIVE"', 'L"Veyra - CodyKoInABox Edition — Screen capture · LIVE"'),
            ('return L"Veyra — "', 'return L"Veyra - CodyKoInABox Edition — "'),
        ):
            text = text.replace(old, new)
    if rel == 'tests/unit/UiContractTests.cpp':
        for old, new in (
            ('L"Veyra — 采集卡 · LIVE"', 'L"Veyra - CodyKoInABox Edition — Capture card · LIVE"'),
            ('L"Veyra — PS5 Remote Play"', 'L"Veyra - CodyKoInABox Edition — PS5 Remote Play"'),
            ('L"Veyra — 本地实验版"', 'L"Veyra - CodyKoInABox Edition (experimental)"'),
            ('L"Veyra — clip.mp4"', 'L"Veyra - CodyKoInABox Edition — clip.mp4"'),
        ):
            text = text.replace(old, new)
    if rel == 'apps/veyra-qml/main.cpp':
        text = text.replace(
            'L"Veyra", flags)',
            'L"Veyra - CodyKoInABox Edition (experimental)", flags)')
    if rel == 'tests/vrr-profile/QuickTests.cpp' and 'VEYRA_TEST_UI_LANGUAGE' in text:
        text = text.replace(
            '''        const auto language = qEnvironmentVariable("VEYRA_TEST_UI_LANGUAGE", "zh-CN");
        if (!veyra::ui::i18n::apply(language)) qFatal("Could not load the test UI language");
        engine->setUiLanguage(language);''',
            '''        // English-only edition. The four language rows all render this source text.
        const auto language = QStringLiteral("en");
        if (!veyra::ui::i18n::apply(language)) qFatal("Could not set the English UI");
        engine->setUiLanguage(language);''')
    return text


def strip_catalog():
    path = ROOT / 'i18n' / 'catalog.json'
    data = json.loads(path.read_text(encoding='utf-8'))
    entries = []
    for entry in data.get('entries', []):
        item = {'zh': entry['zh']}
        if entry.get('ctx'):
            item['ctx'] = entry['ctx']
        if entry.get('src'):
            item['src'] = entry['src']
        item['en'] = entry.get('en', '')
        if entry.get('note'):
            item['note'] = entry['note']
        entries.append(item)
    text = json.dumps({'entries': entries}, ensure_ascii=False, indent=1) + '\n'
    if path.read_text(encoding='utf-8') != text:
        path.write_text(text, encoding='utf-8')
        return True
    return False


def write_if_different(path, text):
    path = ROOT / path
    if path.exists() and path.read_text(encoding='utf-8') == text:
        return False
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(text, encoding='utf-8')
    return True


def apply_replacements(text, repls):
    for start, end, rendered in sorted(repls, key=lambda item: item[0], reverse=True):
        text = text[:start] + rendered + text[end:]
    return text


def self_test():
    sample = 'tr("关闭", "off")'
    runs = scan_literals(sample, False)
    assert len(runs) == 2, runs
    name, arg = call_of(sample, runs[0]['start'])
    assert name == 'tr' and arg == 0, (name, arg)
    assert disambiguation(sample, runs[0]['end']) == 'off'
    wide = 'QCoreApplication::translate("Player", "播放")'
    runs = scan_literals(wide, False)
    assert [call_of(wide, run['start']) for run in runs] == [('QCoreApplication::translate', 0), ('QCoreApplication::translate', 1)]
    assert is_key_like('if (name === "默认")', scan_literals('if (name === "默认")', True)[0]['start'])
    assert is_key_like('if (profile_ == QStringLiteral("默认"))', scan_literals('if (profile_ == QStringLiteral("默认"))', False)[0]['start'])
    assert escape('a\nb"', '"') == '"a\\nb\\""'
    assert unescape('a\\nb\\"') == 'a\nb"'


def main():
    self_test()
    check = '--check' in sys.argv
    catalog, overrides = load_maps()
    files = source_files()
    changed = []
    missing = []
    kept_ids = set()
    uncatalogued = []
    for path in files:
        rel = path.relative_to(ROOT).as_posix()
        qml = path.suffix.lower() in {'.qml', '.js'}
        text = path.read_text(encoding='utf-8')
        runs = scan_literals(text, qml, rel)
        repls = []
        for run in runs:
            value = run['value']
            name, arg = call_of(text, run['start'])
            source_arg = is_source_arg(name, arg)
            ctx = disambiguation(text, run['end']) if source_arg else ''
            labelled = (not source_arg) and label_before(text, run['start']) and value in LABEL_NAMES
            if not HAN.search(value) and not labelled:
                continue
            if rel in SKIP_FILES and not source_arg:
                continue
            # Subtitle-language token lists sit next to L"zh" / L"en". Only the short
            # tokens are identifiers; a nearby error sentence is still UI text.
            if not source_arg and len(value) <= 2 and in_token_list(text, run['start']):
                continue
            if value in PERSISTED and not source_arg:
                kept_ids.add(value)
                continue
            if value in KEEP_HAN and not source_arg:
                continue
            en = LABEL_NAMES[value] if labelled else lookup(catalog, overrides, value, ctx)
            if not en and not source_arg:
                en = english_tail(value)
            known = bool(en) or (value, ctx) in catalog or (value, '') in catalog or labelled or source_arg
            if not known:
                uncatalogued.append((rel, value))
                continue
            if not usable(value, ctx, en):
                missing.append((rel, ctx, value, en))
                continue
            if en == value:
                continue
            repls.append((run['start'], run['end'], run['prefix'] + escape(en, run['quote'])))
        new = apply_replacements(text, repls)
        if path.suffix == '.js' and path.name == 'PortraitGallery.js':
            new = english_gallery(new)
        if path.name == 'SettingsPage.qml':
            new, _removed = remove_language_row(new)
        new = apply_branding(path, new)
        if new != text:
            changed.append(path.relative_to(ROOT).as_posix())
            if not check:
                path.write_text(new, encoding='utf-8')
    branding_only = [
        ROOT / 'tests' / 'unit' / 'UiContractTests.cpp',
        ROOT / 'tests' / 'vrr-profile' / 'QuickTests.cpp',
    ]
    for path in branding_only:
        text = path.read_text(encoding='utf-8')
        new = apply_branding(path, text)
        if new != text:
            changed.append(path.relative_to(ROOT).as_posix())
            if not check:
                path.write_text(new, encoding='utf-8')
    runtime = []
    if not check:
        if write_if_different('src/ui/UiLanguage.cpp', UI_LANGUAGE_CPP):
            runtime.append('src/ui/UiLanguage.cpp')
        if write_if_different('include/veyra/ui/UiLanguage.h', UI_LANGUAGE_H):
            runtime.append('include/veyra/ui/UiLanguage.h')
        if write_if_different('tests/unit/UiLanguageTests.cpp', UI_LANGUAGE_TEST):
            runtime.append('tests/unit/UiLanguageTests.cpp')
        if strip_catalog():
            runtime.append('i18n/catalog.json')
    else:
        ui = (ROOT / 'src' / 'ui' / 'UiLanguage.cpp').read_text(encoding='utf-8')
        if 'catalog.json' in ui or 'CatalogTranslator' in ui:
            missing.append(('src/ui/UiLanguage.cpp', '', 'catalog loader still present', ''))
        settings = (ROOT / 'qml' / 'Veyra' / 'SettingsPage.qml').read_text(encoding='utf-8')
        if 'objectName: "set-language"' in settings:
            missing.append(('qml/Veyra/SettingsPage.qml', '', 'language selector still present', ''))
    print(f'files={len(files)} changed={len(changed)} missing={len(missing)} kept_ids={len(kept_ids)} uncatalogued={len(uncatalogued)} runtime={runtime}')
    for item in missing[:40]:
        print('MISSING', item[0], repr(item[2])[:180])
    # Uncatalogued Chinese that is not a log line is reported; log lines are counted.
    visible = []
    logs = 0
    for rel, value in uncatalogued:
        if rel.startswith('src/') or rel.startswith('include/') or rel.startswith('apps/'):
            logs += 1
        visible.append((rel, value))
    print(f'uncatalogued_literals={len(visible)} (not rewritten)')
    for rel, value in visible[:25]:
        print('UNCATALOGUED', rel, repr(value)[:160])
    if missing:
        sys.exit(1)


if __name__ == '__main__':
    main()
