"""Bounded song presentation from confirmed game-recording timelines."""
import json
import re
from bisect import bisect_right
from dataclasses import replace
from .tracker import Tracker


_FINAL_PERIODS = re.compile(r'''[.。．]+(?=[\s.。．"'”’」』）)\]】》〉}»]*$)''')


def lyric_text(value):
    """Format lyric line endings without changing stored text or cue timing."""
    return '\n'.join(_FINAL_PERIODS.sub('', line).rstrip()
                     for line in str(value or '').splitlines())


class MusicTracker(Tracker):
    """Keep a confirmed song's clock across brief masking, with bounded expiry."""
    def __init__(self, cfg):
        super().__init__(replace(cfg, coast=5., track_memory=5.))
        self.silence_since = None

    def update(self, evidence, now, silent=False):
        old = self.line
        if silent:
            if self.silence_since is None:
                self.silence_since = now
            if now-self.silence_since < 1.5 and old.state == 'LOCKED' and now < old.expires:
                return old
        else:
            self.silence_since = None
        line = super().update(evidence, now, silent)
        # A single challenger is still being confirmed. Keep the current song
        # moving rather than blanking it between the two confirming windows.
        if line.state == 'SWITCHING' and old.state == 'LOCKED' and now < old.expires:
            self.line = old
        return self.line


def song_metadata(encoded):
    try:
        info = json.loads(encoded or '{}')
    except (ValueError, TypeError):
        return None
    if not isinstance(info, dict) or not isinstance(info.get('categories'), list) or 'music' not in info['categories']:
        return None
    title, artist = info.get('title'), info.get('artist', '')
    if not isinstance(title, str) or not title.strip() or not isinstance(artist, str):
        return None
    return dict(title=title.strip(), artist=artist.strip(), instrumental=info.get('instrumental') is True)


def song_snapshot(metadata, cues, line, duration, offset, now):
    if not metadata or line.state != 'LOCKED' or now >= line.expires:
        return None
    position = line.pos + now - line.stamp
    if not 0 <= position <= duration:
        return None
    at = position + offset
    deadline = min(line.expires, line.stamp + duration - line.pos)
    if deadline <= now:
        return None
    following = bisect_right(cues, at, key=lambda cue: cue[0])

    def has_text(i):
        return any((text or '').strip() for text in cues[i][2:4])

    current = next((i for i in range(following-1, -1, -1)
                    if at < cues[i][1] and has_text(i)), -1)
    # Align a break with the next verse, but leave current_index at -1 until
    # its actual start. Preserve the original IDs when skipping empty cues.
    center = current if current >= 0 else next(
        (i for i in range(following, len(cues)) if has_text(i)), None)
    stop = center if center is not None else following
    before = next((i for i in range(stop-1, -1, -1) if has_text(i)), None)
    # An intro or outro still has just one dim neighbor.
    after = None
    if center is not None and (current >= 0 or before is not None):
        after = next((i for i in range(center+1, len(cues)) if has_text(i)), None)
    indices = [i for i in (before, center, after) if i is not None]
    window = []
    for i in indices:
        a, b, original, translation, _ = cues[i]
        window.append(dict(index=i, start_seconds=a, end_seconds=b,
                           original=lyric_text(original), translation=lyric_text(translation)))
    return dict(metadata, audio_id=line.audio_id, current_index=current, cues=window,
                position_seconds=round(at, 3), playout_us=round(line.stamp*1_000_000),
                valid_until_us=round(deadline*1_000_000))


def presentation_key(music):
    if music is None:
        return None
    return (music['audio_id'], music['title'], music['artist'], music['instrumental'],
            music['current_index'], music['valid_until_us'],
            tuple((c['index'], c['start_seconds'], c['end_seconds'], c['original'], c['translation'])
                  for c in music['cues']))
