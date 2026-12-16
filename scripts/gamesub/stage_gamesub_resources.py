"""Stage Veyra-LocalizationPlus recognition data and optional subtitle libraries."""
import argparse
from contextlib import closing
import json
from pathlib import Path
import re
import shutil
import sqlite3
import sys
from tempfile import TemporaryDirectory

ROOT = Path(__file__).resolve().parent
PYTHON = ROOT/'python'
# This packaging step uses only the standard library, even on a build host
# which has not installed the embedded GameSub runtime's wheels.
sys.path.insert(0, str(PYTHON if (PYTHON/'gamesub').is_dir() else ROOT.parent))
from gamesub.prepare_resources import DISTRIBUTION, RECOGNITION, REQUEST, READY
from gamesub.resource_files import RESOURCE_BUNDLES, RESOURCE_SIDECARS, bundle_paths


_LAYOUT = {
    'radio': ('radio', '', 'tracks.sqlite'),
    'music': ('music', '', 'tracks.sqlite'),
    'npc': ('npc', '', 'fingerprints.sqlite'),
    'police_unified': ('police', 'unified.', 'tracks.sqlite'),
    'police_dispatch': ('police', 'dispatch.', 'fingerprints.sqlite'),
    'police_officers': ('police', 'officers.', 'fingerprints.sqlite'),
    'police_radio_supplement': ('police', 'supplement.', 'fingerprints.sqlite'),
}
_RESOURCE_DIRS = ('police', 'music', 'npc', 'radio')
_LOCALE = re.compile(r'[A-Za-z]{2,8}(?:-[A-Za-z0-9]{1,8})*\Z')


def plan_resources(source, *, unified_police=None, recognition_only=False):
    source = Path(source).resolve(strict=True)
    document = json.loads(source.read_text('utf-8-sig'))
    if not isinstance(document, dict) or document.get('version') != 1 or not isinstance(document.get('resources'), list):
        raise ValueError('Resource manifest requires version=1 and resources[]')
    inputs = [(row, source.parent) for row in document['resources']]
    if unified_police is not None:
        manifest = Path(unified_police).resolve(strict=True)
        police = json.loads(manifest.read_text('utf-8-sig'))
        entries = police.get('resources') if isinstance(police, dict) else None
        if (not isinstance(entries, list) or police.get('version') != 1 or len(entries) != 1
                or not isinstance(entries[0], dict) or entries[0].get('id') != 'police_unified'
                or entries[0].get('backend') != 'police_unified' or entries[0].get('enabled', True) is not True):
            raise ValueError('Expected one enabled police_unified resource in the replacement manifest')
        police_ids = {rid for rid, layout in _LAYOUT.items() if layout[0] == 'police'}
        inputs = [(r, root) for r, root in inputs if not isinstance(r, dict) or r.get('id') not in police_ids]
        inputs.append((entries[0], manifest.parent))
    copies, rows, seen = {}, [], set()

    def resolve(value):
        if not isinstance(value, str) or not value:
            raise ValueError('Expected a source resource path')
        return (source_root/value).resolve(strict=True)

    def add(original, relative):
        if not original.is_file():
            raise FileNotFoundError(original)
        other = copies.setdefault(relative, original)
        if other != original:
            raise ValueError(f'Two different resources would occupy {relative}: {other} and {original}')
        return relative.as_posix()

    for row, source_root in inputs:
        if not isinstance(row, dict) or type(row.get('enabled', True)) is not bool:
            raise ValueError('Invalid resource manifest entry')
        if not row.get('enabled', True):
            continue
        rid = row.get('id')
        if rid not in _LAYOUT or rid in seen:
            raise ValueError(f'Expected a unique known resource ID: {rid!r}')
        seen.add(rid)
        if row.get('references') is not None:
            raise ValueError(f'{rid}: original references do not belong in a portable resource pack')
        backend = row.get('backend', 'landmark')
        if rid == 'npc' and backend == 'landmark':
            database = resolve(row.get('database'))
            index = database.with_name('npc.postings.index.json')
            if index.is_file():
                # Match the runtime's declaration without importing NumPy on a build host.
                with closing(sqlite3.connect(database.as_uri()+'?mode=ro', uri=True)) as db:
                    declaration = db.execute("SELECT value FROM meta WHERE key='npc_postings'").fetchone()
                if declaration is not None:
                    if declaration[0] != index.name:
                        raise ValueError('Unknown NPC packed index declaration')
                    row = dict(row, backend='compact', index=str(index))
                    backend = 'compact'
        if backend not in ('landmark', 'compact', 'police_target', 'police_unified'):
            raise ValueError(f'{rid}: unknown backend {backend!r}')
        if (rid == 'police_unified') != (backend == 'police_unified'):
            raise ValueError(f'{rid}: unified police resource ID and backend must agree')
        if backend == 'police_unified' and not row.get('track_index'):
            raise ValueError(f'{rid}: missing exact track index')
        if backend in ('police_target', 'police_unified') and not row.get('templates'):
            raise ValueError(f'{rid}: missing DCT templates')
        if backend != 'landmark' and not row.get('index'):
            raise ValueError(f'{rid}: missing compact posting index')
        category, prefix, db_name = _LAYOUT[rid]
        if row.get('track_index') is not None:
            if backend == 'landmark':
                raise ValueError(f'{rid}: exact track postings require compact candidate postings')
            db_name = 'tracks.sqlite'
        folder = Path(RECOGNITION)/category
        dest = dict(row)
        dest['database'] = add(resolve(row.get('database')), folder/(prefix+db_name))
        if row.get('mission_lyrics') is not None:
            bank = json.loads(resolve(row['mission_lyrics']).read_text('utf-8'))
            if (rid != 'music' or bank.get('version') != 2
                    or any('cues' in item for kind in ('edits', 'scenes') for item in bank.get(kind, []))):
                raise ValueError('Expected a music recognition bank without embedded lyrics')
        for key, basename in RESOURCE_SIDECARS.items():
            name = basename if key == 'police_metadata' else prefix+basename
            value = row.get(key)
            if value is not None and not (key == 'config' and isinstance(value, dict)):
                dest[key] = add(resolve(value), folder/name)
        for field, (stem, names) in RESOURCE_BUNDLES.items():
            if row.get(field) is not None:
                original = bundle_paths(resolve(row[field]), names)
                staged = {name:add(path, folder/f'{prefix}{stem}.{name}') for name,path in original.items()}
                dest[field] = staged[names[0]]
        subtitles = dest.pop('subtitles', None)
        if recognition_only:
            subtitles = None
        languages = Path('languages')
        legacy = languages/'_legacy'/f'{rid}.sqlite'
        if isinstance(subtitles, dict):
            files, translated = {}, {}
            for language, value in subtitles.items():
                if language == 'default':
                    continue
                if not _LOCALE.fullmatch(language):
                    raise ValueError(f'{rid}: invalid subtitle language {language!r}')
                path = resolve(value)
                # A bundled legacy DB may have no language metadata. Keep it
                # available through the manifest without treating it as a drop-in.
                translated[language] = add(path, languages/language/f'{rid}.bundled.sqlite')
                files.setdefault(path, translated[language])
            if 'default' in subtitles:
                path = resolve(subtitles['default'])
                translated['default'] = files.get(path) or add(path, legacy)
            dest['subtitles'] = translated
        elif subtitles is not None:
            dest['subtitles'] = add(resolve(subtitles), legacy)
        rows.append(dest)
    if 'police_unified' in seen and any(r != 'police_unified' and _LAYOUT[r][0] == 'police' for r in seen):
        raise ValueError('Choose unified or legacy police resources, not both')
    if not rows:
        raise ValueError('No enabled resources to stage')
    return dict(document, resources=rows), copies


