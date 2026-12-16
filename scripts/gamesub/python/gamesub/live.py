import collections, json, threading, time, math
from copy import copy, deepcopy
from dataclasses import replace
import numpy as np
from .fingerprint import Evidence,Library,audio_view,audio_views,resample_audio
from .tracker import Timeline,Tracker,BroadcastSpeechTracker
from .music import MusicTracker, lyric_text, song_metadata, song_snapshot
from .police_metadata import PoliceState
from .media_balance import MEDIA_CHANNELS, MediaStereoGate, media_stereo_suppressed

from .audio import AudioInput, devices

def replay_windows(f,c,*,multichannel=False):
    """Use cumulative sample boundaries so fractional blocks cannot skew replay."""
    rate=f.samplerate
    window=round(c.window*rate)
    warmup=round(c.warmup*rate)
    buf=np.empty((0,f.channels),'float32')
    blocks=math.ceil(f.frames/(c.interval*rate))
    for i in range(1,blocks+1):
        target=min(f.frames,round(i*c.interval*rate))
        n=target-f.tell()
        if n<=0: continue
        block=f.read(n,dtype='float32',always_2d=True)
        if not len(block): break
        buf=np.concatenate((buf,block))[-window:]
        yield f.tell()/rate,(buf if multichannel else buf.mean(axis=1)) if len(buf)>=warmup else None

def capture_end_time(t,n,rate,received):
    """Translate PortAudio's ADC clock into the process monotonic clock."""
    adc,current=float(t.inputBufferAdcTime),float(t.currentTime)
    return received+(adc+n/rate-current if adc>0 and current>0 else 0.)

def track_source_kind(info):
    try:
        metadata = json.loads(info or '{}')
    except (ValueError, TypeError):
        return ''
    if not isinstance(metadata, dict):
        return ''
    categories = metadata.get('categories')
    categories = set(v for v in categories if isinstance(v, str)) if isinstance(categories, list) else set()
    refs = metadata.get('refs')
    if isinstance(refs, list):
        categories.update(r['category'] for r in refs if isinstance(r, dict) and isinstance(r.get('category'), str))
    if metadata.get('source_kind') == 'police' or 'police' in categories:
        return 'police'
    if 'music' in categories:
        return 'music'
    if 'podcast' in categories:
        return 'podcast'
    if categories.intersection(('speech', 'ident', 'banter', 'talk', 'advert', 'news', 'show', 'mixed_radio')):
        return 'radio'
    return ''

class Display:
    def __init__(self):
        self.lock=threading.RLock()
        self.line=Timeline()
        self.level=-100.
        self.title=''
        self.music=None
        self.mission_music=None
        self.police_status=None
        self.police_report=None
        self.source_kind=''
        self.duration=0.
        self.cues=[]
        self.offset=0.
        self.error=''
        self.drops=0
        self.work_ms=0.
        self.running=False
        self.bilingual=True
        self.media_stereo_blocked=None

    @property
    def media_stereo_suppressed(self):
        return (media_stereo_suppressed(self.line.match) if self.media_stereo_blocked is None
                else self.media_stereo_blocked)

    def snapshot(self, now=None, *, filter_stereo=True):
        now=time.monotonic() if now is None else now
        with self.lock:
            l=self.line
            media_blocked = (filter_stereo and (self.source_kind in MEDIA_CHANNELS or self.music is not None)
                             and self.media_stereo_suppressed)
            active=l.state=='LOCKED' and now<l.expires and not media_blocked
            pos=l.pos+now-l.stamp if active else 0.
            active=active and 0<=pos<=self.duration
            t=pos+self.offset
            cue=next((cue for cue in reversed(self.cues) if cue[0]<=t<cue[1]),None) if active else None
            cue_start,cue_end,src,zh,sp=cue if cue else (None,None,'','','')
            if self.music or self.source_kind == 'music':
                src,zh=lyric_text(src),lyric_text(zh)
            music = None
            if self.mission_music is not None:
                m, cues, line, duration = self.mission_music
                music = song_snapshot(m, cues, line, duration, self.offset, now)
            if music is None and not media_blocked:
                music = song_snapshot(self.music, self.cues, l, self.duration, self.offset, now)
            return dict(state='LOST' if l.state=='LOCKED' and not active else l.state,
                audio_id=l.audio_id if active else None,title=self.title if active else '',offset_seconds=round(pos,3) if active else None,
                capture_timestamp=l.match.capture_timestamp if active else None,
                matched_offset_seconds=l.match.offset_seconds if active else None,display_timestamp=now,
                subtitle_offset_ms=round(self.offset*1000),confidence=l.match.confidence if active else 0,
                matched_hash_count=l.match.matched_hash_count if active else 0,source_text=src if self.bilingual else '',
                translated_text=zh,speaker=sp,cue_start_seconds=cue_start,cue_end_seconds=cue_end,
                source_kind=self.source_kind if cue else '',
                music=music,
                police_status=self.police_status,
                level_db=round(self.level,1),dropped_blocks=self.drops,
                match_ms=round(self.work_ms,1),diagnostic=self.error,running=self.running)

