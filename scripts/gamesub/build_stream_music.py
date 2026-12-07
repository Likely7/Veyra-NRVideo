"""Build complete GSSTRM02 music/radio indexes from full original recordings.

Only the DB's complete ID catalog is accepted. Every source hash, frame count,
rate, channels and duration is checked; no stem, excerpt or expected-ID filter.
The bindings catalog digest is UTF-8 id + NUL + duration formatted .6f + LF,
for SQL SELECT id,duration FROM tracks ORDER BY id.
"""
import argparse
from concurrent.futures import ThreadPoolExecutor
from contextlib import closing
from collections import Counter
import hashlib
import json
import os
from pathlib import Path
import sqlite3
import struct
import sys
import time

sys.path.insert(0, str(Path(__file__).resolve().parent/'python'))
import numpy as np
import soundfile as sf
from gamesub.fingerprint import mono
from gamesub.stream_native import StreamIndex, StreamIndexBuilder, _library_path

RATE = 11025


def sha256(path):
    h = hashlib.sha256()
    with Path(path).open('rb') as f:
        for block in iter(lambda: f.read(2**20), b''):
            h.update(block)
    return h.hexdigest()


def catalog_sha256(rows):
    h = hashlib.sha256()
    for row in rows:
        h.update((row['id']+'\0'+format(row['duration'], '.6f')+'\n').encode('utf-8'))
    return h.hexdigest()


def load_catalog(database, audio_root, resource_id, source_base=None, radio_manifest=None):
    with closing(sqlite3.connect(database.resolve().as_uri()+'?mode=ro', uri=True)) as db:
        meta = dict(db.execute('SELECT key,value FROM meta'))
        if meta.get('resource_id') != resource_id:
            raise ValueError('Source database resource_id differs from requested music resource')
        if not meta.get('audio_revision'):
            raise ValueError('Source database has no audio_revision; supply a versioned source DB')
        rows = []
        radio_sources = {}
        available = set()
        if resource_id == 'radio':
            if audio_root is None:
                raise ValueError('radio requires --audio-root pointing at the original language/audio directory')
            radio_manifest = radio_manifest or audio_root.parent/'language.json'
            radio_sources = {r['audio_id']: r for r in json.loads(radio_manifest.read_text(encoding='utf-8'))}
            with os.scandir(audio_root) as entries:
                available = {r.name for r in entries if r.is_file()}
            meta['_source_mapping_manifest_sha256'] = sha256(radio_manifest)
            meta['_source_mapping_manifest'] = str(radio_manifest)
        for aid, duration, encoded in db.execute('SELECT id,duration,info FROM tracks ORDER BY id'):
            info = json.loads(encoded)
            if resource_id == 'radio':
                original = radio_sources.get(aid)
                if original is not None:
                    for key in ('bank', 'stream_index', 'stream_id', 'parent_stream_id', 'layout'):
                        if info.get(key) != original.get(key):
                            raise ValueError(f'{aid}: original AWC stream mapping differs at {key}')
                    if aid+'.opus' not in available:
                        raise FileNotFoundError(f'{aid}: original full radio source absent')
                    path = audio_root/(aid+'.opus')
                    rate, channels = int(info['sample_rate']), int(info['channels'])
                    frames = round(float(duration)*rate)
                    kind = 'original_awc_'+str(info['layout'])
                elif info.get('source_audio'):
                    if source_base is None:
                        raise ValueError('mixed radio originals require explicit --source-base')
                    declared = Path(info['source_audio'])
                    path = declared if declared.is_absolute() else source_base/declared
                    if not path.is_file():
                        raise FileNotFoundError(f'{aid}: full mixed-radio original absent: {path}')
                    header = sf.info(path)
                    rate, channels, frames = header.samplerate, header.channels, header.frames
                    kind = 'original_mixed_radio_main'
                else:
                    raise ValueError(f'{aid}: no complete original radio source mapping')
                rows.append(dict(id=aid, duration=float(duration), path=str(path), declared_path=str(path),
                    sha256=None, frames=frames, sample_rate=rate, channels=channels, source_audio_kind=kind,
                    source_mapping={k: info.get(k) for k in ('archive','bank','bank_offset','stream_index',
                        'stream_id','parent_stream_id','stem_id','layout','source_audio')}))
                continue
            if ('music' not in info.get('categories', ()) or not info.get('full_length')
                    or info.get('source_audio_kind') != 'game_original_full_mix'):
                raise ValueError(f'{aid}: canonical full original mix metadata required')
            required = ('original_audio', 'source_audio_sha256', 'source_frames',
                        'source_sample_rate', 'source_channels')
            if any(key not in info for key in required):
                raise ValueError(f'{aid}: missing canonical source manifest fields')
            declared = Path(info['original_audio'])
            path = audio_root/declared.name if audio_root else declared
            if not path.is_file():
                raise FileNotFoundError(f'{aid}: original source missing: {path}')
            digest = info['source_audio_sha256']
            if len(digest) != 64 or any(c not in '0123456789abcdef' for c in digest):
                raise ValueError(f'{aid}: invalid original-source SHA256')
            rows.append(dict(id=aid, duration=float(duration), path=str(path.resolve()),
                declared_path=str(declared), sha256=digest, frames=int(info['source_frames']),
                sample_rate=int(info['source_sample_rate']), channels=int(info['source_channels']),
                source_audio_kind='game_original_full_mix'))
    if not rows or len({r['id'] for r in rows}) != len(rows):
        raise ValueError('Empty or duplicate canonical catalog')
    if len({r['path'] for r in rows}) != len(rows):
        raise ValueError('Multiple canonical IDs point at one original source file')
    return meta, rows


