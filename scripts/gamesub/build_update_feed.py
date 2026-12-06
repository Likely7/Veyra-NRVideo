# SPDX-License-Identifier: GPL-3.0-only
"""Create the Veyra GameSub update feed and the two host-compatible ZIPs."""
import argparse
import base64
import hashlib
import json
from pathlib import Path
import subprocess
from zipfile import ZIP_DEFLATED, ZipFile

def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--222', required=True, type=Path, dest='v222')
    p.add_argument('--224', required=True, type=Path, dest='v224')
    p.add_argument('--output', required=True, type=Path)
    p.add_argument('--key', required=True, type=Path)
    p.add_argument('--sequence', type=int, required=True)
    p.add_argument('--plugin', type=int, required=True)
    p.add_argument('--database', type=Path, help='Optional signed database announcement JSON (no bundled data)')
    a = p.parse_args()
    a.output.mkdir(parents=True, exist_ok=True)
    plugins = {}
    for host, root in (('2.2.2', a.v222), ('2.2.4', a.v224)):
        path = a.output / f'GameSub-plugin-{host}-{a.plugin}.zip'
        with ZipFile(path, 'x', ZIP_DEFLATED, compresslevel=9) as package:
            for name in ('Hud.qml','VideoOverlayLayer.qml','GameSubCaption.qml',
                         'PoliceChannelOverlay.qml','RadioLyricsOverlay.qml'):
                package.write(root / 'qml/Veyra/overlay' / name, f'GameSub/ui/{name}')
            package.write(root/'LICENSE', 'GameSub/ui/LICENSE')
            package.write(root/'scripts/gamesub/HUD.md', 'GameSub/ui/README.md')
            app = root/'scripts/gamesub/python/gamesub'
            for file in sorted(app.rglob('*')):
                if (file.is_file() and not file.is_symlink() and '__pycache__' not in file.parts
                        and file.name not in {'update_manager.py','gui.py'}
                        and (file.suffix == '.py' or file.name == 'LICENSE-audfprint')):
                    package.write(file, 'GameSub/app/gamesub/' + file.relative_to(app).as_posix())
        plugins[host] = {'abi': 1, 'revision': a.plugin, 'asset': path.name,
                         'bytes': path.stat().st_size, 'sha256': hashlib.sha256(path.read_bytes()).hexdigest()}
    payload = json.dumps({'schema': 1, 'product': 'Veyra-GameSub', 'sequence': a.sequence,
                          'plugins': plugins, 'database': json.loads(a.database.read_text()) if a.database else None},
                         ensure_ascii=False, separators=(',', ':')).encode('utf-8')
    # Use a regular file: Ed25519 pkeyutl requires a seekable input for a one-shot operation.
    import tempfile
    with tempfile.TemporaryDirectory() as temp:
        message = Path(temp) / 'payload.json'
        message.write_bytes(payload)
        signature = subprocess.check_output(['openssl','pkeyutl','-sign','-rawin',
                                             '-inkey', str(a.key), '-in', str(message)])
    (a.output/'manifest.json').write_text(json.dumps({'payload': base64.b64encode(payload).decode('ascii'),
                    'signature': base64.b64encode(signature).decode('ascii')}) + '\n', encoding='ascii')
    print(plugins)

if __name__ == '__main__':
    main()