class Engine:
    def __init__(self,lib,display,*,song_channel=False,speech_channel=False):
        self.lib=lib
        self.d=display
        self.song_channel=song_channel
        self.tracker_type=MusicTracker if song_channel else BroadcastSpeechTracker if speech_channel else Tracker
        self.tracker=self._new_tracker()
        self.loaded=None
        self.police=PoliceState()
        self.police_origin=None
        self.police_occurrence=0
        self.last_step=None
        self.last_evidence=Evidence()
        self.query_pcm=None
        self.last_priority_end=None
        self.priority_before=None
        self.priority_had_proposals=False
        self.priority_committed=False
        self.priority_over_budget=0
        self.media_stereo=MediaStereoGate(lib.cfg)
    def _new_tracker(self):
        return (self.tracker_type(self.lib.cfg) if self.song_channel else
                self.tracker_type(self.lib.cfg,pending_ttl=getattr(self.lib,'candidate_ttl',0.)))
    def reset(self):
        self.tracker=self._new_tracker()
        self.media_stereo.reset()
        self.last_step=None
        self.last_evidence=Evidence()
        self.query_pcm=None
        self.last_priority_end=None
        self.priority_before=None
        self.priority_had_proposals=False
        self.priority_committed=False
        self.police=PoliceState()
        self.police_origin=None
        with self.d.lock:
            self.d.line=Timeline()
            self.d.media_stereo_blocked=None
            self.d.police_status=self.d.police_report=None
    def step(self,y,end):
        c=self.lib.cfg
        start=time.perf_counter()
        mask=getattr(self.lib,'audio_channel_mask',0)
        views=audio_views(y,mask)
        def level_db(samples):
            tail=samples[-max(1,round(c.rate*min(.35,c.interval))):]
            return 20*math.log10(max(1e-5,float(np.sqrt(np.mean(tail**2)))))
        _,self.query_pcm=max(views,key=lambda view:level_db(view[1]))
        level=level_db(self.query_pcm)
        silent=level<c.silence_db
        elapsed=None if self.last_step is None else end-self.last_step
        self.last_step=end
        evidence=Evidence()
        if not silent:
            # Lead with a 1.5 s query so a song transition need not wait
            # for the entire six-second window to contain the new recording.
            # Retain the full window for weak/masked inputs with the same vote
            # floors, freshness and switch-confirmation rules.
            count=min(len(y),round(c.rate*1.5)) if self.song_channel else len(y)
            expected=self.tracker.expected(end)
            pending=self.tracker.pending(end) if not self.song_channel and expected is None else None
            verify=getattr(self.lib,'verify_candidate',None)
            if pending is not None and verify is not None:
                evidence=verify(y,end,pending,self.tracker.candidate_view)
            if evidence.discovery is None:
                evidence=self.lib.evidence(y[-count:],end,expected,elapsed)
                if count<len(y) and not (evidence.discovery or evidence.continuation):
                    evidence=self.lib.evidence(y,end,expected,elapsed)
        if evidence.query_view is not None and (evidence.discovery or evidence.continuation):
            self.query_pcm=audio_view(y,evidence.query_view,mask)
            level=level_db(self.query_pcm)
            silent=level<c.silence_db
        self.last_evidence=evidence
        self._apply_evidence(evidence,end,level,silent,start)
        return evidence.discovery

    def confirm_media(self, pcm, end):
        """One early recheck between ordinary scans. Never create a new candidate."""
        previous = self.tracker.candidate
        if previous is None:
            return False
        elapsed = end - previous.capture_timestamp
        if not .24 <= elapsed < self.lib.cfg.interval:
            return False
        start = time.perf_counter()
        tail = pcm[-round(.24*self.lib.cfg.rate):]
        level = 20*math.log10(max(1e-5,float(np.sqrt(np.mean(tail**2)))))
        if level < self.lib.cfg.silence_db:
            return False
        count = round(1.5*self.lib.cfg.rate) if self.song_channel else len(pcm)
        evidence = self.lib.evidence(pcm[-count:], end, self.tracker.expected(end), elapsed)
        match = evidence.discovery
        if (not match or evidence.ambiguous or not evidence.can_lock or
                match.audio_id != previous.audio_id or match.evidence_age >= elapsed or
                abs(match.offset_seconds-previous.offset_seconds-elapsed) > .10 or
                match.matched_hash_count < max(12, 2*match.runner_up)):
            return False
        trial = copy(self.tracker)
        if not self._apply_evidence(evidence, end, level, False, start, tracker=trial,
                commit_guard=lambda: trial.anchor is not None and trial.anchor.match is match):
            return False
        self.last_step, self.last_evidence = end, evidence
        return True

    def step_priority(self,y,end,proposals,*,budget_ms=200.):
        """Verify proposals without entering full-library discovery.

        The caller owns this Engine and its SQLite/validators on one thread.
        An over-budget pass is not a negative observation and cannot confirm.
        """
        if not math.isfinite(budget_ms) or budget_ms<=0:
            raise ValueError('priority verification budget must be positive')
        if not proposals and not self.tracker.early_due(end) and self.tracker.pending(end) is None and self.tracker.expected(end) is None:
            return None
        if self.last_priority_end is not None and end<self.last_priority_end:
            return None
        allow_pending=True
        if end==self.last_priority_end:
            if not proposals or self.priority_had_proposals:
                return None
            # Delayed discovery refines this observation from its *pre-window*
            # tracker state. It never adds another hit to the same PCM/end.
            base=self.priority_before
            self.priority_had_proposals=True
            # The pending kernel already ran for this PCM, possibly exceeding
            # budget without a commit. A complete late proposal gets its own
            # first-pass DCT/competition check, never that expensive kernel again.
            allow_pending=False
        else:
            base=copy(self.tracker)
            self.priority_before=base
            self.priority_had_proposals=bool(proposals)
            self.last_priority_end=end
        self.priority_committed=False
        start=time.perf_counter()
        from .priority_verify import verify_proposals
        views=audio_views(y,getattr(self.lib,'audio_channel_mask',0))
        def level_db(samples):
            tail=samples[-max(1,round(self.lib.cfg.rate*min(.35,self.lib.cfg.interval))):]
            return 20*math.log10(max(1e-5,float(np.sqrt(np.mean(tail**2)))))
        _,pcm=max(views,key=lambda item:level_db(item[1]))
        level=level_db(pcm)
        silent=level<self.lib.cfg.silence_db
        tracker=copy(base)  # tentative queues commit only within the same budget as evidence
        evidence=Evidence() if silent else verify_proposals(self.lib,tracker,y,end,proposals,
                                                          allow_pending=allow_pending)
        if evidence.query_view is not None and (evidence.discovery or evidence.continuation):
            pcm=audio_view(y,evidence.query_view,getattr(self.lib,'audio_channel_mask',0))
            level=level_db(pcm)
            silent=level<self.lib.cfg.silence_db
        def within_budget():
            return (time.perf_counter()-start)*1000<=budget_ms
        if not self._apply_evidence(evidence,end,level,silent,start,tracker=tracker,commit_guard=within_budget):
            self.priority_over_budget+=1
            return None
        self.query_pcm=pcm
        self.last_step=end
        self.last_evidence=evidence
        self.priority_committed=True
        return evidence

    def _apply_evidence(self,evidence,end,level,silent,start,*,tracker=None,commit_guard=None):
        c=self.lib.cfg
        tracker=self.tracker if tracker is None else tracker
        line=tracker.update(evidence,end,silent)
        metadata=None
        if line.audio_id and line.audio_id!=self.loaded:
            n=self.lib.by_id[line.audio_id]
            _,title,duration=self.lib.tracks[n]
            info,=self.lib.db.execute('SELECT info FROM tracks WHERE n=?',(n,)).fetchone() or (None,)
            metadata=(title,duration,track_source_kind(info) or getattr(self.lib,'source_kind',''),
                      song_metadata(info),self.lib.cues(line.audio_id))
        if (line.state=='LOCKED' and line.match and line.match.reference_id is not None
                and line is tracker.anchor):
            # The selected reference bounds an acoustic continuation. The reading
            # deadline is independent and may extend beyond the recording.
            reference_duration=self.lib.tracks[self.lib.by_id[line.match.reference_id]][2]
            line=tracker.line=tracker.anchor=replace(line,source_end=line.stamp+reference_duration-line.pos)
        catalog=getattr(self.lib,'police_metadata',None)
        occurrence=False
        report=None
        police=None
        police_status=None
        if catalog and line.state=='LOCKED' and line.match and line.match.capture_timestamp==end:
            origin=end-line.pos
            previous=self.police_origin
            occurrence=(previous is None or line.audio_id!=previous[0] or abs(origin-previous[1])>=c.jump)
            if occurrence:
                report=catalog.for_track(self.lib,line.audio_id)
                if report:
                    report=dict(report,updatedAt=end,startedAt=origin,occurrence=self.police_occurrence+1)
                    police=deepcopy(self.police)
                    police.apply(report)
                    police_status=police.snapshot()
        if commit_guard is not None and not commit_guard():
            return False
        self.tracker=tracker
        with self.d.lock:
            self.d.level=level
            if metadata is not None:
                self.d.title,self.d.duration,self.d.source_kind,self.d.music,self.d.cues=metadata
                self.loaded=line.audio_id
            if occurrence:
                self.police_origin=(line.audio_id,origin)
                self.police_occurrence+=1
                if report:
                    self.d.police_report=report
                    self.police=police
                    self.d.police_status=police_status
                    if hasattr(self.d,'source_kind'):
                        self.d.source_kind='police'
            self.d.line=line
            if getattr(self.lib, 'media_stereo', False):
                current = line.match if line.state == 'LOCKED' else None
                self.d.media_stereo_blocked = self.media_stereo.update(current, end)
            self.d.work_ms=(time.perf_counter()-start)*1000
        return True

