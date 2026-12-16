# SPDX-License-Identifier: GPL-3.0-only
"""Independent GameSub update bootstrap. Uses only the bundled Python standard library."""
from base64 import b64decode
from concurrent.futures import ThreadPoolExecutor
import argparse
import ctypes as c
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import stat
import sys
from tempfile import TemporaryDirectory
from urllib.error import URLError
from urllib.parse import urlsplit
from urllib.request import HTTPRedirectHandler, Request, build_opener
from zipfile import BadZipFile, ZipFile

PUBLIC_KEY = bytes.fromhex('ec749b906d2d9cd657e3227dac28a422d10e891a3f4b6d1662c9dc324138889e')
SOURCES = (
    'https://raw.githubusercontent.com/liusihang/Veyra-LocalizationPlus/gamesub-updates/',
    'https://cdn.jsdelivr.net/gh/liusihang/Veyra-LocalizationPlus@gamesub-updates/',
    'https://gh-proxy.com/https://raw.githubusercontent.com/liusihang/Veyra-LocalizationPlus/gamesub-updates/',
)
HUD_FILES = {'Hud.qml', 'VideoOverlayLayer.qml', 'GameSubCaption.qml', 'PoliceChannelOverlay.qml',
             'RadioLyricsOverlay.qml', 'MissionLyric.qml', 'HudLanguage.js', 'LICENSE', 'README.md'}
MAX_MANIFEST = 65536
MAX_ZIP = 96 * 1024 * 1024
MAX_EXPANDED = 128 * 1024 * 1024
MAX_FILES = 300
BASE_REVISION = 1
LICENSE_FILES = {'LICENSE-audfprint'}
HEX = re.compile(r'[0-9a-f]{64}\Z')
SAFE_NAME = re.compile(r'[a-zA-Z0-9_-]+(?:\.[a-zA-Z0-9_-]+)*\Z')
HOST_VERSION = re.compile(r'[0-9]{1,4}(?:\.[0-9]{1,4}){2,3}\Z')
DEVICES = {'con','prn','aux','nul',*(f'{prefix}{n}' for prefix in ('com','lpt') for n in range(10))}
RECOVERABLE = (OSError, ValueError, BadZipFile, URLError, RuntimeError)

def path_in(root, *parts):
    path = root
    for index, name in enumerate(('', *parts)):
        if name:
            path = path / name
        try:
            attrs = path.lstat()
        except FileNotFoundError:
            continue
        directory = index < len(parts)
        if (attrs.st_file_attributes & stat.FILE_ATTRIBUTE_REPARSE_POINT
                if hasattr(attrs, 'st_file_attributes') else stat.S_ISLNK(attrs.st_mode)):
            raise ValueError('Unexpected linked GameSub path')
        if not (stat.S_ISDIR(attrs.st_mode) if directory else
                stat.S_ISDIR(attrs.st_mode) or stat.S_ISREG(attrs.st_mode)):
            raise ValueError('Unexpected GameSub path type')
    return path

def json_file(path):
    with path.open('rb') as stream:
        data = stream.read(MAX_MANIFEST + 1)
    if len(data) > MAX_MANIFEST:
        raise ValueError('GameSub JSON too large')
    return json.loads(data)

def write_json(path, payload):
    path.parent.mkdir(exist_ok=True, parents=True)
    temp = path.with_suffix(path.suffix + '.tmp')
    if temp.is_symlink():
        raise ValueError('Unexpected linked metadata')
    temp.write_text(json.dumps(payload, ensure_ascii=False), encoding='utf-8')
    os.replace(temp, path)

def version(value):
    return value if type(value) is int and 0 < value < 2**53 else 0

def installed(root):
    try:
        return version(json_file(path_in(root, 'update-version.json')).get('plugin')) or BASE_REVISION
    except FileNotFoundError:
        return BASE_REVISION

def host(root):
    try:
        target = json_file(path_in(root, 'update-version.json')).get('host')
    except FileNotFoundError:
        # An overlay preserves update-version.json; older installs lack it.
        state = path_in(root.parent, 'current-version.txt')
        with state.open('rb') as stream:
            target = stream.readline(64).decode('ascii').strip()
    if not isinstance(target, str) or not HOST_VERSION.fullmatch(target):
        raise ValueError('Unsupported Veyra host')
    return target

