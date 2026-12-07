"""Recover capped landmarks for a bounded set of short police candidates."""
import math

from .fingerprint import HOP
from .spectral_templates import SHORT_SECONDS


def recover_short_candidates(lib, query, duration, chosen, seed_hits):
    """Use four uncapped hashes to seed a local, full-reference hash lookup.

    A common hash has no global posting list in the capped index. Its exact
    reference events still exist in the track index. They can supplement an
    independently retrieved seed without expanding the common hash globally.
    The normal six-hash, time-span, freshness and position gates still apply.
    These are nominations only; original PCM must confirm every candidate.
    """
    track_index = getattr(lib, 'track_postings', None)
    if track_index is None:
        return []
    frame = HOP/lib.cfg.rate
    examined, ranked = [], []
    for packed in chosen:
        n = packed >> 32
        d = (packed & ((1 << 32)-1))-(1 << 31)
        if any(old == n and abs(offset-d) <= 4 for old, offset in examined):
            continue
        if len({h for h, _ in seed_hits[packed]}) < 4:
            continue
        length = lib.tracks[n][2]
        position = d*frame+duration
        if not (0 < length < SHORT_SECONDS and 0 <= position <= length+.12):
            continue
        examined.append((n, d))
        pairs = track_index.reference_rows(n, max(0, d-1), math.ceil(d+duration/frame)+1)
        hits = {(int(h), int(t)) for rt, h in pairs for t in query.get(int(h), ())
                if abs(int(rt)-int(t)-d) <= 1}
        unique = {h for h, _ in hits}
        ends = {t+(h & 63) for h, t in hits
                if (t+(h & 63))*frame >= duration-lib.cfg.fresh}
        if (len(unique) >= lib.options.candidate_votes and len(ends) >= 2
                and (max(t for _, t in hits)-min(t for _, t in hits))*frame >= .5):
            score = sum(1+max(0., math.log1p(lib.cfg.max_postings/(1+int(lib.posting_index.counts[h]))))
                        /math.log1p(lib.cfg.max_postings) for h in unique)
            ranked.append(dict(n=n, d=d, hits=hits, count=len(unique), score=score,
                               position=position, age=max(0., duration-max(ends)*frame)))
        if len(examined) >= 4*lib.options.candidate_limit:
            break
    ranked.sort(key=lambda row: (row['score'], row['count']), reverse=True)
    return lib._limit_candidates(ranked)
