"""Shared, causal police candidate discovery. The existing DCT/Tracker decides display."""
import json
import os
from pathlib import Path
import sqlite3
import sys
import numpy as np

from .recognition_groups import ContinuousPCM


def configured_provider(resources):
    resources = [r for r in resources if getattr(r, 'backend', None) in ('police_target', 'police_unified')]
    if not resources:
        return None
    path = os.environ.get('GAMESUB_STREAM_INDEX')
    if path:
        from .stream_native import StreamIndex
        path = Path(path)
        bindings = json.loads(path.with_suffix(path.suffix+'.bindings.json').read_text(encoding='utf-8'))
        if bindings.get('_coverage',{}).get('kind','full') != 'full':
            raise ValueError('A prefix-only stream index cannot replace full-length discovery')
        index = StreamIndex(path)
        try:
            return PoliceStreamProvider(resources,index,bindings)
        except BaseException:
            index.close()
            raise
    mode=os.environ.get('GAMESUB_GROUPED_COMPAT')
    if mode is None:
        # The Windows overlay opts in by shipping the native accelerator.
        # Unmodified players have no DLL and continue to use their original backend.
        mode='process' if sys.platform=='win32' and Path(__file__).with_name('gamesub_compat.dll').is_file() else '0'
    if mode in ('1','process'):
        from .compat_group import LegacyPoliceProvider
        provider=LegacyPoliceProvider(resources)
        if mode=='process':
            from .police_discovery_process import make_isolated_fast
            return make_isolated_fast(provider)
        return provider
    if mode!='0':
        raise ValueError('unknown grouped police discovery mode')
    return None


class PoliceStreamProvider:
    def __init__(self, resources, index, bindings):
        self.index = index
        self.resources = set(index.catalog) & {r.id for r in resources}
        self.complete_resources = set()
        self.by_id = {r.id:r for r in resources if r.id in self.resources}
        if not self.resources:
            raise ValueError('stream index has no configured police libraries')
        configs={(r.config.rate,r.config.window,r.config.max_postings) for r in self.by_id.values()}
        if len(configs)!=1 or next(iter(configs))[0]!=11025:
            raise ValueError('shared police stream requires one sample grid, window and cap for these resources')
        _,self.window_seconds,self.postings_cap=configs.pop()
        for name,r in self.by_id.items():
            # An experimental subset must never silently replace a complete search.
            ids = set(index.track_ids(name))
            db = sqlite3.connect(r.database.resolve().as_uri()+'?mode=ro',uri=True)
            try:
                rev = db.execute("SELECT value FROM meta WHERE key='audio_revision'").fetchone()
                if not rev or bindings.get(name) != rev[0]:
                    raise ValueError(f'{name}: streaming reference audio revision differs')
                count, = db.execute('SELECT count(*) FROM tracks').fetchone()
                if len(ids) > count:
                    raise ValueError(f'{name}: stream index has unknown tracks')
                # Scan the ID index sequentially; avoid one random DB read per ID.
                catalog_count = len(ids)
                remaining = ids
                for aid, in db.execute('SELECT id FROM tracks'):
                    remaining.discard(aid)
                    if not remaining: break
                if remaining:
                    raise ValueError(f'{name}: stream index has unknown tracks')
                if catalog_count == count and bindings.get('_coverage',{}).get('kind','full') == 'full':
                    self.complete_resources.add(name)
            finally:
                db.close()
        self.reset()

    def reset(self):
        for session in getattr(self,'sessions',{}).values():
            session.close()
        self.sessions = {}
        self.converter = self.history = None
        self.start = self.layout = self.sample_origin = None
        self.previous_serial = {}

    def close(self):
        self.reset()
        self.index.close()

    def propose(self, group, window, resources):
        if group != 'police': return {}
        from .priority_verify import CandidateProposal
        from .fingerprint import audio_views, audio_view
        src = window.samples
        layout = (window.rate,src.shape[1:],window.channel_mask)
        total = len(src)
        cursor=getattr(window,'sample_end',None)
        if self.start is not None:
            stop=(cursor-self.sample_origin if cursor is not None and self.sample_origin is not None else
                  round((window.end-self.start)*window.rate))
            added = stop-self.converter.received
            if layout != self.layout or added > total or added < 0:
                self.reset()
        if self.start is None:
            self.layout,self.start = layout, window.end-total/window.rate
            self.sample_origin = cursor-total if cursor is not None else None
            self.converter = ContinuousPCM(window.rate)
            added = total
        if not added: return {}
        # One continuous multichannel conversion for the group; independent view
        # sessions are created only when their actual signal differs.
        part = self.converter.push(src[-added:])
        if not len(part): return {}
        self.history = part if self.history is None else np.concatenate((self.history,part))
        width=round(self.window_seconds*11025)
        keep = width+8*256
        self.history = self.history[-keep:]
        origin = self.converter.emitted - len(self.history)
        lag = max(0.,self.converter.received/window.rate-self.converter.emitted/11025)
        out, serials = {}, {}
        # The verifier removes identical views over its current window too.
        live_views = dict(audio_views(self.history[-width:],window.channel_mask))
        for name in self.sessions.keys()-live_views.keys():
            self.sessions.pop(name).close()
        for name in live_views:
            if name not in self.sessions:
                sess = self.index.new_session(sample_rate=11025,window_seconds=self.window_seconds,min_votes=6,
                    max_candidates=32,max_postings=self.postings_cap)
                self.sessions[name] = sess
                # Reappearing views resume on the common STFT grid. Use bounded
                # retained actual PCM, never padded sound from the previous epoch.
                data=audio_view(self.history[(-origin)%256:],name,window.channel_mask)
            else:
                sess=self.sessions[name]
                data=audio_view(part,name,window.channel_mask)
            sess.push(data)
            candidates=sess.query()
            status=sess.diagnostics
            for lib,values in candidates.items():
                if lib not in self.resources or not status['libraries'][lib]['complete']: continue
                cfg=self.by_id[lib].config
                eligible=[]
                for v in values:
                    pos=v['position_seconds']+lag
                    age=(v['end_sample']-v['evidence_end_sample'])/11025+lag
                    if pos<0 or age>cfg.fresh or v['fresh_ends']<2 or v['support_span_seconds']<.5: continue
                    eligible.append((v,pos,age))
                if not eligible:continue
                # In a mixed scene incidental hits produce numerous plausible
                # offsets. Do not spend independent DCT capacity on a noisy
                # shortlist unless its lead meets the library's own vote margin.
                v,pos,age=eligible[0]
                if len(eligible)>1 and v['distinct_hashes']<cfg.margin*eligible[1][0]['distinct_hashes']:
                    continue
                key=(name,lib,v['audio_id'],v['offset_samples'])
                serial=int(v['evidence_end_sample'])+self.converter.emitted-status['samples_seen']
                serials[key]=serial
                if serial<=self.previous_serial.get(key,-1):continue
                row=dict(audio_id=v['audio_id'],count=int(v['distinct_hashes']),score=float(v['votes']),
                         position=pos,age=max(0.,age))
                out.setdefault(lib,[]).append(CandidateProposal(name,(row,)))
        self.previous_serial=serials
        return out