def safe_url(url):
    if type(url) is not str or len(url) > 1024:
        raise ValueError('Invalid update address')
    parsed = urlsplit(url)
    if parsed.scheme != 'https' or not parsed.hostname or parsed.username or parsed.password or parsed.fragment:
        raise ValueError('Update addresses must use HTTPS')
    return url

class HttpsOnly(HTTPRedirectHandler):
    def redirect_request(self, req, fp, code, msg, headers, newurl):
        return super().redirect_request(req, fp, code, msg, headers, safe_url(newurl))

def get(url):
    return build_opener(HttpsOnly).open(
        Request(safe_url(url), headers={'User-Agent': 'Veyra-GameSub-Update/1'}), timeout=7)

def sources(root):
    path = path_in(root, 'update-sources.json')
    if not path.exists():
        return SOURCES
    config = json_file(path)
    if config.get('enabled') is False:
        return ()
    bases = config.get('sources')
    if not isinstance(bases, list) or not 1 <= len(bases) <= 8:
        raise ValueError('Expected between one and eight update sources')
    urls = []
    for base in bases:
        if urlsplit(safe_url(base)).query:
            raise ValueError('An update source must be an HTTPS directory URL')
        urls.append(base.rstrip('/') + '/')
    return tuple(dict.fromkeys(urls))

def verify(data, signature, public=PUBLIC_KEY, crypto=None):
    if len(public) != 32 or len(signature) != 64:
        return False
    # The official CPython 3.12 embeddable distribution already includes OpenSSL 3.
    dll = c.CDLL(str(crypto or Path(sys.executable).parent / 'libcrypto-3.dll'))
    def api(name, result, *args):
        function = getattr(dll, name)
        function.restype, function.argtypes = result, args
        return function
    ptr, string, size, integer = c.c_void_p, c.c_char_p, c.c_size_t, c.c_int
    new_key = api('EVP_PKEY_new_raw_public_key_ex', ptr, ptr, string, string, string, size)
    free_key = api('EVP_PKEY_free', None, ptr)
    new_ctx = api('EVP_MD_CTX_new', ptr)
    free_ctx = api('EVP_MD_CTX_free', None, ptr)
    init = api('EVP_DigestVerifyInit', integer, ptr, ptr, ptr, ptr, ptr)
    finish = api('EVP_DigestVerify', integer, ptr, string, size, string, size)
    key, ctx = new_key(None, b'ED25519', None, public, len(public)), new_ctx()
    try:
        return bool(key and ctx and init(ctx, None, None, None, key) == 1
                    and finish(ctx, signature, len(signature), data, len(data)) == 1)
    finally:
        free_ctx(ctx)
        free_key(key)

def read_offer(raw, target):
    if len(raw) > MAX_MANIFEST:
        raise ValueError('Update manifest too large')
    envelope = json.loads(raw)
    payload = b64decode(envelope['payload'], validate=True)
    if not verify(payload, b64decode(envelope['signature'], validate=True)):
        raise ValueError('Invalid update signature')
    offer = json.loads(payload)
    if offer.get('schema') != 1 or offer.get('product') != 'Veyra-GameSub' or not version(offer.get('sequence')):
        raise ValueError('Unexpected update channel')
    plugins = offer.get('plugins')
    if not isinstance(plugins, dict):
        raise ValueError('Incompatible GameSub plugin update')
    plugin = plugins.get(target)
    if plugin is not None:
        rev = version(plugin.get('revision'))
        if (not rev or plugin.get('abi') != 1 or plugin.get('asset') != f'GameSub-plugin-{target}-{rev}.zip'
                or not HEX.fullmatch(plugin['sha256'])
                or type(plugin['bytes']) is not int or not 0 < plugin['bytes'] <= MAX_ZIP):
            raise ValueError('Incompatible GameSub plugin update')
    return offer

def local_revisions(root):
    for parts in [('resources.json',), ('.distribution', 'resources.json')]:
        try:
            doc = json_file(path_in(root, *parts))
        except FileNotFoundError:
            continue
        return {r['id']: r['revision'] for r in doc.get('resources', []) if r.get('id') and r.get('revision')}
    return {}

