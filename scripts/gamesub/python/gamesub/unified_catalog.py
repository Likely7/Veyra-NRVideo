"""Store hot police reference numbers and durations without a Python row per track."""

from array import array
from bisect import bisect_left
from collections.abc import Mapping
from functools import lru_cache, partial


class UnifiedCatalog:
    def __init__(self, db):
        self.db = db
        self.count, self.first, last = db.execute(
            'SELECT count(*),min(n),max(n) FROM tracks').fetchone()
        dense = self.count == 0 or last-self.first+1 == self.count
        self.numbers = None if dense else array('q')
        self.durations = array('d')
        self.representatives = array('q')
        if db.execute('SELECT count(*) FROM reference_sources').fetchone()[0] != self.count:
            raise ValueError('Unified reference identity coverage differs from tracks')
        for n, aid, duration, source, public, variant, collision in db.execute(
                'SELECT t.n,t.id,t.duration,r.source_asset_id,r.canonical_source_id,r.variant,c.n '
                'FROM tracks AS t LEFT JOIN reference_sources AS r ON r.n=t.n '
                'LEFT JOIN tracks AS c ON c.id=r.canonical_source_id ORDER BY t.n'):
            if not source or not public or not variant:
                raise ValueError('Invalid unified reference identity')
            if aid != variant+':'+source:
                raise ValueError('Internal reference ID differs from its source/variant')
            if collision is not None:
                raise ValueError('Public identity collides with an internal reference ID')
            if self.numbers is not None:
                self.numbers.append(n)
            self.durations.append(duration)
            self.representatives.append(n)
        # Group by the same first numbered reference as the original by_id.setdefault.
        for n, rep in db.execute(
                'SELECT r.n,groups.first_n FROM reference_sources AS r '
                'JOIN (SELECT canonical_source_id,min(n) AS first_n FROM reference_sources '
                'GROUP BY canonical_source_id HAVING count(*)>1) AS groups '
                'ON r.canonical_source_id=groups.canonical_source_id'):
            self.representatives[self._position(n)] = rep
        # These caches belong to this resource, not to all instances of the class.
        self.track = lru_cache(maxsize=4096)(partial(self._track, db))
        self.identity = lru_cache(maxsize=4096)(partial(self._identity, db))
        self.number = lru_cache(maxsize=8192)(partial(self._number, db))

    def views(self):
        # The views reference the catalog; the catalog does not hold the views.
        return _Tracks(self), _TrackIds(self), _Identities(self)

    def _position(self, n):
        if self.numbers is None:
            if self.count and 0 <= (pos := n-self.first) < self.count:
                return pos
        else:
            pos = bisect_left(self.numbers, n)
            if pos < self.count and self.numbers[pos] == n:
                return pos
        raise KeyError(n)

    def duration(self, n):
        return self.durations[self._position(n)]

    def representative(self, n):
        return self.representatives[self._position(n)]

    @staticmethod
    def _track(db, n):
        row = db.execute('SELECT id,title,duration FROM tracks WHERE n=?', (int(n),)).fetchone()
        if row is None:
            raise KeyError(n)
        return row

    @staticmethod
    def _identity(db, n):
        row = db.execute('SELECT canonical_source_id,variant FROM reference_sources WHERE n=?',
                         (int(n),)).fetchone()
        if row is None:
            raise KeyError(n)
        return row

    @staticmethod
    def _number(db, aid):
        row = db.execute('SELECT n FROM tracks WHERE id=?', (aid,)).fetchone()
        if row is None:
            row = db.execute('SELECT n FROM reference_sources WHERE canonical_source_id=? ORDER BY n LIMIT 1',
                             (aid,)).fetchone()
        return row[0] if row is not None else None

    def close(self):
        self.track.cache_clear()
        self.identity.cache_clear()
        self.number.cache_clear()


class _Tracks(Mapping):
    def __init__(self, catalog):
        self.catalog = catalog

    def __len__(self):
        return self.catalog.count

    def __iter__(self):
        cat = self.catalog
        if cat.numbers is not None:
            return iter(cat.numbers)
        first = cat.first if cat.count else 0
        return iter(range(first, first+cat.count))

    def __getitem__(self, n):
        return self.catalog.track(n)

    def items(self):
        # Full metadata validation streams rows without warming the live cache.
        for n, aid, title, duration in self.catalog.db.execute(
                'SELECT n,id,title,duration FROM tracks ORDER BY n'):
            yield n, (aid, title, duration)

    def duration_items(self):
        return zip(self, self.catalog.durations)


class _TrackIds:
    def __init__(self, catalog):
        self.catalog = catalog

    def get(self, aid, default=None):
        n = self.catalog.number(aid)
        return n if n is not None else default

    def __contains__(self, aid):
        return self.catalog.number(aid) is not None

    def __getitem__(self, aid):
        n = self.catalog.number(aid)
        if n is None:
            raise KeyError(aid)
        return n


class _Identities(Mapping):
    def __init__(self, catalog):
        self.catalog = catalog

    def __len__(self):
        return self.catalog.count

    def __iter__(self):
        return iter(_Tracks(self.catalog))

    def __getitem__(self, n):
        return self.catalog.identity(n)
