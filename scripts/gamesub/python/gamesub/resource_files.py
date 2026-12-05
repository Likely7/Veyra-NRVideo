"""Paths for a legacy resource directory or a flat bundle's manifest file."""
from pathlib import Path

POSTING_FILES = ('index.json', 'counts.npy', 'offsets.npy', 'packed.npy')
TRACK_POSTING_FILES = ('index.json', 'offsets.npy', 'packed.npy')
TEMPLATE_FILES = ('templates.json', 'entries.npy', 'packets.bin')


def bundle_paths(path, names):
    path = Path(path)
    if path.is_dir():
        return {name: path / name for name in names}
    marker = '.' + names[0]
    if not path.name.endswith(marker) or path.name == marker:
        raise ValueError(f'Expected a resource directory or a *{marker} file: {path}')
    prefix = path.name[:-len(names[0])]
    return {name: path.with_name(prefix + name) for name in names}
