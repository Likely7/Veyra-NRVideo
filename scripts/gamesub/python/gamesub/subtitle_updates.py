"""Offline updater for independent GameSub subtitle resources (protocol 1)."""
from contextlib import closing, nullcontext
import gzip
import json
import os
from pathlib import Path
import re
import sqlite3
from tempfile import TemporaryDirectory
from urllib.request import build_opener

from .update_assets import (DIGEST, FILENAME, HttpsRedirects, copy_bounded, document, fetch,
                            integer, matches, need, secure_url)
from .update_workflow import assert_selection, install_guard, select_assets, selection

DEFAULT_INDEX = ('https://github.com/liusihang/GTAVI-LocalizationPlus-Translations'
                 '/releases/latest/download/index.json')
API = 1
MAX_INDEX = 8 * 1024**2
MAX_PATCH = 32 * 1024**2
MAX_DATABASE = 4 * 1024**3
SAFE_ID = re.compile(r'[A-Za-z0-9_-]+')
SAFE_LOCALE = re.compile(r'[A-Za-z]{2,3}(?:-[A-Za-z0-9]{2,8}){0,3}')
TIERS = ('approved', 'community')


def read_index(location, *, allow_legacy=False):
    if location.startswith('https://'):
        secure_url(location)
        with build_opener(HttpsRedirects()).open(location, timeout=30) as response:
            data = response.read(MAX_INDEX + 1)
        parent = None
    else:
        path = Path(location).resolve()
        with path.open('rb') as stream:
            data = stream.read(MAX_INDEX + 1)
        parent = path.parent
    need(len(data) <= MAX_INDEX, 'subtitle index is too large')
    root = document(data)
    if (allow_legacy and root.get('schema_version') == 1 and 'update_format' not in root
            and isinstance(root.get('packs'), list)):
        return root, parent
    need(root.get('schema_version') == 1 and root.get('update_format') == 1
         and integer(root.get('minimum_player_api')) and root['minimum_player_api'] <= API,
         'subtitle index requires a different updater API')
    need(isinstance(root.get('packs'), list), 'missing subtitle pack index')
    seen = set()
    for row in root['packs']:
        validate_row(row, online=parent is None)
        key = (row['locale'].lower(), row['resource_id'], row['tier'])
        need(key not in seen, 'duplicate subtitle update stream')
        seen.add(key)
    return root, parent


def validate_asset(asset, upper, *, online):
    need(isinstance(asset, dict) and matches(FILENAME, asset.get('filename'))
         and matches(DIGEST, asset.get('sha256')) and integer(asset.get('bytes'))
         and asset['bytes'] <= upper + 1024**2
         and integer(asset.get('uncompressed_bytes')) and asset['uncompressed_bytes'] <= upper
         and integer(asset.get('from_revision')) and integer(asset.get('to_revision'))
         and isinstance(asset.get('url'), str), 'malformed subtitle asset')
    if online or asset['url']:
        secure_url(asset['url'])
    return asset


def validate_row(row, *, online=False):
    need(isinstance(row, dict) and matches(SAFE_LOCALE, row.get('locale'))
         and matches(SAFE_ID, row.get('resource_id')) and row.get('tier') in TIERS
         and isinstance(row.get('audio_revision'), str) and bool(row['audio_revision'])
         and matches(DIGEST, row.get('structure_sha256')) and integer(row.get('resource_revision'))
         and isinstance(row.get('patches'), list), 'malformed subtitle update stream')
    tip = row['resource_revision']
    full = validate_asset(row.get('baseline'), MAX_DATABASE, online=online)
    need(full['to_revision'] == full['from_revision'] == tip, 'invalid baseline revision')
    edges = set()
    for item in row['patches']:
        patch = validate_asset(item, MAX_DATABASE, online=online)
        edge = patch['from_revision'], patch['to_revision']
        need(edge not in edges and edge[0] < edge[1] <= tip and integer(patch.get('changes')),
             'invalid patch revision range or count')
        edges.add(edge)


def plan(row, revision, *, force_full=False):
    patches = (patch for patch in row['patches'] if patch['uncompressed_bytes'] <= MAX_PATCH)
    return select_assets(revision, row['resource_revision'], patches, row['baseline'], force_full=force_full)


