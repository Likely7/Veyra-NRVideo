"""Versioned, independent recognition resources and optional subtitle language packs."""
from contextlib import closing
from dataclasses import dataclass, replace
import json
import logging
from pathlib import Path
import re
import sqlite3

from .config import Config, NPC_STARTUP_INTERVAL
from .fingerprint import Library
from .resource_files import POSTING_FILES, TEMPLATE_FILES, TRACK_POSTING_FILES, bundle_paths
from .update_workflow import CACHE_DIR, RECOGNITION_WORK


LOCALE_FALLBACKS = {'zh-hant': ('zh-Hans',), 'es-419': ('es',)}

_LOCALE = re.compile(r'[A-Za-z]{2,3}(?:-[A-Za-z0-9]{2,8}){0,3}')


def is_valid_locale(value):
    return isinstance(value, str) and _LOCALE.fullmatch(value) is not None


def locale_candidates(language):
    if not is_valid_locale(language):
        raise ValueError(f'Invalid GameSub locale: {language!r}')
    return [language, *LOCALE_FALLBACKS.get(language.lower(), ())]


def _base_language(language):
    return language.partition('-')[0].lower() if is_valid_locale(language) else ''


def is_chinese_locale(language):
    return _base_language(language) == 'zh'


def _meta(db, key):
    row = db.execute('SELECT value FROM meta WHERE key=?', (key,)).fetchone()
    return row[0] if row else None


def _source_only(db, language):
    installed = _meta(db, 'language')
    if not installed:
        return not is_chinese_locale(language)  # pre-language CHS/CHT database
    tag = installed.lower()
    return tag not in {value.lower() for value in locale_candidates(language)}


def _read_only(path):
    return sqlite3.connect(path.as_uri()+'?mode=ro', uri=True, timeout=1)


@dataclass(frozen=True)
class _SubtitleOption:
    path: Path
    kind: str  # drop-in, manifest locale, or manifest default
    locale: str = ''

    def open(self, fingerprints, rid):
        if self.kind == 'drop-in':
            try:
                if self.path.resolve(strict=True) != self.path:
                    raise ValueError('subtitle pack must not redirect through a link')
            except RuntimeError as exc:
                raise ValueError('subtitle pack path has a link loop') from exc
        db = _read_only(self.path)
        try:
            expected = _meta(fingerprints, 'resource_id')
            if not expected or _meta(db, 'resource_id') != expected or (self.kind == 'drop-in' and expected != rid):
                raise ValueError('subtitle resource differs')
            generation = _meta(fingerprints, 'audio_revision')
            if not generation or _meta(db, 'audio_revision') != generation:
                raise ValueError('subtitle audio revision differs')
            locale = _meta(db, 'language')
            if self.kind == 'drop-in' and not is_valid_locale(locale):
                raise ValueError('subtitle language missing or invalid')
            if self.locale and locale and locale.lower() != self.locale.lower():
                raise ValueError('subtitle language differs from its installation directory or manifest')
            schema = _meta(db, 'schema_version')
            db_format = _meta(db, 'subtitle_db_format')
            if schema not in (None, '1') or db_format not in (None, '1'):
                raise ValueError('unsupported subtitle database format')
            if db_format == '1':
                db.execute('SELECT cue_id,source_rev FROM subtitle_cue LIMIT 0')
            if self.kind == 'drop-in' and not db.execute(
                    "SELECT 1 FROM sqlite_master WHERE name='subtitle_cue' AND type='table'").fetchone():
                raise ValueError('subtitle_cue table missing')
            db.execute('SELECT audio_id,a,b,src,zh,speaker FROM subtitle_cue LIMIT 0')
            if rid == 'police_unified' and db.execute(
                    "SELECT 1 FROM sqlite_master WHERE name='subtitle_sources' AND type='table'").fetchone():
                db.execute('SELECT canonical_source_id,source_asset_id FROM subtitle_sources LIMIT 0')
            return db
        except BaseException:
            db.close()
            raise


def _select_subtitles(options, fingerprints, rid, rejected):
    for i, option in enumerate(options):
        try:
            return i, option.open(fingerprints, rid)
        except (OSError, ValueError, sqlite3.Error) as exc:
            rejected(option, exc)
    return len(options), None


