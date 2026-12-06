"""Stage the reviewed PS5 and Moonlight sources without changing their pins."""
import argparse
import importlib.util
import json
import os
from pathlib import Path
import subprocess

ROOT = Path(__file__).resolve().parents[2]


def run(*args):
    subprocess.run(args, check=True, timeout=300)


def checkout(url, pin, path):
    run('git', 'init', '-q', str(path))
    run('git', '-C', str(path), 'remote', 'add', 'origin', url)
    run('git', '-C', str(path), 'fetch', '-q', '--depth', '1', 'origin', pin)
    run('git', '-C', str(path), 'checkout', '-q', '--detach', 'FETCH_HEAD')
    run('git', '-C', str(path), 'submodule', 'update', '--init', '--recursive', '--depth', '1')
    assert subprocess.check_output(['git', '-C', str(path), 'rev-parse', 'HEAD'], text=True).strip() == pin


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('work', type=Path)
    args = parser.parse_args()
    # Exact source verification requires LF on Windows, including submodules.
    os.environ.update(GIT_CONFIG_COUNT='2', GIT_CONFIG_KEY_0='core.autocrlf',
                      GIT_CONFIG_VALUE_0='false', GIT_CONFIG_KEY_1='core.eol', GIT_CONFIG_VALUE_1='lf')
    work = args.work.resolve()
    work.mkdir(parents=True, exist_ok=True)
    rp = json.loads((ROOT / 'scripts/remoteplay/dependency-lock.json').read_text(encoding='utf-8'))
    ml = json.loads((ROOT / 'scripts/moonlight/dependency-lock.json').read_text(encoding='utf-8'))['moonlight_common_c']
    clean, stage, moon = (work / n for n in ('chiaki-clean', 'chiaki-stage', 'moonlight'))
    checkout(rp['chiaki_repository'], rp['chiaki_commit'], clean)
    run('git', '-C', str(clean), 'worktree', 'add', '--detach', str(stage), rp['chiaki_commit'])
    run('git', '-C', str(stage), 'submodule', 'update', '--init', '--recursive', '--depth', '1')
    verifier = ROOT / 'scripts/remoteplay/verify-chiaki-stage.py'
    spec = importlib.util.spec_from_file_location('chiaki_verifier', verifier)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    for patch in module.PATCHES:
        run('git', '-C', str(stage), 'apply', str(verifier.parent / 'patches' / patch))
    run('python', str(ROOT / 'scripts/remoteplay/verify-chiaki-stage.py'),
        '--stage', str(stage), '--clean', str(clean))
    checkout(ml['repository'], ml['commit'], moon)
    run('python', str(ROOT / 'scripts/moonlight/verify-moonlight-stage.py'),
        '--source', str(moon), '--lock', str(ROOT / 'scripts/moonlight/dependency-lock.json'))


if __name__ == '__main__':
    main()