def database_notice(root, data):
    if not isinstance(data, dict) or not version(data.get('generation')):
        return {}
    current = local_revisions(root)
    if not current or current == data.get('revisions'):
        return {}
    # Existing full-library notices use the complete release snapshot. A
    # signed delta additionally identifies an independently upgradable bank.
    available = []
    if data.get('resource_deltas'):
        try:
            from gamesub.recognition_offers import recognition_entries
            _, deltas = recognition_entries(data)
            available = sorted({a['resource'] for a in deltas if current.get(a['resource']) == a['base']})
        except (ImportError, ValueError, TypeError):
            pass  # Older runtimes/announcement schemas still get legacy notices.
    if not available and current not in (data.get('supersedes') or []):
        return {}
    message = {'version': str(data['generation']), 'notes': str(data.get('notes', ''))[:400]}
    if available:
        message['resources'] = available
    if data.get('url'):
        message['url'] = safe_url(data['url'])
    return message

def check(root, cache):
    bases = sources(root)
    if not bases:
        return {'status': 'disabled'}
    target = host(root)
    def fetch(base):
        try:
            with get(base + 'manifest.json') as stream:
                raw = stream.read(MAX_MANIFEST + 1)
            o = read_offer(raw, target)
            return o['sequence'], raw, o
        except (*RECOVERABLE, KeyError, TypeError):
            return None
    with ThreadPoolExecutor(max_workers=len(bases)) as pool:
        offers = [o for o in pool.map(fetch, bases) if o is not None]
    if not offers:
        raise ValueError('No valid update manifest')
    _, raw, offer = max(offers, key=lambda o: o[0])
    write_json(cache / 'offer.json', json.loads(raw))
    p = offer.get('plugins', {}).get(target)
    pending = path_in(cache, 'pending.json').is_file()
    data = database_notice(root, offer.get('database'))
    return {'status': 'ok', 'installed': installed(root), 'pending': pending,
            'plugin': p['revision'] if p and p['revision'] > installed(root) and not pending else 0,
            'database': data}

def allowed(path):
    parts = path.split('/')
    if any(not SAFE_NAME.fullmatch(x) or x.split('.')[0].lower() in DEVICES for x in parts):
        return False
    if len(parts) == 3 and parts[0] == 'ui':
        _, directory, name = parts
        if directory == 'fonts':
            return (name.endswith(('.ttf', '.otf', '.ttc')) or name == 'README.md'
                    or (name.startswith('OFL-') and name.endswith('.txt')))
        if directory == 'icons':
            return name.endswith('.svg') or name == 'README.md'
    return (len(parts) == 2 and parts[0] == 'ui' and parts[1] in HUD_FILES
            or len(parts) >= 3 and parts[:2] == ['app', 'gamesub']
            and parts[-1] != 'update_manager.py'
            and (parts[-1].endswith('.py') or parts[-1] in LICENSE_FILES))

def extract(archive, dest):
    rows, seen, total = [], set(), 0
    with ZipFile(archive) as package:
        for info in package.infolist():
            name = info.filename.removeprefix('GameSub/')
            total += info.file_size
            if (not info.filename.startswith('GameSub/') or not allowed(name)
                    or name.casefold() in seen or stat.S_ISLNK(info.external_attr >> 16)
                    or total > MAX_EXPANDED or len(rows) >= MAX_FILES):
                raise ValueError('Unexpected file in GameSub update')
            seen.add(name.casefold())
            target = path_in(dest, *name.split('/'))
            target.parent.mkdir(parents=True, exist_ok=True)
            with package.open(info) as source, target.open('xb') as out:
                shutil.copyfileobj(source, out)
            rows.append(name)
    if 'ui/Hud.qml' not in rows or 'app/gamesub/__init__.py' not in rows:
        raise ValueError('Missing GameSub entry points')
    return rows

def digest(path):
    with path.open('rb') as stream:
        return hashlib.file_digest(stream, 'sha256').hexdigest()

def stage(root, cache, selected):
    record = path_in(cache, 'offer.json').read_bytes()
    target = host(root)
    plugin = read_offer(record, target)['plugins'][target]
    if plugin['revision'] != selected or selected <= installed(root):
        raise ValueError('Check for updates again')
    if path_in(cache, 'pending.json').exists():
        raise ValueError('Another GameSub update is already staged')
    with TemporaryDirectory(dir=cache) as temp:
        archive = Path(temp) / 'package.zip'
        for base in sources(root):
            try:
                remaining = plugin['bytes']
                with get(base + plugin['asset']) as stream, archive.open('wb') as file:
                    for block in iter(lambda: stream.read(128 * 1024), b''):
                        remaining -= len(block)
                        if remaining < 0:
                            raise ValueError('Unexpected download size')
                        file.write(block)
                if remaining or digest(archive) != plugin['sha256']:
                    raise ValueError('GameSub update checksum differs')
                break
            except RECOVERABLE:
                continue
        else:
            raise ValueError('GameSub update download failed from every source')
        extract(archive, Path(temp) / 'checked')
        os.replace(archive, path_in(cache, 'package.zip'))
        write_json(path_in(cache, 'pending.json'), json.loads(record))
    return {'status': 'staged'}