def _language_directories(root):
    """Match case-insensitively with stable ordering for noncanonical installs."""
    parent = root/'languages'
    try:
        if parent.is_symlink() or not parent.is_dir():
            return {}
        groups = {}
        for entry in sorted(parent.iterdir()):
            if is_valid_locale(entry.name) and not entry.is_symlink() and entry.is_dir():
                groups.setdefault(entry.name.lower(), []).append(entry)
        return groups
    except OSError:
        return {}


def _subtitle_options(root, directories, rid, candidates, value):
    options = []
    configured = value if isinstance(value, dict) else {}
    by_locale = {k.lower(): v for k, v in configured.items() if is_valid_locale(k)}
    safe_id = re.fullmatch(r'[A-Za-z0-9_-]+', rid) is not None
    for candidate in candidates:
        key = candidate.lower()
        if safe_id:
            for group in directories:
                for directory in sorted(group.get(key, ()), key=lambda d: d.name != candidate):
                    pack = directory/f'{rid}.sqlite'
                    try:
                        if pack.is_file() or pack.is_symlink():
                            options.append(_SubtitleOption(pack, 'drop-in', candidate))
                    except OSError:
                        # Let validation record the inaccessible path, then try the fallback.
                        options.append(_SubtitleOption(pack, 'drop-in', candidate))
        selected = configured.get(candidate, by_locale.get(key))
        if isinstance(selected, str) and selected:
            options.append(_SubtitleOption((root/selected).resolve(), 'locale', candidate))
    fallback = configured.get('default') if isinstance(value, dict) else value
    if isinstance(fallback, str) and fallback:
        options.append(_SubtitleOption((root/fallback).resolve(), 'default'))
    return options


@dataclass(frozen=True)
class Resource:
    id: str
    database: Path
    config: Config
    backend: str = 'landmark'
    subtitles: Path | None = None
    index: Path | None = None
    references: Path | None = None
    priority: int = 0
    revision: str = ''
    conversations: Path | None = None
    police_metadata: Path | None = None
    templates: Path | None = None
    spectral_templates: Path | None = None
    track_index: Path | None = None
    police_reset_audio: Path | None = None
    subtitle_source_only: bool = False
    _subtitle_options: tuple[_SubtitleOption, ...] = ()
    _language: str = 'zh-Hans'
    mission_lyrics: Path | None = None

    @property
    def lyric_language(self):
        return self._language

    def __post_init__(self):
        if self.id == 'music':
            # Start collecting independent matches after one second. Keep the
            # pack's query interval, vote floors and confirmation count: this
            # removes startup waiting without adding steady-state query work.
            object.__setattr__(self, 'config', replace(self.config,
                warmup=max(self.config.interval, min(self.config.warmup, 1.0))))

    def open(self):
        # SQLite connections belong to the recognition thread that opens them.
        if self.spectral_templates is not None and (self.backend not in ('police_target', 'police_unified') or self.templates is None or self.references is not None):
            raise ValueError('Spectral templates require the police DCT template backend')
        if self.backend == 'landmark':
            if self.track_index is not None:
                raise ValueError('A track index requires compact candidate postings')
            lib = None
            if self.id == 'npc':
                from .npc_native import open_npc_library
                lib = open_npc_library(self.database, self.config)
            if lib is None:
                lib = Library(self.database, self.config, readonly=True)
        elif self.backend in ('compact', 'police_target', 'police_unified'):
            from .compact_postings import CompactPostings, CompactLibrary
            posting = CompactPostings(self.index, self.database, self.config, track_path=self.track_index)
            if self.backend == 'compact':
                lib = None
                if self.id=='npc':
                    from .npc_native import open_npc_library
                    lib=open_npc_library(self.database,self.config,index=posting)
                if lib is None:
                    lib = CompactLibrary(self.database, self.config, posting)
            else:
                from .target_fingerprint import TargetLibrary, AssetReferences
                if self.backend == 'police_unified':
                    from .unified_fingerprint import UnifiedTargetLibrary
                    lib = UnifiedTargetLibrary(self.database, self.config, posting_index=posting)
                else:
                    lib = TargetLibrary(self.database, self.config, posting_index=posting)
                try:
                    if self.templates is not None:
                        from .waveform_templates import TemplateReferences
                        lib.references = TemplateReferences(lib.db, self.templates, self.config.rate)
                        if self.spectral_templates is not None:
                            from .spectral_templates import SpectralReferences
                            lib.spectral_references = SpectralReferences(lib.db, self.spectral_templates,
                                self.config.rate, lib.tracks)
                    else:
                        lib.references = AssetReferences(lib.db, self.references, self.config.rate)
                except BaseException:
                    lib.close()
                    raise
        else:
            raise ValueError(f'Unknown recognition backend: {self.backend}')
        try:
            if not lib.tracks:
                raise ValueError(f'Empty resource: {self.id}')
            lib.subtitle_source_only = self.subtitle_source_only
            if self._subtitle_options:
                # A pack can be removed or replaced after manifest discovery.
                # Revalidate it against the fingerprint connection actually in use.
                def rejected(option, exc):
                    logging.getLogger(__name__).warning('%s subtitles (%s): %s', self.id, option.path, exc)
                i, lib.subtitle_db = _select_subtitles(self._subtitle_options, lib.db, self.id, rejected)
                if lib.subtitle_db is None:
                    lib.subtitle_source_only = _source_only(lib.db, self._language)
                else:
                    lib.subtitle_source_only = (self._subtitle_options[i].kind == 'default'
                                                and _source_only(lib.subtitle_db, self._language))
            elif self.subtitles:
                try:
                    lib.subtitle_db = _SubtitleOption(self.subtitles, 'default').open(lib.db, self.id)
                except (OSError, sqlite3.Error, ValueError) as exc:
                    logging.getLogger(__name__).warning('%s subtitles (%s): %s', self.id, self.subtitles, exc)
                    lib.subtitle_source_only = _source_only(lib.db, self._language)
            else:
                lib.subtitle_source_only = _source_only(lib.db, self._language)
            if self.police_metadata:
                from .police_metadata import PoliceCatalog
                lib.police_metadata = PoliceCatalog(self.police_metadata)
            if self.conversations:
                if self.backend != 'landmark' and not (self.backend == 'compact' and posting.meta.get('full_postings')):
                    raise ValueError('NPC conversations require a complete landmark index')
                from .conversation import ConversationCatalog
                lib.conversations = ConversationCatalog.load(self.conversations, lib)
            return lib
        except BaseException:
            lib.close()
            raise


