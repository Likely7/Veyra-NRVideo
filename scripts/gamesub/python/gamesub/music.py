"""Bounded song presentation from confirmed game-recording timelines."""
import json
import re
from dataclasses import replace
from .tracker import Tracker


_FINAL_PERIODS = re.compile(r'''[.。．]+(?=[\s.。．"'”’」』）)\]】》〉}»]*$)''')
_LYRIC_GAP_GRACE = .4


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
    # Bridge short inter-line gaps, but never leave an expired line on screen
    # during an instrumental passage or while the DJ speaks. The track clock
    # and metadata remain valid independently of the current lyric.
    current = next((i for i in range(len(cues)-1, -1, -1)
                    if cues[i][0] <= at < cues[i][1]+_LYRIC_GAP_GRACE), -1)
    deadline = min(line.expires, line.stamp + duration - line.pos)
    if deadline <= now:
        return None
    window = []
    if current >= 0:
        for i in range(max(0, current-1), min(len(cues), current+2)):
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