def decode(row):
    path = Path(row['path'])
    before = path.stat()
    observed_hash = sha256(path)
    if row['sha256'] is not None and observed_hash != row['sha256']:
        raise ValueError(f"{row['id']}: source file SHA256 differs from the DB manifest")
    info = sf.info(path)
    expected = row['frames'], row['sample_rate'], row['channels']
    if (info.frames, info.samplerate, info.channels) != expected:
        raise ValueError(f"{row['id']}: source format/frame count differs: {info} != {expected}")
    duration = info.frames/info.samplerate
    if abs(duration-row['duration']) > 1/info.samplerate + .0000005:
        raise ValueError(f"{row['id']}: full decoded duration differs from canonical DB")
    pcm, rate = sf.read(path, dtype='float32', always_2d=True)
    if pcm.shape != (info.frames, info.channels) or rate != info.samplerate:
        raise ValueError(f"{row['id']}: incomplete source decode")
    converted = np.ascontiguousarray(mono(pcm, rate, RATE), dtype=np.float32)
    del pcm
    wanted = (info.frames*RATE+rate-1)//rate
    if len(converted) != wanted or not np.isfinite(converted).all():
        raise ValueError(f"{row['id']}: invalid full-length 11025 Hz PCM")
    after = path.stat()
    if (before.st_size, before.st_mtime_ns) != (after.st_size, after.st_mtime_ns):
        raise ValueError(f"{row['id']}: source changed while decoding")
    observed = dict(row, actual_sha256=observed_hash, source_bytes=after.st_size,
                    actual_duration_seconds=duration, index_samples=len(converted))
    return converted, observed


def index_tracks(path):
    """Read exact saved sample counts; no full-record copy is needed."""
    with path.open('rb') as f:
        values = struct.unpack('<8s10I2Q', f.read(64))
        if values[0] != b'GSSTRM02' or values[1] != 2 or values[2] != RATE:
            raise ValueError('Unexpected native stream index format')
        library_count, track_count, records, offset = values[9:13]
        def string():
            n, = struct.unpack('<I', f.read(4))
            if n > 16384:
                raise ValueError('Invalid native catalog string')
            return f.read(n).decode('utf-8')
        libraries = [string() for _ in range(library_count)]
        tracks = {}
        for _ in range(track_count):
            library, samples = struct.unpack('<IQ', f.read(12))
            aid = string()
            key = libraries[library], aid
            if key in tracks:
                raise ValueError('Duplicate native catalog entry')
            tracks[key] = samples
        if offset+records*16 != path.stat().st_size:
            raise ValueError('Native index record size differs')
    return tracks, dict(format='GSSTRM02', version=2, sample_rate=RATE,
                       libraries=libraries, tracks=track_count, records=records,
                       records_offset=offset)


