"""Launcher layout end-to-end checks (2.2.3 stabilisation P2) with a fake player.

usage: py -3.11 -X utf8 -I run_layout_e2e.py <launcher.exe> <fake_player.exe> <work-dir> <label>
Builds private portable roots for each scenario, runs the launcher (copied in as Veyra.exe),
and reports which directory ran, the version record afterwards and the layout. Exit 1 when
any scenario's outcome differs from the expectation for the fixed launcher.
"""
import json
import shutil
import subprocess
import sys
import time
from pathlib import Path

LAUNCHER, PLAYER, WORK, LABEL = Path(sys.argv[1]), Path(sys.argv[2]), Path(sys.argv[3]), sys.argv[4]
MARKER = 'VEYRA_PORTABLE_V1\nNVIDIA\n'


def make_dir(root, rel, tag, code=0):
    d = root / rel
    d.mkdir(parents=True, exist_ok=True)
    shutil.copy2(PLAYER, d / 'veyra_qml_ui.exe')
    (d / 'version-tag.txt').write_text(tag, encoding='utf-8')
    if code:
        (d / 'exit-code.txt').write_text(str(code), encoding='utf-8')


def make_root(name, state, dirs, updates=False):
    root = WORK / LABEL / name
    if root.exists():
        shutil.rmtree(root)
    root.mkdir(parents=True)
    (root / 'portable-package.txt').write_bytes(MARKER.encode())
    (root / 'current-version.txt').write_bytes(state.encode())
    shutil.copy2(LAUNCHER, root / 'Veyra.exe')
    for rel, tag, code in dirs:
        make_dir(root, rel, tag, code)
    if updates:
        (root / '.veyra-update').mkdir()
    return root


def run(root, args=()):
    start = time.time()
    try:
        p = subprocess.run([str(root / 'Veyra.exe'), *args], cwd=str(root), timeout=60)
        code = p.returncode
    except subprocess.TimeoutExpired:
        code = 'TIMEOUT (a message box is probably open)'
    runs = (root / 'player-runs.txt').read_text(encoding='utf-8').splitlines() if (root / 'player-runs.txt').exists() else []
    state = (root / 'current-version.txt').read_bytes().decode()
    layout = sorted(str(p.relative_to(root)).replace('\\', '/') for p in root.rglob('version-tag.txt'))
    tags = {str(p.parent.relative_to(root)).replace('\\', '/'): p.read_text(encoding='utf-8') for p in root.rglob('version-tag.txt')}
    result = (root / '.veyra-update' / 'result.txt').read_text(encoding='utf-8').strip() if (root / '.veyra-update' / 'result.txt').exists() else ''
    return {'exit': code, 'seconds': round(time.time() - start, 2), 'ran': [r.split('|')[0] for r in runs],
            'state': state, 'dirs': tags, 'result': result}


SCENARIOS = [
    # name, state, dirs, args, updates?, expected ran, expected state
    ('v1-versioned', '2.2.3\n\n', [('versions/2.2.3', '2.2.3', 0)], (), False, ['2.2.3'], '2.2.3\n\n'),
    ('v2-stable-app', '2.2.4\n2.2.3\n', [('app', '2.2.4', 0), ('rollback', '2.2.3', 0)], (), False, ['2.2.4'], '2.2.4\n2.2.3\n'),
    ('c1-record-new-app-old', '2.2.4-0123456789ab\n2.2.3\n',
     [('app', '2.2.3', 0), ('versions/2.2.4-0123456789ab', '2.2.4', 0)], (), False, ['2.2.4'], '2.2.4-0123456789ab\n2.2.3\n'),
    ('v2-auto-rollback', '2.2.4\n2.2.3\n', [('app', '2.2.4', 1), ('rollback', '2.2.3', 0)], (), True, ['2.2.4', '2.2.3'], '2.2.3\n\n'),
    ('v2-manual-rollback', '2.2.4\n2.2.3\n', [('app', '2.2.4', 0), ('rollback', '2.2.3', 0)], ('--rollback',), True, ['2.2.3'], '2.2.3\n\n'),
    ('v1-auto-rollback', '2.2.4-0123456789ab\n2.2.3\n',
     [('versions/2.2.4-0123456789ab', '2.2.4', 1), ('versions/2.2.3', '2.2.3', 0)], (), True, ['2.2.4', '2.2.3'], '2.2.3\n\n'),
]


def main():
    out, bad = [], 0
    for name, state, dirs, args, updates, want_ran, want_state in SCENARIOS:
        root = make_root(name, state, dirs, updates)
        r = run(root, args)
        ok = r['ran'] == want_ran and r['state'] == want_state
        bad += not ok
        r.update({'scenario': name, 'expectRan': want_ran, 'expectState': want_state, 'pass': ok})
        out.append(r)
        print(f"{'PASS' if ok else 'FAIL'} {name}: ran={r['ran']} state={r['state']!r} result={r['result']!r} exit={r['exit']} dirs={r['dirs']}")
    (WORK / LABEL / 'results.json').write_text(json.dumps(out, ensure_ascii=False, indent=1), encoding='utf-8')
    sys.exit(1 if bad else 0)


if __name__ == '__main__':
    main()
