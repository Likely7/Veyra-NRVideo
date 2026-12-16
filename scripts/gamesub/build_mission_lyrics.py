#!/usr/bin/env python3
"""Build story recognition data from local recordings or strip a legacy bilingual bank."""
import argparse
import json
from pathlib import Path
import subprocess
import sys

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent / 'python'))

from gamesub.config import Config
from gamesub.mission_lyrics import MissionLyrics
from gamesub.mission_song_probe import encode as encode_song
from gamesub.vendor.landmark import Analyzer, N_HOP, landmarks2hashes


def build(spec_path, cfg):
    spec = json.loads(spec_path.read_text('utf-8'))
    analyzer = Analyzer(cfg.density)
    source = spec_path.parent

    def decode(path):
        return np.frombuffer(subprocess.check_output([
            'ffmpeg', '-v', 'error', '-i', str(source / path), '-ac', '1',
            '-ar', str(cfg.rate), '-f', 'f32le', 'pipe:1'
        ]), '<f4')

    def hashes(x):
        return landmarks2hashes(analyzer.peaks2landmarks(analyzer.find_peaks(x, cfg.rate)))

    def blocking(x):
        # Vary the FFT alignment. A hash that occurs in a control recording
        # on another sample grid is still ineligible as edit-only evidence.
        return set().union(*(set(hashes(x[i:])[:, 1]) for i in range(0, N_HOP, N_HOP // 8)))

    def edit_hashes(x):
        grids = []
        for shift in range(0, N_HOP, N_HOP // 4):
            rows = hashes(x[shift:])
            rows[:, 0] += round(shift / N_HOP)
            grids.append(rows)
        return np.unique(np.concatenate(grids), axis=0)

    edits, scenes = [], []
    for group in spec.get('edits', []):
        radio = set() if group.get('mission_only') else blocking(decode(group['radio']))
        takes = [(take, decode(take['file'])) for take in group['takes']]
        blockers = [blocking(x) for _, x in takes]
        for i, (take, x) in enumerate(takes):
            rows = edit_hashes(x)
            denied = radio.union(*(hs for j, hs in enumerate(blockers) if j != i))
            exclusive = [] if take.get('scene_only') else [
                [int(t), int(h)] for t, h in rows if h not in denied]
            def part(a, b):
                start, stop = a * cfg.rate / N_HOP, b * cfg.rate / N_HOP
                return rows[(rows[:, 0] >= start) & (rows[:, 0] + (rows[:, 1] & 63) < stop)].tolist()
            splices = [[part(*span) for span in pair] for pair in take.get('splices', ())]
            edits.append(dict(id=take['id'], title=group['title'], artist=group['artist'],
                              duration=len(x) / cfg.rate, fingerprints=rows.tolist(),
                              lead_in=take.get('lead_in', 0),
                              radio_alignment=take.get('radio_alignment'),
                              follow_signature=encode_song(x, cfg.rate) if take.get('follow_signature') else None,
                              exclusive=exclusive, splices=splices))

    def pairs(sources):
        takes = []
        for take in sources:
            x = decode(take['file'])
            # Keep both phrases on a common scene clock; the second must
            # arrive in its known place relative to the first.
            stop = round(take['end'] * cfg.rate)
            parts = []
            for a, b in take['phrases']:
                start = round(round(a * cfg.rate) / N_HOP) * N_HOP
                rows = hashes(x[start:min(stop, round(b * cfg.rate))])
                rows[:, 0] += start // N_HOP
                parts.append(dict(scene_end=stop / cfg.rate, fingerprints=rows.tolist()))
            takes.append(parts)
        return takes

    for scene in spec.get('scenes', []):
        song = scene.get('song_reference')
        scenes.append(dict(audio_id=scene['audio_id'], takes=pairs(scene['takes']),
                           cancel_takes=pairs(scene.get('cancel_takes', ())),
                           radio_id=scene.get('radio_id', scene['audio_id']),
                           shared_intro_until=scene.get('shared_intro_until'),
                           alternative_group=scene.get('alternative_group'),
                           edit_id=scene.get('edit_id'), edit_ids=scene.get('edit_ids', []),
                           allow_radio=scene.get('allow_radio', True),
                           song_signature=encode_song(decode(song), cfg.rate) if song else None))
    return dict(version=2, fingerprint=json.loads(cfg.signature()), edits=edits, scenes=scenes)


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--from-legacy', action='store_true', help='Convert a version 1 bank instead of decoding recordings')
    p.add_argument('spec', type=Path, help='JSON spec; paths relative to the spec')
    p.add_argument('config', type=Path, help='the music resource engine configuration')
    p.add_argument('output', type=Path)
    args = p.parse_args()
    cfg = Config.load(args.config)
    if args.from_legacy:
        document = json.loads(args.spec.read_text('utf-8'))
        if document.get('version') != 1:
            p.error('expected a version 1 bank')
        for kind in ('edits', 'scenes'):
            for item in document.get(kind, []):
                item.pop('cues', None)
        document['version'] = 2
    else:
        document = build(args.spec, cfg)
    MissionLyrics(cfg, 'default', document)
    args.output.write_text(json.dumps(document, ensure_ascii=False, separators=(',', ':')) + '\n', 'utf-8')


if __name__ == '__main__':
    main()
