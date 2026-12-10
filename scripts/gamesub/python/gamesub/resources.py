"""Versioned, independent recognition resources and optional subtitle language packs."""
from dataclasses import dataclass, replace
import json
from pathlib import Path
import sqlite3

from .config import Config, NPC_STARTUP_INTERVAL
from .fingerprint import Library
from .resource_files import POSTING_FILES, TEMPLATE_FILES, TRACK_POSTING_FILES, bundle_paths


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
            if self.subtitles:
                try:
                    db = sqlite3.connect(self.subtitles.as_uri()+'?mode=ro', uri=True)
                    lib.subtitle_db = db
                    expected = lib.db.execute("SELECT value FROM meta WHERE key='resource_id'").fetchone()
                    actual = db.execute("SELECT value FROM meta WHERE key='resource_id'").fetchone()
                    if expected is None or actual != expected:
                        raise ValueError('subtitle resource differs')
                    generation = lib.db.execute("SELECT value FROM meta WHERE key='audio_revision'").fetchone()
                    if generation is None or db.execute("SELECT value FROM meta WHERE key='audio_revision'").fetchone() != generation:
                        raise ValueError('subtitle audio revision differs')
                    db.execute('SELECT audio_id,a,b,src,zh,speaker FROM subtitle_cue LIMIT 0')
                except (sqlite3.Error, ValueError) as exc:
                    raise ValueError(f'{self.subtitles.name}: {exc}') from exc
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


def load_resources(path, language='zh-Hans', *, issues=None):
    """When requested, report bad enabled entries and return the usable ones."""
    path = Path(path).resolve()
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
            subtitles = location(row['subtitles'], 'subtitles') if row.get('subtitles') is not None else None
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
            config = row.get('config', {})
            config_path = location(config, 'config') if isinstance(config, str) else None
            if missing:
                if issues is not None:
                    issues.extend(missing)
                    continue
                item = missing[0]
                raise FileNotFoundError(f"{rid}: missing {item['part']}: {item.get('path', language)}")
            cfg = Config.load(config_path) if config_path is not None else Config(**config)
            output.append(Resource(rid, database, cfg, backend, subtitles, index, references,
                                   int(row.get('priority', 0)), str(row.get('revision', '')),
                                   conversations, police_metadata, templates, spectral_templates, track_index, police_reset_audio))
        except (OSError, ValueError, KeyError, TypeError) as exc:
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