def load_resources(path, language='zh-Hans', *, issues=None, language_roots=()):
    """When requested, report bad enabled entries and return the usable ones."""
    path = Path(path).resolve()
    try:
        (path.parent/CACHE_DIR/RECOGNITION_WORK).lstat()
    except FileNotFoundError:
        pass
    else:
        raise ValueError('An interrupted recognition update must be recovered; restart from Veyra.exe')
    candidates = locale_candidates(language)
    roots = dict.fromkeys([*(Path(root).resolve() for root in language_roots), path.parent])
    directories = [_language_directories(root) for root in roots]
    document = json.loads(path.read_text('utf-8'))
    if not isinstance(document, dict) or document.get('version') != 1 or not isinstance(document.get('resources'), list):
        raise ValueError('Resource manifest requires version=1 and resources[]')
    output, ids = [], set()
    enabled = 0
    for row in document['resources']:
        rid = row.get('id') if isinstance(row, dict) else None
        if not isinstance(rid, str) or not rid or rid in ids:
            raise ValueError('Resource IDs must be nonempty and unique')
        ids.add(rid)
        if type(row.get('enabled', True)) is not bool:
            raise ValueError('enabled must be a boolean')
        if not row.get('enabled', True):
            continue
        enabled += 1
        missing = []

        def location(value, part, *, directory=False, group=None):
            if isinstance(value, dict):
                value = value.get(language) or value.get('default')
            if not isinstance(value, str) or not value:
                missing.append(dict(channel=rid, part=part))
                return None
            result = (path.parent/value).resolve()
            if group is not None and (result.is_dir() or result.is_file()):
                for file in bundle_paths(result, group).values():
                    if not file.is_file():
                        display = file.relative_to(path.parent) if file.is_relative_to(path.parent) else file
                        missing.append(dict(channel=rid, part=part, path=str(display)))
                return result
            present = result.is_dir() if directory else result.is_file()
            if not present:
                missing.append(dict(channel=rid, part=part, path=value))
            return result

        try:
            backend = row.get('backend', 'landmark')
            if backend not in ('landmark', 'compact', 'police_target', 'police_unified'):
                raise ValueError(f'Unknown recognition backend: {backend}')
            if row.get('spectral_templates') is not None and (backend not in ('police_target', 'police_unified') or row.get('templates') is None):
                raise ValueError('Spectral templates require the police DCT template backend')
            database = location(row.get('database'), 'database')
            options = _subtitle_options(path.parent, directories, rid, candidates, row.get('subtitles'))
            index = location(row.get('index'), 'index', group=POSTING_FILES) if backend != 'landmark' else None
            track_index = location(row['track_index'], 'track_index', group=TRACK_POSTING_FILES) if row.get('track_index') else None
            references = templates = spectral_templates = None
            if backend in ('police_target', 'police_unified'):
                if row.get('templates') is not None:
                    if row.get('references') is not None:
                        raise ValueError('Choose waveform templates or source references')
                    templates = location(row['templates'], 'templates', group=TEMPLATE_FILES)
                else:
                    references = location(row.get('references'), 'references', directory=True)
                if row.get('spectral_templates') is not None:
                    spectral_templates = location(row['spectral_templates'], 'spectral_templates', group=TEMPLATE_FILES)
            conversations = location(row['conversations'], 'conversations') if row.get('conversations') else None
            police_metadata = location(row['police_metadata'], 'police_metadata') if row.get('police_metadata') else None
            # An optional effect bank is loaded independently. A missing or
            # invalid bank must not prevent radio recognition from starting.
            reset_audio = row.get('police_reset_audio')
            police_reset_audio = (path.parent/reset_audio).resolve() if isinstance(reset_audio, str) and reset_audio and police_metadata else None
            mission_lyrics = None
            if rid == 'music':
                value = row.get('mission_lyrics')
                if isinstance(value, str) and value:
                    mission_lyrics = (path.parent / value).resolve()
                elif value is None:
                    # An optional local bank can accompany the music database
                    # without rewriting an installed recognition manifest.
                    for root in roots:
                        mission_lyrics = next((root / name for name in
                                               ('recognition/music/mission-lyrics.json', 'music/mission-lyrics.json')
                                               if (root / name).is_file()), None)
                        if mission_lyrics:
                            break
            config = row.get('config', {})
            config_path = location(config, 'config') if isinstance(config, str) else None
            if missing:
                if issues is not None:
                    issues.extend(missing)
                    continue
                item = missing[0]
                raise FileNotFoundError(f"{rid}: missing {item['part']}: {item.get('path', language)}")
            cfg = Config.load(config_path) if config_path is not None else Config(**config)
            subtitles = None
            source_only = not is_chinese_locale(language)
            resolved = ()
            if options:
                def reject(option, exc):
                    item = dict(channel=rid, part='subtitles', path=str(option.path.relative_to(path.parent)
                        if option.path.is_relative_to(path.parent) else option.path), message=str(exc))
                    logging.getLogger(__name__).warning('%s subtitles (%s): %s', rid, option.path, exc)
                    if issues is not None:
                        issues.append(item)
                with closing(_read_only(database)) as fingerprints:
                    i, selected = _select_subtitles(options, fingerprints, rid, reject)
                    if selected is not None:
                        with closing(selected):
                            subtitles = options[i].path
                            source_only = options[i].kind == 'default' and _source_only(selected, language)
                resolved = tuple(options[i:])
            output.append(Resource(rid, database, cfg, backend, subtitles, index, references,
                                   int(row.get('priority', 0)), str(row.get('revision', '')),
                                   conversations, police_metadata, templates, spectral_templates, track_index,
                                   police_reset_audio, source_only, resolved, language, mission_lyrics))
        except (OSError, ValueError, KeyError, TypeError, sqlite3.Error) as exc:
            if issues is None:
                raise
            issues.append(dict(channel=rid, message=str(exc)))
    if not 1 <= enabled <= 8:
        raise ValueError('Enable between 1 and 8 recognition resources')
    return output


def capture_config(resources):
    # Capture cadence covers all modules; each worker applies its own rate/window.
    interval=min(r.config.interval for r in resources)
    if any(r.id=='npc' and r.conversations is not None for r in resources):
        interval=min(interval,NPC_STARTUP_INTERVAL)
    return replace(resources[0].config, window=max(r.config.window for r in resources),
                   interval=interval,
                   warmup=min(r.config.warmup for r in resources))
