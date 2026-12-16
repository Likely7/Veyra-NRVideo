"""Choose story lyrics from positive audio evidence, without changing radio recognition."""
from collections import defaultdict
from dataclasses import dataclass, replace
import json
from math import isfinite
from pathlib import Path
from tempfile import NamedTemporaryFile

from .mission_song_probe import RATE as PROBE_RATE, SongProbe, bandlimited
from .music import song_metadata
from .resources import locale_candidates
from .tracker import Timeline
from .vendor.landmark import N_HOP


def _localized_cues(translations, language):
    # Match the same locales as the rest of the HUD. If only an unrelated
    # translation is installed, retain the timed original without that text.
    choices = {k.lower(): v for k, v in translations.items()}
    candidates = locale_candidates(language) if language != 'default' else []
    for candidate in [*candidates, 'default']:
        if candidate.lower() in choices:
            return tuple(map(tuple, choices[candidate.lower()]))
    source = next(iter(choices.values()), ())
    return tuple((a, b, original, '', speaker) for a, b, original, _, speaker in source)


def _rows(rows, duration, hop):
    if not rows or any(type(t) is not int or not 0 <= t * hop < duration
                       or type(h) is not int or not 0 <= h < 2**20 for t, h in rows):
        raise ValueError('invalid mission fingerprints')
    return rows


@dataclass(frozen=True)
class Recording:
    id: str
    duration: float
    cues: tuple = ()
    title: str = ''
    artist: str = ''


@dataclass(frozen=True)
class ScenePlayback:
    id: str
    origin: float
    position: float
    seen: float
    duration: float


@dataclass(frozen=True)
class LyricClock:
    id: str
    origin: float
    confirmed: float
    expires: float
    stable: bool
    skip_first: bool


