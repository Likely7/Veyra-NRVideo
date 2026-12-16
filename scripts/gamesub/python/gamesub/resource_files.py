"""Paths for a legacy resource directory or a flat bundle's manifest file."""
from contextlib import contextmanager
from pathlib import Path

POSTING_FILES = ('index.json', 'counts.npy', 'offsets.npy', 'packed.npy')
TRACK_POSTING_FILES = ('index.json', 'offsets.npy', 'packed.npy')
TEMPLATE_FILES = ('templates.json', 'entries.npy', 'packets.bin')

# Prefixes used by the full pack and the file inventory shared with deltas.
RESOURCE_BUNDLES = {
    'index': ('postings', POSTING_FILES),
    'track_index': ('track-postings', TRACK_POSTING_FILES),
    'templates': ('dct', TEMPLATE_FILES),
    'spectral_templates': ('spectral', TEMPLATE_FILES),
}

# A resource may carry these alongside its primary database and posting bundles.
RESOURCE_SIDECARS = {
    'config': 'engine.json',
    'mission_lyrics': 'mission-lyrics.json',
    'conversations': 'conversations.json',
    'police_metadata': 'police-metadata.sqlite',
    'police_reset_audio': 'reset-audio.sqlite',
}


def bundle_paths(path, names):
    path = Path(path)
    if path.is_dir():
        return {name: path / name for name in names}
    marker = '.' + names[0]
    if not path.name.endswith(marker) or path.name == marker:
        raise ValueError(f'Expected a resource directory or a *{marker} file: {path}')
    prefix = path.name[:-len(names[0])]
    return {name: path.with_name(prefix + name) for name in names}


@contextmanager
def mapped(mapping):
    """Release an exclusively owned NumPy mapping before renaming its directory.

    Use only when the caller owns the mapping and no views survive the block.
    On Windows an exception traceback can otherwise hold the file open.
    """
    try:
        yield mapping
    finally:
        mapping._mmap.close()
