"""Build a compact download from a planned Veyra-LocalizationPlus resource set."""
import json
from pathlib import Path
import shutil
import zlib

from gamesub.prepare_resources import (
    BLOCK_TRACKS, CANDIDATE, COPIED, DELTA, DISTRIBUTION, POSTING_FILES,
    PREFIXES, RECIPE, RECORD, REQUEST, RESOURCE_MANIFEST, SQLITE_FILES, TRACK,
    block_ranges, file_spec, token,
)


def write_distribution(document, sources, stage):
    """Return the set of ordinary files replaced by the distribution payload."""
    import numpy as np

    prefixes = [row['track_index'].removesuffix(TRACK[0])
                for row in document['resources'] if row.get('track_index')]
    if not prefixes or len(set(prefixes)) != len(prefixes) or set(prefixes) - set(PREFIXES):
        raise ValueError('Compact distribution requires the packaged police/NPC track indexes')
    payload = stage/DISTRIBUTION
    payload.mkdir()
    recipe = dict(version=1, block_tracks=BLOCK_TRACKS, postings={}, sqlite={})
    removed = set()
    for prefix in prefixes:
        paths = {name: sources[Path(prefix+name)] for name in POSTING_FILES}
        removed.update(Path(prefix+name) for name in POSTING_FILES)
        blob = payload/(prefix+DELTA)
        blob.parent.mkdir(parents=True, exist_ok=True)
        for name in COPIED:
            shutil.copyfile(paths[name], payload/(prefix+name))
        track = np.load(paths[TRACK[2]], mmap_mode='r', allow_pickle=False)
        offsets = np.load(paths[TRACK[1]], mmap_mode='r', allow_pickle=False)
        if (track.dtype != np.dtype('<u4') or offsets.dtype != np.dtype('<u4')
                or offsets.ndim != 1 or track.ndim != 1 or len(offsets) < 2
                or offsets[0] != 0 or offsets[-1] != len(track) or np.any(offsets[1:] < offsets[:-1])):
            raise ValueError(f'Unsupported compact distribution track index: {prefix}')
        with blob.open('xb') as out:
            for first, end, lo, hi in block_ranges(offsets):
                d = track[lo:hi].copy()
                if len(d):
                    d[1:] -= track[lo:hi-1]
                    starts = offsets[first:end].astype(np.int64)-lo
                    starts = starts[starts < len(d)]
                    d[starts] = track[lo+starts]
                coded = zlib.compress(d.view('u1').reshape(-1, 4).T.tobytes(), 6)
                out.write(RECORD.pack(len(coded)))
                out.write(coded)
        recipe['postings'][prefix] = dict(blob=file_spec(blob), files={k:file_spec(v) for k,v in paths.items()})
    for name in SQLITE_FILES:
        key = Path(name)
        if key not in sources:
            continue
        import zstandard
        blob = payload/(name+'.zst')
        blob.parent.mkdir(parents=True, exist_ok=True)
        with sources[key].open('rb') as source, blob.open('xb') as out:
            zstandard.ZstdCompressor(level=19).copy_stream(source, out, size=sources[key].stat().st_size)
        removed.add(key)
        recipe['sqlite'][name] = dict(blob=file_spec(blob), file=file_spec(sources[key]))
    manifest = payload/RESOURCE_MANIFEST
    manifest.write_text(json.dumps(document, ensure_ascii=False, indent=2)+'\n', encoding='utf-8')
    recipe['manifest'] = file_spec(manifest)
    raw = (json.dumps(recipe, indent=2)+'\n').encode('utf-8')
    (payload/RECIPE).write_bytes(raw)
    (stage/REQUEST).write_bytes(token(raw))
    return removed