def open_db(path, mode):
    db = sqlite3.connect(path.resolve().as_uri() + f'?mode={mode}', uri=True, timeout=5)
    db.execute('PRAGMA trusted_schema=OFF')
    return db


def db_meta(db):
    return dict(db.execute('SELECT key,value FROM meta'))


def binding(row):
    return dict(resource_id=row['resource_id'], locale=row['locale'], pack_tier=row['tier'],
                audio_revision=row['audio_revision'], structure_sha256=row['structure_sha256'])


def compatible(meta, row):
    keys = binding(row)
    keys['language'] = keys.pop('locale')
    return meta.get('subtitle_db_format') == '1' and all(meta.get(key) == value for key, value in keys.items())


def current_revision(meta):
    value = meta.get('resource_revision')
    if isinstance(value, str) and re.fullmatch(r'[1-9][0-9]{0,18}', value) and integer(int(value)):
        return int(value)
    return None


def decode_patch(path, asset, row):
    with gzip.open(path, 'rb') as stream:
        data = stream.read(asset['uncompressed_bytes'] + 1)
    need(len(data) == asset['uncompressed_bytes'], 'wrong patch decompressed size')
    patch = document(data)
    expected = dict(binding(row), patch_format=1, from_revision=asset['from_revision'],
                    to_revision=asset['to_revision'])
    need(all(type(patch.get(key)) is type(value) and patch[key] == value for key, value in expected.items()),
         'patch targets a different resource or revision')
    need(isinstance(patch.get('changes'), list) and len(patch['changes']) == asset['changes'],
         'wrong patch operation count')
    return patch


def apply_chain(path, row, patches):
    with closing(open_db(path, 'rw')) as db, db:
        db.execute('BEGIN IMMEDIATE')
        meta = db_meta(db)
        need(compatible(meta, row), 'installed SQLite baseline is incompatible')
        revision = current_revision(meta)
        for patch in patches:
            need(revision == patch['from_revision'], 'patch does not start at installed revision')
            seen = set()
            for edit in patch['changes']:
                need(isinstance(edit, dict) and isinstance(edit.get('cue_id'), str)
                     and 0 < len(edit['cue_id']) <= 512 and integer(edit.get('source_rev')),
                     'invalid cue identity in patch')
                cue_id = edit['cue_id']
                need(cue_id not in seen, 'duplicate cue in patch')
                seen.add(cue_id)
                if edit.get('op') == 'set_translation':
                    value = edit.get('text')
                    need(isinstance(value, str) and value.strip() and '\x00' not in value, 'invalid translation')
                elif edit.get('op') == 'clear_translation':
                    need('text' not in edit, 'clear_translation cannot carry text')
                    value = ''
                else:
                    raise ValueError('unsupported patch operation')
                result = db.execute('UPDATE subtitle_cue SET zh=? WHERE cue_id=? AND source_rev=?',
                                    (value, cue_id, edit['source_rev']))
                need(result.rowcount == 1, f'cue identity or source revision does not match: {cue_id}')
            revision = patch['to_revision']
        need(revision == row['resource_revision'], 'patch chain did not reach advertised revision')
        updated = db.execute("UPDATE meta SET value=? WHERE key='resource_revision'", (str(revision),))
        need(updated.rowcount == 1, 'missing installed revision')


def install_baseline(path, row, parent, temp):
    asset = row['baseline']
    download = temp / 'baseline.gz'
    fetch(asset, parent, download)
    candidate = temp / 'baseline.sqlite'
    with gzip.open(download, 'rb') as source, candidate.open('wb') as output:
        copy_bounded(source, output, asset['uncompressed_bytes'])
        output.flush()
        os.fsync(output.fileno())
    with closing(open_db(candidate, 'ro')) as db:
        meta = db_meta(db)
        need(compatible(meta, row) and current_revision(meta) == row['resource_revision'],
             'baseline does not match its index')
        db.execute('SELECT audio_id,a,b,src,zh,speaker,cue_id,source_rev FROM subtitle_cue LIMIT 0')
        need(db.execute('PRAGMA quick_check(1)').fetchone() == ('ok',), 'baseline SQLite integrity check failed')
    # Never replace a live WAL database or detach its recovery journal.
    need(not any(path.with_name(path.name + suffix).exists()
                 for suffix in ('-wal', '-shm', '-journal')), 'close GameSub and recover the SQLite journal first')
    candidate.replace(path)


