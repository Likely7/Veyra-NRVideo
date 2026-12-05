"""Versioned, independent recognition resources and optional subtitle language packs."""
from dataclasses import dataclass, replace
import json
from pathlib import Path
import sqlite3

from .config import Config
from .fingerprint import Library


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

    def __post_init__(self):
        if self.id == 'music':
            # Legacy song packs wait 2.35 s before even submitting a query.
            # Runtime cadence is independent of the immutable fingerprint index.
            object.__setattr__(self, 'config', replace(self.config,
                warmup=max(self.config.interval, min(self.config.warmup, 1.5))))

    def open(self):
        # SQLite connections belong to the recognition thread that opens them.
        if self.spectral_templates is not None and (self.backend != 'police_target' or self.templates is None or self.references is not None):
            raise ValueError('Spectral templates require the police DCT template backend')
        if self.backend == 'landmark':
            lib = Library(self.database, self.config, readonly=True)
        elif self.backend in ('compact', 'police_target'):
            from .compact_postings import CompactPostings, CompactLibrary
            posting = CompactPostings(self.index, self.database, self.config)
            if self.backend == 'compact':
                lib = CompactLibrary(self.database, self.config, posting)
            else:
                from .target_fingerprint import TargetLibrary, AssetReferences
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
                if self.backend != 'landmark':
                    raise ValueError('NPC conversations require the landmark backend')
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

        def location(value, part, *, directory=False):
            if isinstance(value, dict):
                value = value.get(language) or value.get('default')
            if not isinstance(value, str) or not value:
                missing.append(dict(channel=rid, part=part))
                return None
            result = (path.parent/value).resolve()
            present = result.is_dir() if directory else result.is_file()
            if not present:
                missing.append(dict(channel=rid, part=part, path=value))
            return result

        try:
            backend = row.get('backend', 'landmark')
            if backend not in ('landmark', 'compact', 'police_target'):
                raise ValueError(f'Unknown recognition backend: {backend}')
            if row.get('spectral_templates') is not None and (backend != 'police_target' or row.get('templates') is None):
                raise ValueError('Spectral templates require the police DCT template backend')
            database = location(row.get('database'), 'database')
            subtitles = location(row['subtitles'], 'subtitles') if row.get('subtitles') is not None else None
            index = location(row.get('index'), 'index', directory=True) if backend != 'landmark' else None
            if index is not None and index.is_dir():
                display_index = index.relative_to(path.parent) if index.is_relative_to(path.parent) else index
                for name in ('index.json', 'counts.npy', 'offsets.npy', 'packed.npy'):
                    if not (index/name).is_file():
                        missing.append(dict(channel=rid, part='index', path=str(display_index/name)))
            references = templates = spectral_templates = None
            if backend == 'police_target':
                if row.get('templates') is not None:
                    if row.get('references') is not None:
                        raise ValueError('Choose waveform templates or source references')
                    templates = location(row['templates'], 'templates', directory=True)
                    if templates is not None and templates.is_dir():
                        for name in ('templates.json','entries.npy','packets.bin'):
                            if not (templates/name).is_file():
                                missing.append(dict(channel=rid,part='templates',path=str(templates/name)))
                else:
                    references = location(row.get('references'), 'references', directory=True)
                if row.get('spectral_templates') is not None:
                    from .spectral_templates import FILES
                    spectral_templates = location(row['spectral_templates'],'spectral_templates',directory=True)
                    if spectral_templates is not None and spectral_templates.is_dir():
                        for name in FILES:
                            if not (spectral_templates/name).is_file():
                                missing.append(dict(channel=rid,part='spectral_templates',path=str(spectral_templates/name)))
            conversations = location(row['conversations'], 'conversations') if row.get('conversations') else None
            police_metadata = location(row['police_metadata'], 'police_metadata') if row.get('police_metadata') else None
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
                                   conversations, police_metadata, templates, spectral_templates))
        except (OSError, ValueError, KeyError, TypeError) as exc:
            if issues is None:
                raise
            issues.append(dict(channel=rid, message=str(exc)))
    if not 1 <= enabled <= 8:
        raise ValueError('Enable between 1 and 8 recognition resources')
    return output


def capture_config(resources):
    # Capture cadence covers all modules; each worker applies its own rate/window.
    return replace(resources[0].config, window=max(r.config.window for r in resources),
                   interval=min(r.config.interval for r in resources),
                   warmup=min(r.config.warmup for r in resources))