class MissionLyrics:
    # Both types of proof use aligned landmarks. Continuations may use
    # landmarks shared with radio only while the confirmed edit clock holds.
    edit_votes = 16
    speech_votes = 12
    splice_votes = 12
    follow_votes = 8
    capture_gap = 2.5
    edit_memory = 3.5
    prediction_limit = 20.  # Maximum time with only weak, position-specific support.

    def __init__(self, config, language, document, library=None):
        self.rate = config.rate
        self.hop = N_HOP / config.rate
        if document.get('version') not in (1, 2) or document.get('fingerprint') != json.loads(config.signature()):
            raise ValueError('mission fingerprints use a different extractor')
        self.postings = defaultdict(list)
        self.edits = {}
        self.scenes = {}
        self.edit_scene = {}
        self.intro = {}
        self.shared_intro = {}
        self.alternatives = {}
        self.follow_probes = {}
        self.radio_alignment = {}
        self.radio_ids = {}
        self.radio_scenes = set()
        self.scene_cues = {}
        self.probes = {}
        self.probe_lyrics = {}
        self.splices = {}
        self.duration = {}

        def timeline(item, audio_id):
            # The selected music DB already implements locale and original-only fallback.
            if getattr(library, 'subtitle_db', None) is not None:
                rows = library.cues(audio_id)
                if rows:
                    return tuple(map(tuple, rows))
            if document['version'] == 1:
                return _localized_cues(item.get('cues', {}), language)
            return ()

        def add(key, rows, duration):
            self.duration[key] = duration
            for t, h in _rows(rows, duration, self.hop):
                self.postings[h].append((key, t))

        for item in document.get('edits', []):
            aid, duration = item['id'], float(item['duration'])
            cues = timeline(item, 'mission_edit_' + aid)
            if library is not None and not cues:
                raise ValueError(f'music language pack lacks story edit {aid}')
            if (not aid or aid in self.edits or not 0 < duration < 3600
                or any(not 0 <= a < b <= duration or not isinstance(src, str) or not isinstance(zh, str)
                       for a, b, src, zh, _ in cues)
                or any(left[0] > right[0] for left, right in zip(cues, cues[1:]))):
                raise ValueError('invalid mission recording')
            self.edits[aid] = Recording(aid, duration, cues, item['title'], item['artist'])
            # Some masters start with a pad before the audible song enters.
            self.intro[aid] = float(item.get('lead_in', 0))
            if not 0 <= self.intro[aid] < duration:
                raise ValueError('invalid mission lead-in')
            if item.get('follow_signature'):
                self.follow_probes[aid] = SongProbe(item['follow_signature'])
            if item.get('radio_alignment'):
                start, stop, offset = map(float, item['radio_alignment'])
                if not (0 <= start < stop <= duration and isfinite(offset)):
                    raise ValueError('invalid mission / radio alignment')
                self.radio_alignment[aid] = start, stop, offset
            add(('full', aid), item['fingerprints'], duration)
            if item['exclusive']:
                add(('exclusive', aid), item['exclusive'], duration)
            for index, pair in enumerate(item.get('splices', ())):
                left, right = pair
                add(('before', aid, index), left, duration)
                add(('after', aid, index), right, duration)
                self.splices.setdefault(aid, []).append(index)
        def add_pairs(kind, aid, takes):
            for i, take in enumerate(takes):
                if len(take) != 2:
                    raise ValueError('mission scene needs two cues')
                for j, phrase in enumerate(take):
                    duration = float(phrase['scene_end'])
                    if not 0 < duration <= 30:
                        raise ValueError('invalid mission cue length')
                    add((kind, aid, i, j), phrase['fingerprints'], duration)

        for item in document.get('scenes', []):
            aid = item['audio_id']
            if not aid or aid in self.scenes or not item['takes']:
                raise ValueError('invalid mission scene')
            edits = tuple(item.get('edit_ids', ()))
            if item.get('edit_id'):
                edits += (item['edit_id'],)
            for edit in edits:
                if edit not in self.edits or edit in self.edit_scene:
                    raise ValueError('unknown or ambiguous mission edit')
                self.edit_scene[edit] = aid
            self.scenes[aid] = edits
            self.radio_ids[aid] = item.get('radio_id', aid)
            if group := item.get('alternative_group'):
                self.alternatives[aid] = group
            if shared := item.get('shared_intro_until'):
                if len(edits) < 2 or not 0 < shared <= min(self.edits[k].duration for k in edits):
                    raise ValueError('invalid common intro')
                self.shared_intro[aid] = shared
            if item.get('allow_radio', True):
                self.radio_scenes.add(aid)
            elif not edits or item.get('song_signature'):
                raise ValueError('a dedicated timeline needs a mission edit')
            if lines := timeline(item, 'mission_scene_' + aid):
                if any(not 0 <= a < b or not isinstance(src, str) or not isinstance(zh, str)
                       for a,b,src,zh,_ in lines) or any(x[0] > y[0] for x,y in zip(lines,lines[1:])):
                    raise ValueError('invalid mission scene subtitles')
                self.scene_cues[aid] = lines
            if item.get('song_signature') is not None:
                self.probes[aid] = SongProbe(item['song_signature'])
            add_pairs('speech', aid, item['takes'])
            add_pairs('exit', aid, item.get('cancel_takes', ()))
        for aid in self.edits:
            if (aid not in self.edit_scene and ('exclusive', aid) not in self.duration
                    and aid not in self.splices):
                raise ValueError('mission recording needs distinguishing evidence')
        self.reset()

    @classmethod
    def load(cls, path, config, language, session_path=None, *, library=None):
        result = cls(config, language, json.loads(path.read_text('utf-8')), library)
        if library is not None:
            result.bind_music(library)
        if session_path:
            result.session_path = Path(session_path)
            result._restore_session()
        return result

    def bind_music(self, library):
        for aid in self.probes:
            if aid in library.by_id:
                n = library.by_id[aid]
                _, _, duration = library.tracks[n]
                row = library.db.execute('SELECT info FROM tracks WHERE n=?', (n,)).fetchone()
                if row and (metadata := song_metadata(row[0])):
                    self.probe_lyrics[aid] = metadata, library.cues(aid), duration

    def reset(self):
        self.edit = None  # (recording, capture time at start, last positive window)
        self.armed = {}
        self.last_cue = {}
        self.scene = None
        self.session_path = None
        self.saved_session = None
        self.reset_capture()

    def _restore_session(self):
        try:
            data = json.loads(self.session_path.read_text('utf-8'))
            if data.get('version') != 1:
                return
            for name in ('armed', 'last_cue'):
                values = data.get(name, {})
                setattr(self, name, {aid: float(values[aid]) for aid in self.scenes
                                     if aid in values and isfinite(float(values[aid]))})
            if (active := data.get('scene')) and active['id'] in self.scenes:
                scene = ScenePlayback(**active)
                if all(isfinite(x) for x in (scene.origin, scene.position, scene.seen, scene.duration)):
                    self.scene = scene
            if (edit := data.get('edit')) and edit[0] in self.edits and len(edit) == 3:
                if isfinite(edit[1]) and isfinite(edit[2]):
                    self.edit = tuple(edit)
            self.saved_session = data
        except (OSError, ValueError, AttributeError, TypeError, KeyError, IndexError):
            pass

    def persist(self):
        # The controller owns a private temp directory for this app
        # instance so switching languages survives a worker restart.
        if self.session_path is None:
            return
        s = self.scene
        active = (dict(id=s.id, origin=s.origin, position=s.position,
                       seen=s.seen, duration=s.duration) if s else None)
        state = dict(version=1, armed=dict(self.armed), last_cue=dict(self.last_cue),
                     scene=active, edit=list(self.edit) if self.edit else None)
        if state == self.saved_session:
            return
        old = self.saved_session or {}
        previous = old.get('scene')
        old_edit = old.get('edit')
        still_playing = ((active is previous is None)
                         or (active and previous and active['id'] == previous['id']
                             and abs(active['origin'] - previous['origin']) < .65
                             and abs(active['seen'] - previous['seen']) < 1.0))
        same_edit = ((self.edit is old_edit is None)
                     or (self.edit and old_edit and self.edit[0] == old_edit[0]
                         and abs(self.edit[1] - old_edit[1]) < .65
                         and abs(self.edit[2] - old_edit[2]) < 1.0))
        if (still_playing and same_edit and state['armed'] == old.get('armed', {})
                and state['last_cue'] == old.get('last_cue', {})):
            return
        temporary = None
        try:
            with NamedTemporaryFile(mode='w', encoding='utf-8', dir=self.session_path.parent,
                                    suffix='.tmp', delete=False) as output:
                temporary = Path(output.name)
                json.dump(state, output, allow_nan=False)
            temporary.replace(self.session_path)
            self.saved_session = state
        except OSError:
            # A temp directory failure must not take music recognition down.
            self.session_path = None
        finally:
            if temporary is not None:
                try:
                    temporary.unlink(missing_ok=True)
                except OSError:
                    pass

    def reset_capture(self):
        # Capture can pause or restart without restarting the app. Keep
        # completed scene cues and the selected occurrence in memory.
        self.last_end = None
        self.first = {}
        self.scene_clock = None
        self.scene_reacquire = True
        self.probe_pending = {}
        self.probe_line = None
        self.radio_shadow = None
        self.clock = None

    @property
    def waiting(self):
        return (self.scene is None and self.edit is None
                and (bool(self.armed) or any(k[0] == 'speech' for k in self.first)))

    def _hits(self, hashes, base, end, targets=None):
        offsets = defaultdict(lambda: defaultdict(set))
        # Ignore agreement made solely by old content in the sliding window.
        fresh_frame = (end - base - 1.5) / self.hop
        for t, h in hashes:
            t, h = int(t), int(h)
            fresh = t + (h & 63) >= fresh_frame
            for key, rt in self.postings.get(h, ()):
                if targets is not None:
                    # Only the expected reply may complete a scene pair.
                    # A matching exit still takes precedence over the song.
                    if key[0] == 'speech':
                        if key[3] != 1 or key[:3] not in self.first:
                            continue
                    elif key[0] == 'exit':
                        if key[1] not in self.armed:
                            continue
                    elif key[0] != 'full' or key[1] not in targets:
                        continue
                if fresh or key[0] == 'before':
                    offsets[key][t - rt].add(h)
        return offsets

    def _best(self, offsets, base, key, votes, origin=None):
        by_frame = offsets.get(key)
        if not by_frame:
            return None
        best = None
        for frame in by_frame:
            start = base + frame * self.hop
            if origin is not None and abs(start - origin) > .14:
                continue
            count = len(by_frame[frame] | by_frame.get(frame - 1, set()) |
                        by_frame.get(frame + 1, set()))
            if count >= votes and (best is None or count > best[0]):
                best = count, start
        return best

    def _scene_events(self, hits, base, end):
        events = []
        for key, length in self.duration.items():
            if key[0] not in ('speech', 'exit') or key not in hits:
                continue
            found = self._best(hits, base, key, self.speech_votes)
            if not found:
                continue
            ending = found[1] + length
            kind, aid, take, phrase = key
            pair = kind, aid, take
            if phrase == 0:
                self.first[pair] = ending
            elif pair in self.first and abs(self.first[pair] - ending) <= .18:
                events.append((ending, kind == 'exit', aid))
        self.first = {k: t for k, t in self.first.items() if end - t <= 3.}
        for ending, cancel, aid in sorted(events):
            if cancel:
                # A later scene invalidates only the unused cue for this song.
                # Never stop an established playback or a different pending song.
                if aid in self.armed and ending >= self.armed[aid]:
                    del self.armed[aid]
                    self.probe_pending.pop(aid, None)
                    self.last_cue[aid] = ending
            elif ending > self.last_cue.get(aid, float('-inf')) + .3:
                if ((self.scene and self.scene.id == aid)
                        or (self.edit and self.edit_scene.get(self.edit[0]) == aid
                            and end < self.edit[1] + self.edits[self.edit[0]].duration)):
                    continue
                # An identified ending supersedes a pending, mutually
                # exclusive ending. Keep unrelated songs and active music.
                if aid in self.alternatives:
                    for other in tuple(self.armed):
                        if (other != aid and self.alternatives.get(other) == self.alternatives[aid]
                                and self.armed[other] <= ending):
                            del self.armed[other]
                            self.probe_pending.pop(other, None)
                self.armed[aid] = self.last_cue[aid] = ending

    def _follow_edit(self, hits, base, end, radio, pcm):
        aid, origin, seen = self.edit
        if end >= origin + self.edits[aid].duration:
            self.edit = None
            return
        owner = self.edit_scene.get(aid)
        if owner in self.shared_intro and end - origin >= self.shared_intro[owner]:
            # Resolve a short vs long outro on the already confirmed clock.
            # A repeated chorus at a different offset cannot select a take.
            candidates = []
            for k in self.scenes[owner]:
                if end - origin >= self.edits[k].duration:
                    continue
                hit = self._best(hits, base, ('full', k), self.follow_votes, origin)
                if hit:
                    candidates.append((hit[0], k))
            candidates.sort(reverse=True)
            if candidates and (len(candidates) == 1 or candidates[0][0] >= 1.5 * candidates[1][0]):
                aid = candidates[0][1]
        observed = self._best(hits, base, ('full', aid), self.follow_votes, origin)
        if observed:
            self.edit = aid, observed[1], end
            return
        if (aid in self.radio_alignment and radio.audio_id == owner and radio.stamp == end
                and radio.state == 'LOCKED' and end < radio.expires):
            start, stop, offset = self.radio_alignment[aid]
            if start <= end - origin < stop and abs(radio.stamp - radio.pos + offset - origin) < .35:
                self.edit = aid, origin, end
                return
        if aid in self.follow_probes and pcm is not None and len(pcm) >= self.rate * 2.1:
            query = bandlimited(pcm[-round(2.2*self.rate):], self.rate)
            stamp = end - len(query)/PROBE_RATE
            aligned = self.follow_probes[aid].match(query, stamp, origin - .15, origin)
            if aligned is not None and abs(aligned - origin) < .14:
                self.edit = aid, aligned, end

    def step(self, hashes, base, end, radio, duration, pcm=None, *, focused=False):
        if focused and not self.waiting:
            return
        if pcm is not None and len(pcm) >= self.rate and not pcm[-self.rate:].any():
            self.reset_capture()
            return
        if self.last_end is not None and not 0 < end - self.last_end <= self.capture_gap:
            self.reset_capture()
        self.last_end = end
        targets = ({k for song in self.armed for k in self.scenes[song]}
                   if focused else None)
        hits = self._hits(hashes, base, end, targets)
        self._scene_events(hits, base, end)
        winners = []
        for aid in (sorted(targets) if focused else self.edits):
            item = self.edits[aid]
            found = None if focused else self._best(hits, base, ('exclusive', aid), self.edit_votes)
            # Shared recordings can establish a mission clock only after a
            # positive scene cue and only for a new occurrence of this edit.
            cue = self.armed.get(self.edit_scene.get(aid))
            if cue is not None:
                aligned = self._best(hits, base, ('full', aid), self.speech_votes)
                # Repeated beats can falsely place shared music inside the
                # pre-roll. Distinctive sounds in that lead-in remain valid.
                if (aligned and cue - .18 <= aligned[1] + self.intro[aid] <= end
                        and (not found or aligned[0] > found[0])):
                    found = aligned
            for i in (() if focused else self.splices.get(aid, ())):
                after = self._best(hits, base, ('after', aid, i), self.splice_votes)
                if after and (found is None or after[0] > found[0]):
                    before = self._best(hits, base, ('before', aid, i), self.splice_votes, after[1])
                    if before:
                        found = after
            if found and 0 <= end - found[1] <= item.duration:
                winners.append((*found, aid))
        winners.sort(reverse=True)
        # Two endings may have the same first minutes and diverge at the
        # outro. Only collapse a tie on the designated common time axis.
        if len(winners) > 1:
            _, first_origin, first_id = winners[0]
            owner = self.edit_scene.get(first_id)
            if (owner in self.shared_intro and end - first_origin < self.shared_intro[owner]
                    and all(self.edit_scene.get(k) == owner and abs(o - first_origin) < .14
                            for _, o, k in winners)):
                winners = [min(winners, key=lambda w: self.scenes[owner].index(w[2]))]
        new_edit = False
        if winners and (len(winners) == 1 or winners[0][0] >= 1.25 * winners[1][0]):
            _, origin, aid = winners[0]
            new_edit = self.edit is None or self.edit[0] != aid or abs(origin - self.edit[1]) >= .65
            self.edit = aid, origin, end
        elif self.edit:
            self._follow_edit(hits, base, end, radio, pcm)

        if new_edit:
            # The special edit is already playing. Consume its scene cue
            # here instead of leaving it armed for a later radio occurrence.
            if (song := self.edit_scene.get(self.edit[0])) is not None:
                cue_end = self.armed.get(song)
                if cue_end is not None and cue_end <= end + .18:
                    del self.armed[song]
                    self.probe_pending.pop(song, None)
                if self.scene is not None and self.scene.id == song:
                    self.scene = None
        scoped = self._probe_song(pcm, end)
        if scoped:
            self.probe_line = scoped
            self._follow_scene(scoped, self.probe_lyrics[scoped.audio_id][2], end, verified_probe=True)
        elif not focused and (self.probe_line is None or end >= self.probe_line.expires):
            self._follow_scene(radio, duration, end)
        self._advance_clock(end, radio, pcm)
        # The ordinary tracker coasts briefly beyond a cut. Silence only
        # that identified occurrence on publication, not the tracker itself.
        if not self.shadows(radio, end):
            self.radio_shadow = None
        if self.edit and radio.state == 'LOCKED' and end < radio.expires:
            edit, origin, seen = self.edit
            owner = self.edit_scene.get(edit)
            if (radio.audio_id == self.radio_ids.get(owner) and end - seen < self.edit_memory
                    and origin <= end < origin + self.edits[edit].duration):
                self.radio_shadow = (radio.audio_id, radio.stamp - radio.pos)

    def shadows(self, radio, now):
        return (self.radio_shadow is not None and radio.state == 'LOCKED' and now < radio.expires
                and radio.audio_id == self.radio_shadow[0]
                and abs(radio.stamp - radio.pos - self.radio_shadow[1]) < .65)

    def _probe_song(self, pcm, now):
        if pcm is None or len(pcm) < self.rate * 2.1:
            return None
        targets = set(self.armed)
        if self.scene:
            targets.add(self.scene.id)
        targets.intersection_update(self.probe_lyrics)
        if not targets:
            return None
        query = bandlimited(pcm[-round(2.2*self.rate):], self.rate)
        start = now - len(query)/PROBE_RATE
        for aid in sorted(targets):
            s = self.scene if self.scene and self.scene.id == aid else None
            cue = self.armed.get(aid, self.last_cue.get(aid, -1e9))
            probe = self.probes[aid]
            origin = probe.match(query, start, cue-.18, s.origin if s else None) if s else None
            if origin is None:
                found = probe.match(query, start, cue-.18)
                if found is None:
                    continue
                previous = self.probe_pending.get(aid)
                self.probe_pending[aid] = found, now
                if previous is None or now-previous[1] > 3. or abs(found-previous[0]) > .075:
                    continue
                origin = found
                # Two agreeing probes can rebase a continuing edit even
                # when the original song clock skipped within the same take.
                if s:
                    self.scene_reacquire = True
            else:
                self.probe_pending.pop(aid, None)
            duration = self.probe_lyrics[aid][2]
            position = now-origin
            if s and abs(origin-s.origin) >= .65:
                if not max(5.,s.position-6.) <= position <= s.position+max(1.25,now-s.seen+.65):
                    continue  # A repeated motif at a different offset isn't a replay.
            if 0 <= position <= duration:
                return Timeline('LOCKED', aid, position, now, min(now+5.,origin+duration+.03))
        # Do not carry a previously selected edit into a later play after
        # its projected end. Missing samples by themselves are not an end.
        if self.scene and now >= self.scene.origin + self.scene.duration and (
                self.scene.position >= self.scene.duration - 12.):
            self.scene = self.probe_line = None
        return None

    def _follow_scene(self, radio, duration, now, *, verified_probe=False):
        self.scene_clock = None
        s = self.scene
        if radio.state != 'LOCKED' or now >= radio.expires:
            self.scene_reacquire = True
            return

        aid = radio.audio_id
        origin = radio.stamp - radio.pos
        position = now - origin
        if s and aid == s.id:
            same_clock = abs(origin - s.origin) < .65
            # A pause/restart of PCM can move the clock without replaying
            # the track. Resume near the last position; a new intro falls
            # below it and must earn a fresh mission cue.
            resumed = (self.scene_reacquire and position >= max(0., s.position - .65)
                       and position <= s.position + max(1.25, now - s.seen + .65))
            # A verified in-track cut can repeat a few seconds of music;
            # a fresh intro still belongs to a new occurrence.
            cut = (verified_probe and position >= max(5., s.position - 6.)
                   and position <= s.position + max(1.25, now - s.seen + .65)
                   and s.position < s.duration - 1.5)
            if same_clock or resumed or cut:
                if position >= duration:
                    self.scene = None
                else:
                    self.scene = ScenePlayback(aid, origin, position, now, duration)
                    self.scene_clock = origin
                self.scene_reacquire = False
                return
            if verified_probe:
                return
            self.scene = None
        elif s and s.position >= s.duration - 1.5:
            self.scene = None

        cue = self.armed.get(aid)
        if aid in self.radio_scenes and cue is not None and origin >= cue - .18 and 0 <= position < duration:
            self.scene = ScenePlayback(aid, origin, position, now, duration)
            self.scene_clock = origin
            self.scene_reacquire = False
            del self.armed[aid]

    def _advance_clock(self, now, radio, pcm):
        # Only actual observations may start a projection. Neither a coasting
        # radio match nor publishing the previous lyric counts as an update.
        clock = self.clock
        if self.edit:
            aid, origin, seen = self.edit
            item = self.edits[aid]
            lyrics, duration = item.cues, item.duration
            owner = self.radio_ids.get(self.edit_scene.get(aid))
            probe = self.follow_probes.get(aid)
        elif self.scene and self.scene.id in self.probe_lyrics:
            s = self.scene
            aid, origin, seen = s.id, s.origin, s.seen
            _, lyrics, duration = self.probe_lyrics[aid]
            lyrics = self.scene_cues.get(aid, lyrics)
            owner, probe = aid, self.probes[aid]
            if not (self.probe_line and self.probe_line.stamp == now):
                seen = min(seen, radio.stamp)
        else:
            self.clock = None
            return

        same = clock is not None and clock.id == aid and abs(clock.origin - origin) < .14
        if seen == now:
            stable = same and 0 < now - clock.confirmed <= self.prediction_limit
            if stable:
                # Dampen frame quantization. A real edit or seek gets its own clock.
                origin = clock.origin + .35 * (origin - clock.origin)
            skip = (clock.skip_first if same else len(lyrics) > 1 and
                    lyrics[0][0] <= now - origin and lyrics[0][1] - (now - origin) < .75)
            clock = LyricClock(aid, origin, now, now + self.edit_memory, stable, skip)
        elif not same or now >= origin + duration or (
                radio.state == 'LOCKED' and now < radio.expires and radio.stamp > clock.confirmed
                and (radio.audio_id != owner or (self.scene and abs(radio.stamp - radio.pos - origin) >= .65))):
            self.clock = None
            return
        else:
            # A faint backing track can support the exact expected position,
            # but cannot select a song, shift it, or indefinitely renew a lock.
            if (not clock.stable or now - clock.confirmed >= self.prediction_limit or probe is None
                    or pcm is None or len(pcm) < self.rate * 2.1):
                return
            query = bandlimited(pcm[-round(2.2 * self.rate):], self.rate)
            if not probe.supports(query, now - len(query) / PROBE_RATE, clock.origin):
                return

        if clock.stable:
            until = clock.origin + self._predict_until(lyrics, now - clock.origin, not self.edit)
            clock = replace(clock, expires=min(until, clock.confirmed + self.prediction_limit,
                                               clock.origin + duration))
        self.clock = clock

    @staticmethod
    def _predict_until(lyrics, position, shared):
        # Finish a line already in progress. Near a boundary, carry through
        # the following line as well. Never fill the gaps between lyrics.
        until = position + 2.5
        last_stop = 0.
        for start, stop, *_ in lyrics:
            if stop <= position:
                last_stop = stop
                continue
            if start <= position and stop - start > 3.5 and stop - position > 1.5:
                return min(position + 6., stop)
            # The game can suspend a shared radio track during a vocal break.
            if shared and last_stop and start > position and start - last_stop > 1.5:
                return min(until, start)
            if start <= until < stop:
                return min(position + 6., stop)
            if start > until:
                break
            last_stop = stop
        return until

    def presentation(self, radio, metadata, cues, duration, now):
        clock = self.clock
        if clock and clock.origin <= now < clock.expires:
            aid = clock.id
            if aid in self.edits:
                item = self.edits[aid]
                metadata = dict(title=item.title, artist=item.artist, instrumental=False)
                cues, duration = item.cues, item.duration
            else:
                metadata, cues, duration = self.probe_lyrics[aid]
                cues = self.scene_cues.get(aid, cues)
            if clock.skip_first:
                # Keep original indices and timings. Never flash the tail of a
                # first line that is already over or too short to read.
                cues = ((cues[0][0], cues[0][1], '', '', ''), *cues[1:])
            line = Timeline('LOCKED', f'mission:{aid}', 0, clock.origin, clock.expires)
            return dict(metadata, lyrics_source='mission'), cues, line, duration
        if (self.scene and self.scene.id not in self.probe_lyrics and self.scene.id == radio.audio_id
                and self.scene_clock is not None and metadata):
            return dict(metadata, lyrics_source='mission'), self.scene_cues.get(radio.audio_id, cues), replace(
                radio, audio_id=f'mission:{radio.audio_id}'), duration
        return None