def resource_plan(target, row, *, force_full=False):
    installed = {}
    if target.is_file():
        try:
            with closing(open_db(target, 'ro')) as db:
                installed = db_meta(db)
        except sqlite3.Error:
            pass  # A verified baseline can repair an unreadable database.
    observed = current_revision(installed)
    same_stream = all(installed.get(k) == v for k, v in (
        ('resource_id', row['resource_id']), ('language', row['locale']), ('pack_tier', row['tier'])))
    if installed.get('pack_tier') in TIERS and installed['pack_tier'] != row['tier']:
        return {'mode': 'different-tier'}, []
    if same_stream and observed and observed > row['resource_revision']:
        return {'mode': 'newer', 'revision': observed}, []
    revision = observed if compatible(installed, row) else None
    chain = plan(row, revision, force_full=force_full)
    if not chain:
        return {'mode': 'current', 'revision': revision}, []
    tip = row['resource_revision']
    scope = ['subtitles', binding(row)]
    full = row['baseline']
    return {'mode': 'available', 'revision': tip, 'from_revision': revision,
            'method': 'baseline' if chain == [full] else 'patch',
            'bytes': sum(asset['bytes'] for asset in chain),
            'selection': selection(scope, revision, tip, chain, fallback=full)}, chain


def update_resource(root, row, parent, *, force_full=False, expected_selection=None):
    validate_row(row)
    root = Path(root).resolve()
    parent = Path(parent).resolve() if parent is not None else None
    target = root / 'languages' / row['locale'] / (row['resource_id'] + '.sqlite')
    need(target.resolve() == target.absolute(), 'subtitle installation must not traverse links')
    target.parent.mkdir(parents=True, exist_ok=True)
    lock = target.parent / '.subtitle-update-lock.sqlite'
    need(not lock.is_symlink(), 'invalid subtitle update lock path')
    with closing(sqlite3.connect(lock, timeout=2)) as guard, guard:
        guard.execute('BEGIN IMMEDIATE')
        decision, chain = resource_plan(target, row, force_full=force_full)
        assert_selection(expected_selection, decision.get('selection'))
        if decision['mode'] == 'different-tier':
            raise ValueError('installed tier differs; remove the old tier before switching')
        if not chain:
            return decision
        recovered = None
        with TemporaryDirectory(prefix='.subtitle-update-', dir=target.parent) as directory:
            temp = Path(directory)
            if chain != [row['baseline']]:
                try:
                    patches = []
                    for asset in chain:
                        download = temp / 'patch.gz'
                        fetch(asset, parent, download)
                        patches.append(decode_patch(download, asset, row))
                    apply_chain(target, row, patches)
                    return {'mode': 'patch', 'revision': row['resource_revision'],
                            'bytes': sum(asset['bytes'] for asset in chain), 'from_revision': decision['from_revision']}
                except (OSError, EOFError, ValueError, sqlite3.Error) as exc:
                    recovered = str(exc)
            install_baseline(target, row, parent, temp)
        return {'mode': 'baseline', 'revision': row['resource_revision'],
                'bytes': row['baseline']['bytes'], 'from_revision': decision['from_revision'],
                **({'recovered_from': recovered} if recovered else {})}


def audio_revisions(resources_path, locale):
    # Bind to the installed fingerprint database without importing the worker
    # or opening indexes, templates, or subtitle fallbacks during a check.
    manifest = Path(resources_path).resolve()
    data = document(manifest.read_bytes())
    need(data.get('version') == 1 and isinstance(data.get('resources'), list),
         'invalid recognition resource manifest')
    result = {}
    for row in data['resources']:
        if not isinstance(row, dict) or row.get('enabled', True) is not True:
            continue
        resource = row.get('id')
        database = row.get('database')
        if isinstance(database, dict):
            database = database.get(locale) or database.get('default')
        if not matches(SAFE_ID, resource) or not isinstance(database, str) or not database:
            continue
        try:
            with closing(open_db(manifest.parent / database, 'ro')) as db:
                meta = db_meta(db)
                if meta.get('resource_id') == resource and meta.get('audio_revision'):
                    result[resource] = meta['audio_revision']
        except (OSError, sqlite3.Error):
            # One absent bank must not block updates for the other resources.
            continue
    return result