def write_json(path, value):
    temporary = path.with_suffix(path.suffix+'.tmp')
    temporary.write_text(json.dumps(value, ensure_ascii=False, indent=2)+'\n', encoding='utf-8')
    temporary.replace(path)


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--database', type=Path, required=True)
    ap.add_argument('--output', type=Path, required=True)
    ap.add_argument('--audio-root', type=Path, help='music original directory or radio language/audio original directory')
    ap.add_argument('--resource-id', choices=('music','radio'), default='music')
    ap.add_argument('--source-base', type=Path, help='project root resolving original mixed-radio source_audio')
    ap.add_argument('--radio-manifest', type=Path, help='original language.json AWC stream mapping')
    ap.add_argument('--native', type=Path)
    ap.add_argument('--decode-workers', type=int, choices=(1, 2), default=2)
    ap.add_argument('--chunk-records', type=int, default=2_000_000)
    a = ap.parse_args()
    if a.native:
        os.environ['GAMESUB_STREAM_NATIVE_DLL'] = str(a.native.resolve())
    a.database, a.output = a.database.resolve(), a.output.resolve()
    a.audio_root = a.audio_root.resolve() if a.audio_root else None
    bindings_path = Path(str(a.output)+'.bindings.json')
    source_manifest = Path(str(a.output)+'.sources.jsonl')
    report_path = Path(str(a.output)+'.report.json')
    if any(p.exists() for p in (a.output, bindings_path, source_manifest, report_path)):
        ap.error('choose a new output filename; existing indexes/reports are preserved')
    a.output.parent.mkdir(parents=True, exist_ok=True)
    started = time.monotonic()
    database_identity = sha256(a.database)
    meta, rows = load_catalog(a.database, a.audio_root, a.resource_id,
                              a.source_base.resolve() if a.source_base else None,
                              a.radio_manifest.resolve() if a.radio_manifest else None)
    catalog_digest = catalog_sha256(rows)
    print(json.dumps(dict(stage='catalog', resource=a.resource_id, tracks=len(rows),
        duration_seconds=sum(r['duration'] for r in rows), catalog_sha256=catalog_digest,
        audio_revision=meta['audio_revision']), ensure_ascii=False), flush=True)
    observed = []
    # Only two outstanding PCM decodes. Builder/SQLite stay on the owner thread.
    with ThreadPoolExecutor(max_workers=a.decode_workers) as pool, StreamIndexBuilder(
            a.output, sample_rate=RATE, chunk_records=a.chunk_records) as builder:
        pending = {i: pool.submit(decode, rows[i]) for i in range(min(a.decode_workers, len(rows)))}
        with source_manifest.open('x', encoding='utf-8') as manifest:
            for i, row in enumerate(rows):
                pcm, source = pending.pop(i).result()
                nxt = i+a.decode_workers
                if nxt < len(rows):
                    pending[nxt] = pool.submit(decode, rows[nxt])
                builder.add_track(a.resource_id, row['id'], pcm)
                del pcm
                observed.append(source)
                manifest.write(json.dumps(source, ensure_ascii=False)+'\n'); manifest.flush()
                print(json.dumps(dict(stage='track', completed=i+1, tracks=len(rows), id=row['id'],
                    seconds=row['duration'], elapsed_seconds=round(time.monotonic()-started, 2))), flush=True)
        builder.finish()
    if sha256(a.database) != database_identity:
        raise ValueError('Source database changed during the build')
    expected = {(a.resource_id, r['id']): r['index_samples'] for r in observed}
    saved, header = index_tracks(a.output)
    if saved != expected:
        raise ValueError('Saved ID/sample-count catalog differs from the complete sources')
    with StreamIndex(a.output) as index:
        if index.catalog != {a.resource_id: [r['id'] for r in rows]}:
            raise ValueError('Runtime index reader catalog differs from canonical SQL order')
    sources = hashlib.sha256()
    for row in observed:
        sources.update((row['id']+'\0'+row['actual_sha256']+'\0'+str(row['frames'])+'\0'+
            str(row['sample_rate'])+'\0'+str(row['channels'])+'\n').encode('utf-8'))
    native_path = _library_path()
    binding = {a.resource_id: meta['audio_revision'],
        '_coverage': dict(kind='full', sample_rate=RATE, tracks=len(rows),
                          source_audio='game_original_full_mix' if a.resource_id=='music' else 'original_radio_streams_full_length'),
        '_'+a.resource_id: dict(resource_id=a.resource_id, catalog_sha256=catalog_digest,
            catalog_format='UTF-8 id + NUL + duration .6f + LF; SQL ORDER BY id',
            source_manifest_sha256=sources.hexdigest(),
            source_manifest_format='UTF-8 id + NUL + file SHA256 + NUL + frames + NUL + rate + NUL + channels + LF',
            source_directories=sorted({str(Path(r['path']).parent) for r in rows}),
            database_sha256=database_identity, database_fingerprint=meta.get('fingerprint'),
            music_input_signature=meta.get('music_input_signature'),
            source_mapping_manifest=meta.get('_source_mapping_manifest'),
            source_mapping_manifest_sha256=meta.get('_source_mapping_manifest_sha256'),
            declared_source_hashes=sum(r['sha256'] is not None for r in rows),
            source_audio_kinds=dict(Counter(r['source_audio_kind'] for r in rows)),
            native_sha256=sha256(native_path))}
    report = dict(completed=True, output=str(a.output), bytes=a.output.stat().st_size,
        index_sha256=sha256(a.output), database=str(a.database), database_sha256=database_identity,
        tracks=len(rows), duration_seconds=sum(r['duration'] for r in rows),
        source_bytes=sum(r['source_bytes'] for r in observed),
        all_source_hashes_verified=all(r['sha256'] is not None for r in rows),
        all_actual_source_hashes_pinned=True,
        declared_source_hashes=sum(r['sha256'] is not None for r in rows),
        all_source_frame_counts_verified=True, all_source_durations_verified=True,
        all_saved_id_sample_counts_verified=True, runtime_reader_verified=True,
        catalog_sha256=catalog_digest, source_manifest_sha256=sources.hexdigest(),
        elapsed_seconds=time.monotonic()-started, header=header,
        native=str(native_path), native_sha256=sha256(native_path), bindings=binding)
    write_json(bindings_path, binding); write_json(report_path, report)
    print(json.dumps(report, ensure_ascii=False, indent=2), flush=True)


if __name__ == '__main__':
    main()