def recover(root, cache):
    journal = path_in(cache, 'transaction.json')
    if not journal.exists():
        return False
    decision = json_file(journal)
    if installed(root) != decision['revision']:
        for name, existed in decision['files']:
            if not allowed(name):
                raise ValueError('Invalid GameSub recovery path')
            target = path_in(root, *name.split('/'))
            if existed:
                backup = path_in(cache, 'backup', *name.split('/'))
                temp = path_in(cache, 'restore.tmp')
                if not target.is_file() or digest(target) != digest(backup):
                    shutil.copyfile(backup, temp)
                    os.replace(temp, target)
            else:
                target.unlink(missing_ok=True)
    journal.unlink()
    shutil.rmtree(path_in(cache, 'backup'), ignore_errors=True)
    return True

def recover_interrupted(root, cache):
    if not path_in(cache, 'transaction.json').exists():
        return {'status': 'none'}
    # Discard this attempt before clearing the journal. A crash during recovery
    # must never cause the same partially applied package to be retried.
    for name in ('pending.json', 'package.zip'):
        path_in(cache, name).unlink(missing_ok=True)
    recover(root, cache)
    return {'status': 'recovered'}


def apply(root, cache):
    recovery = recover_interrupted(root, cache)
    if recovery['status'] == 'recovered':
        return recovery
    pending = path_in(cache, 'pending.json')
    if not pending.exists():
        return {'status': 'none'}
    try:
        target_host = host(root)
        plugin = read_offer(pending.read_bytes(), target_host)['plugins'][target_host]
        if plugin['revision'] <= installed(root):
            return {'status': 'none'}
        archive = path_in(cache, 'package.zip')
        if archive.stat().st_size != plugin['bytes'] or digest(archive) != plugin['sha256']:
            raise ValueError('Invalid staged GameSub archive')
        backup = path_in(cache, 'backup')
        if backup.exists():
            shutil.rmtree(backup)
        with TemporaryDirectory(dir=cache) as temp:
            staged = Path(temp)
            changes = []
            for name in extract(archive, staged):
                names = name.split('/')
                target = path_in(root, *names)
                exists = target.is_file()
                if target.exists() and not exists:
                    raise ValueError('Invalid GameSub file destination')
                if exists:
                    old = path_in(backup, *names)
                    old.parent.mkdir(parents=True, exist_ok=True)
                    shutil.copyfile(target, old)
                changes.append((name, exists))
            write_json(path_in(cache, 'transaction.json'), {'revision': plugin['revision'], 'files': changes})
            try:
                for name, _ in changes:
                    names = name.split('/')
                    target = path_in(root, *names)
                    target.parent.mkdir(parents=True, exist_ok=True)
                    os.replace(staged.joinpath(*names), target)
                write_json(path_in(root, 'update-version.json'), {'plugin': plugin['revision'], 'host': target_host})
            finally:
                recover(root, cache)
        return {'status': 'applied', 'installed': plugin['revision']}
    finally:
        if not path_in(cache, 'transaction.json').exists():
            pending.unlink(missing_ok=True)
            path_in(cache, 'package.zip').unlink(missing_ok=True)

def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('command', choices=('check','stage','apply','recover','config'))
    p.add_argument('root', type=Path)
    p.add_argument('revision', type=int, nargs='?')
    a = p.parse_args()
    try:
        root = a.root.absolute()
        if a.command == 'config':
            config = path_in(root, 'update-sources.json')
            if not config.exists():
                write_json(config, {'enabled': True, 'sources': SOURCES})
            answer = {'status': 'config'}
        else:
            cache = path_in(root, '.updates')
            cache.mkdir(exist_ok=True)
            answer = (stage(root, cache, a.revision) if a.command == 'stage'
                      else {'check': check, 'apply': apply, 'recover': recover_interrupted}[a.command](root, cache))
        print(json.dumps(answer, ensure_ascii=True), flush=True)
    except (*RECOVERABLE, KeyError, TypeError, AttributeError) as exc:
        print(json.dumps({'status': 'error', 'detail': str(exc)[:350]}, ensure_ascii=True), flush=True)
        return 1
    return 0

if __name__ == '__main__':
    raise SystemExit(main())