def update(resources_path, install_root, locale, location, tier='approved', rid=None, *, force_full=False):
    index, parent = read_index(location)
    with install_guard(Path(resources_path).resolve().parent):
        resource_map = audio_revisions(resources_path, locale)
        results = {}
        for row in index['packs']:
            name = row['resource_id']
            if row['locale'].casefold() != locale.casefold() or row['tier'] != tier or (rid and name != rid):
                continue
            if resource_map.get(name) != row['audio_revision']:
                results[name] = {'mode': 'incompatible-audio'}
                continue
            results[name] = update_resource(Path(install_root).resolve(), row, parent, force_full=force_full)
        need(bool(results), 'no subtitle resource matches the requested locale and tier')
        return results


def published_languages(index):
    # The list advertises installation choices; resource checks still use only
    # the exact selected locale, never default display fallbacks.
    published = index.get('locales', {})
    result = {}
    for row in index['packs']:
        if row['tier'] != 'approved':
            continue
        locale = row['locale']
        label = published.get(locale) if isinstance(published, dict) else None
        if not isinstance(label, str) or not label.strip():
            label = row.get('native_name')
        result[locale] = label.strip() if isinstance(label, str) and label.strip() else locale
    return [{'id': locale, 'label': result[locale][:100]} for locale in sorted(result)]


def player_update(resources_path, install_root, locale, location, *, install=False, resource=None,
                  expected_selection=None, tier='approved', force_full=False):
    index, parent = read_index(location, allow_legacy=True)
    if 'update_format' not in index:
        return {'status': 'legacy'}
    locales = published_languages(index)
    rows = [row for row in index['packs'] if row['tier'] == tier
            and (resource is None or row['resource_id'] == resource)
            and row['locale'].casefold() == locale.casefold()]
    if not rows:
        return {'status': 'unpublished', 'locales': locales}
    guard = install_guard(Path(resources_path).resolve().parent) if install else nullcontext()
    with guard:
        bindings = audio_revisions(resources_path, locale)
        root = Path(install_root).resolve()
        results = {}
        for row in rows:
            name = row['resource_id']
            if name not in bindings:
                results[name] = {'mode': 'missing-audio'}
            elif bindings[name] != row['audio_revision']:
                results[name] = {'mode': 'incompatible-audio'}
            else:
                target = root / 'languages' / row['locale'] / (name + '.sqlite')
                try:
                    need(target.resolve() == target.absolute(), 'subtitle installation must not traverse links')
                    decision, _ = resource_plan(target, row, force_full=force_full)
                    if install:
                        assert_selection(expected_selection, decision.get('selection'))
                    results[name] = (update_resource(root, row, parent, force_full=force_full,
                                                    expected_selection=expected_selection) if install
                                     and decision['mode'] == 'available' else decision)
                except (OSError, EOFError, ValueError, sqlite3.Error) as exc:
                    results[name] = {'mode': 'failed', 'detail': str(exc)[:350]}
        return {'status': 'ok', 'locales': locales, 'resources': results}


def main():
    import argparse
    p = argparse.ArgumentParser(description='Check or install subtitles for Veyra’s selected language')
    p.add_argument('command', choices=('check', 'install'))
    p.add_argument('root', type=Path)
    p.add_argument('locale')
    p.add_argument('resources', type=Path)
    p.add_argument('--index', default=DEFAULT_INDEX)
    a = p.parse_args()
    try:
        from .data_updates import data_update
        result = data_update(a.command, 'subtitles', a.resources, install_root=a.root,
                             locale=a.locale, index=a.index)
    except (OSError, EOFError, ValueError, sqlite3.Error) as exc:
        print(json.dumps({'status': 'error', 'detail': str(exc)[:350]}), flush=True)
        return 1
    print(json.dumps(result), flush=True)
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
