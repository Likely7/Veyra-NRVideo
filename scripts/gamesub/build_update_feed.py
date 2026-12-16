# SPDX-License-Identifier: GPL-3.0-only
"""Create the signed LocalizationPlus component feed and its host-specific ZIPs."""
import argparse
import base64
import json
from pathlib import Path
import subprocess
import sys
from zipfile import ZIP_DEFLATED, ZipFile
from package_hud import hud_runtime_files

sys.path.insert(0, str(Path(__file__).resolve().parent/'python'))
from gamesub.recognition_offers import recognition_entries
from gamesub.update_manager import HOST_VERSION, MAX_EXPANDED, MAX_FILES, MAX_MANIFEST, MAX_ZIP, allowed, digest, version


def build_plugin(root, path, revision):
    files = {f'ui/{name}': file for name, file in hud_runtime_files(root).items()}
    app = root / 'scripts' / 'gamesub' / 'python' / 'gamesub'
    for file in sorted(app.rglob('*')):
        if (file.is_file() and '__pycache__' not in file.parts
                and file.name not in {'update_manager.py', 'gui.py'}
                and (file.suffix == '.py' or file.name == 'LICENSE-audfprint')):
            files[f'app/gamesub/{file.relative_to(app).as_posix()}'] = file
    if 'app/gamesub/__init__.py' not in files:
        raise ValueError(f'Missing GameSub backend in {root}')
    for name, file in files.items():
        if not allowed(name) or not file.is_file() or file.is_symlink():
            raise ValueError(f'Invalid component input: {name} ({file})')
    if len(files) > MAX_FILES or sum(file.stat().st_size for file in files.values()) > MAX_EXPANDED:
        raise ValueError('Expanded component exceeds the player package limits')
    with ZipFile(path, 'x', ZIP_DEFLATED, compresslevel=6) as package:
        for name, file in files.items():
            package.write(file, f'GameSub/{name}')
    size = path.stat().st_size
    if size > MAX_ZIP:
        path.unlink()
        raise ValueError('Component ZIP exceeds the player download limit')
    return {'abi': 1, 'revision': revision, 'asset': path.name, 'bytes': size, 'sha256': digest(path)}


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--target', nargs=2, action='append', required=True, metavar=('HOST', 'SOURCE'),
                   help='Exact host release version and matching source checkout; repeat for multiple hosts')
    p.add_argument('--output', required=True, type=Path)
    p.add_argument('--key', required=True, type=Path)
    p.add_argument('--sequence', type=int, required=True)
    p.add_argument('--plugin', type=int, required=True)
    p.add_argument('--database', type=Path, help='Optional database announcement JSON with resource delta descriptors')
    a = p.parse_args()
    targets = dict(a.target)
    if len(targets) != len(a.target) or not all(HOST_VERSION.fullmatch(host) for host in targets):
        p.error('Each target must use a unique numeric host release version')
    if not version(a.plugin) or not version(a.sequence):
        p.error('Plugin revision and sequence must be positive version numbers')
    database = json.loads(a.database.read_text(encoding='utf-8')) if a.database else None
    if database and ('resource_deltas' in database or 'resource_update_api' in database):
        try:
            recognition_entries(database)
            if not version(database.get('generation')):
                raise ValueError('Recognition announcement requires a positive generation')
        except ValueError as exc:
            p.error(str(exc))
    a.output.mkdir(parents=True, exist_ok=True)
    plugins = {
        host: build_plugin(Path(root), a.output / f'GameSub-plugin-{host}-{a.plugin}.zip', a.plugin)
        for host, root in targets.items()
    }
    payload = json.dumps({'schema': 1, 'product': 'Veyra-GameSub', 'sequence': a.sequence,
                          'plugins': plugins, 'database': database},
                         ensure_ascii=False, separators=(',', ':')).encode('utf-8')
    # Use a regular file: Ed25519 pkeyutl requires a seekable input for a one-shot operation.
    import tempfile
    with tempfile.TemporaryDirectory() as temp:
        message = Path(temp) / 'payload.json'
        message.write_bytes(payload)
        signature = subprocess.check_output(['openssl','pkeyutl','-sign','-rawin',
                                             '-inkey', str(a.key), '-in', str(message)])
    envelope = (json.dumps({'payload': base64.b64encode(payload).decode('ascii'),
                            'signature': base64.b64encode(signature).decode('ascii')}) + '\n').encode('ascii')
    if len(envelope) > MAX_MANIFEST:
        p.error('Signed announcement exceeds the player manifest limit')
    (a.output/'manifest.json').write_bytes(envelope)
    print(plugins)

if __name__ == '__main__':
    main()
