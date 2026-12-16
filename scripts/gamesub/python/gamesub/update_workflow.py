"""Shared decisions and write coordination for LocalizationPlus data updates."""
from contextlib import closing, contextmanager
from heapq import heappop, heappush
import hashlib
import json
from pathlib import Path
import sqlite3

from .prepare_resources import plain
from .update_assets import need

CACHE_DIR = '.updates'
RECOGNITION_WORK = 'recognition-work'


def select_assets(current, target, patches, baseline=None, *, allow_chain=True, force_full=False):
    """Pick the least download bytes; prefer a full baseline on ties."""
    if force_full:
        return [baseline] if baseline is not None else []
    if current == target:
        return []
    by_start = {}
    for asset in patches:
        if allow_chain or asset['to_revision'] == target:
            by_start.setdefault(asset['from_revision'], []).append(asset)
    ceiling = baseline['bytes'] if baseline is not None else float('inf')
    costs, previous = {current: 0}, {}
    # The serial tie breaker keeps opaque audio revisions and integer subtitle
    # revisions unordered under the common interface.
    queue = [(0, 0, current)]
    serial = 0
    while queue:
        cost, _, version = heappop(queue)
        if cost != costs[version]:
            continue
        if version == target:
            chain = []
            while version != current:
                asset = previous[version]
                chain.append(asset)
                version = asset['from_revision']
            return chain[::-1]
        for asset in by_start.get(version, ()):
            after = asset['to_revision']
            candidate = cost + asset['bytes']
            if candidate < costs.get(after, ceiling):
                previous[after] = asset
                costs[after] = candidate
                serial += 1
                heappush(queue, (candidate, serial, after))
    return [baseline] if baseline is not None else []


def selection(scope, current, target, assets, *, fallback=None):
    """Fingerprint the selection, including a permitted recovery download."""
    data = [scope, current, target, assets, fallback]
    raw = json.dumps(data, ensure_ascii=False, sort_keys=True, separators=(',', ':')).encode('utf-8')
    return hashlib.sha256(raw).hexdigest()


@contextmanager
def install_guard(recognition_root):
    """Serialize audio and subtitle writes against the same active manifest."""
    root = plain(Path(recognition_root).absolute(), directory=True)
    store = root/CACHE_DIR
    store.mkdir(exist_ok=True)
    plain(store, directory=True)
    lock = store/'update-lock.sqlite'
    if lock.exists() or lock.is_symlink():
        plain(lock)
    with closing(sqlite3.connect(lock, timeout=2)) as connection, connection:
        try:
            connection.execute('BEGIN IMMEDIATE')
        except sqlite3.OperationalError as exc:
            if exc.sqlite_errorcode == sqlite3.SQLITE_BUSY:
                raise ValueError('A LocalizationPlus data update is already running') from exc
            raise
        yield store


def assert_selection(expected, observed):
    need(expected is None or expected == observed, 'Data update choice changed; check again before installing')