def stage_resources(source, output, *, compact=False, unified_police=None, recognition_only=False):
    """Add resource files to a fresh stage without modifying the input libraries."""
    document, copies = plan_resources(source, unified_police=unified_police, recognition_only=recognition_only)
    output = Path(output).resolve()
    names = sorted({path.parts[0] for path in copies})
    for name in (*names, *_RESOURCE_DIRS, 'resources.json', DISTRIBUTION, REQUEST, READY):
        if (output/name).exists() or (output/name).is_symlink():
            raise FileExistsError(output/name)
    output.parent.mkdir(parents=True, exist_ok=True)
    with TemporaryDirectory(prefix='.gamesub-resources-', dir=output.parent) as tmp:
        stage = Path(tmp)/'GameSub'
        stage.mkdir()
        for folder in {path.parent for path in copies}:
            (stage/folder).mkdir(parents=True, exist_ok=True)
        if compact:
            from stage_distribution import write_distribution
            removed = write_distribution(document, copies, stage)
        else:
            removed = set()
            (stage/'resources.json').write_text(json.dumps(document, ensure_ascii=False, indent=2)+'\n', encoding='utf-8')
        for destination, original in copies.items():
            if destination in removed:
                continue
            # Legacy compact posting indexes may bind to SQLite's file mtime.
            shutil.copy2(original, stage/destination)
        if output.exists():
            # Existing runtime-only scratch stage: write the manifest last.
            for name in (*names, *((DISTRIBUTION, REQUEST) if compact else ('resources.json',))):
                (stage/name).rename(output/name)
        else:
            stage.rename(output)
    return output/(REQUEST if compact else 'resources.json'), len(copies)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--resources', type=Path, required=True, help='Manifest pointing at the source libraries')
    parser.add_argument('--output', type=Path, required=True, help='Fresh GameSub resource stage')
    parser.add_argument('--unified-police', type=Path, help='Replace the police rows with this restored unified resource manifest')
    parser.add_argument('--compact-resources', action='store_true', help='Prepare byte-exact resources on first launch')
    parser.add_argument('--recognition-only', action='store_true', help='Omit separate subtitle libraries and their manifest entries')
    args = parser.parse_args()
    path, count = stage_resources(args.resources, args.output, compact=args.compact_resources,
                                  unified_police=args.unified_police, recognition_only=args.recognition_only)
    print(f'Staged {count} asset files: {path}')


if __name__ == '__main__':
    main()