class Session:
    def __init__(self,path,cfg,display):
        self.path,self.cfg,self.d=path,cfg,display
        self.stop=threading.Event()
        self.th=None
    def start(self,device=None,file=None):
        self.th=threading.Thread(target=self._run,args=(device,file),daemon=True)
        self.th.start()
    def close(self):
        self.stop.set()
        if self.th: self.th.join(4)
    def _run(self,device,file):
        d=self.d
        lib=None
        try:
            lib=Library(self.path,self.cfg,True)
            if not lib.tracks: raise ValueError('请先导入参考音频')
            eng=Engine(lib,d)
            with d.lock: d.running=True; d.error=''; d.drops=0
            if file:
                import soundfile as sf

                with sf.SoundFile(file) as f:
                    t0=time.monotonic()
                    for elapsed,y in replay_windows(f,self.cfg,multichannel=True):
                        end=t0+elapsed
                        if self.stop.wait(max(0,end-time.monotonic())): break
                        if y is not None: eng.step(resample_audio(y,f.samplerate,self.cfg.rate),end)
            else: self._capture(eng,device)
        except Exception as e:
            with d.lock: d.error=str(e)
        finally:
            if lib: lib.db.close()
            with d.lock: d.running=False; d.line=Timeline(); d.level=-100.

    def _capture(self,eng,device):
        with AudioInput(device) as stream:
            self._capture_stream(eng,stream)

    def _capture_stream(self,eng,stream):
        c=self.cfg
        rate=stream.rate
        # Store only the last window; callback never fingerprints or accesses SQLite.
        blocks=collections.deque()
        cond=threading.Condition()
        ns=0; epoch=0; last=0.; seq=0
        interval=round(rate*c.interval)
        warmup=round(rate*c.warmup)
        window=round(rate*c.window)
        def cb(data,n,t,status):
            nonlocal ns,epoch,last,seq
            end=capture_end_time(t,n,rate,time.monotonic())
            with cond:
                if status or (last and abs(end-last-n/rate)>.12):
                    blocks.clear(); ns=0; epoch+=1; self.d.drops+=1
                last=end; seq+=n
                blocks.append(data.copy()); ns+=n
                while blocks and ns-len(blocks[0])>=window: ns-=len(blocks.popleft())
                cond.notify()
        stream.start(cb)
        consumed=0; old_epoch=0
        while not self.stop.is_set():
            with cond:
                cond.wait_for(lambda: self.stop.is_set() or epoch!=old_epoch or (seq-consumed>=interval and ns>=warmup),timeout=.4)
                if self.stop.is_set(): break
                if epoch!=old_epoch: eng.reset(); old_epoch=epoch
                if not stream.active: raise RuntimeError('音频设备已停止，请重新选择输入')
                if seq-consumed<interval or ns<warmup: continue
                parts=list(blocks); end=last; consumed=seq
            eng.step(resample_audio(np.concatenate(parts)[-window:],rate,c.rate),end)
