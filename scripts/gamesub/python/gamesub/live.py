import collections, json, threading, time, math
import numpy as np
from .fingerprint import Evidence,Library,mono
from .tracker import Timeline,Tracker

def devices():
    import sounddevice as sd

    hosts=sd.query_hostapis()
    return [(i,d['name'],hosts[d['hostapi']]['name'],int(d['default_samplerate']),int(d['max_input_channels']))
            for i,d in enumerate(sd.query_devices()) if d['max_input_channels']>0]

def replay_windows(f,c):
    """Use cumulative sample boundaries so fractional blocks cannot skew replay."""
    rate=f.samplerate
    window=round(c.window*rate)
    warmup=round(c.warmup*rate)
    buf=np.empty(0,'float32')
    blocks=math.ceil(f.frames/(c.interval*rate))
    for i in range(1,blocks+1):
        target=min(f.frames,round(i*c.interval*rate))
        n=target-f.tell()
        if n<=0: continue
        block=f.read(n,dtype='float32',always_2d=True)
        if not len(block): break
        buf=np.concatenate((buf,block.mean(axis=1)))[-window:]
        yield f.tell()/rate,buf if len(buf)>=warmup else None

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
        self.source_kind=''
        self.duration=0.
        self.cues=[]
        self.offset=0.
        self.error=''
        self.drops=0
        self.work_ms=0.
        self.running=False
        self.bilingual=True

    def snapshot(self,now=None):
        now=time.monotonic() if now is None else now
        with self.lock:
            l=self.line
            active=l.state=='LOCKED' and now<l.expires
            pos=l.pos+now-l.stamp if active else 0.
            active=active and 0<=pos<=self.duration
            t=pos+self.offset
            cue=next((cue for cue in reversed(self.cues) if cue[0]<=t<cue[1]),None) if active else None
            cue_start,cue_end,src,zh,sp=cue if cue else (None,None,'','','')
            return dict(state='LOST' if l.state=='LOCKED' and not active else l.state,
                audio_id=l.audio_id if active else None,title=self.title if active else '',offset_seconds=round(pos,3) if active else None,
                capture_timestamp=l.match.capture_timestamp if active else None,
                matched_offset_seconds=l.match.offset_seconds if active else None,display_timestamp=now,
                subtitle_offset_ms=round(self.offset*1000),confidence=l.match.confidence if active else 0,
                matched_hash_count=l.match.matched_hash_count if active else 0,source_text=src if self.bilingual else '',
                translated_text=zh,speaker=sp,cue_start_seconds=cue_start,cue_end_seconds=cue_end,
                source_kind=self.source_kind if cue else '',
                level_db=round(self.level,1),dropped_blocks=self.drops,
                match_ms=round(self.work_ms,1),diagnostic=self.error,running=self.running)

class Engine:
    def __init__(self,lib,display):
        self.lib=lib
        self.d=display
        self.tracker=Tracker(lib.cfg)
        self.loaded=None
        self.last_step=None
    def reset(self):
        self.tracker=Tracker(self.lib.cfg)
        self.last_step=None
        with self.d.lock: self.d.line=Timeline()
    def step(self,y,end):
        c=self.lib.cfg
        start=time.perf_counter()
        tail=y[-max(1,round(c.rate*min(.35,c.interval))):]
        level=20*math.log10(max(1e-5,float(np.sqrt(np.mean(tail**2)))))
        silent=level<c.silence_db
        elapsed=None if self.last_step is None else end-self.last_step
        self.last_step=end
        evidence=Evidence() if silent else self.lib.evidence(y,end,self.tracker.expected(end),elapsed)
        line=self.tracker.update(evidence,end,silent)
        with self.d.lock:
            self.d.level=level
            if line.audio_id and line.audio_id!=self.loaded:
                n=self.lib.by_id[line.audio_id]
                _,self.d.title,self.d.duration=self.lib.tracks[n]
                info,=self.lib.db.execute('SELECT info FROM tracks WHERE n=?',(n,)).fetchone() or (None,)
                self.d.source_kind=track_source_kind(info)
                self.d.cues=self.lib.db.execute('SELECT a,b,src,zh,speaker FROM cue WHERE n=? ORDER BY a',(n,)).fetchall()
                self.loaded=line.audio_id
            self.d.line=line
            self.d.work_ms=(time.perf_counter()-start)*1000
        return evidence.discovery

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
                    for elapsed,y in replay_windows(f,self.cfg):
                        end=t0+elapsed
                        if self.stop.wait(max(0,end-time.monotonic())): break
                        if y is not None: eng.step(mono(y,f.samplerate,self.cfg.rate),end)
            else: self._capture(eng,device)
        except Exception as e:
            with d.lock: d.error=str(e)
        finally:
            if lib: lib.db.close()
            with d.lock: d.running=False; d.line=Timeline(); d.level=-100.

    def _capture(self,eng,device):
        import sounddevice as sd

        c=self.cfg
        prop=sd.query_devices(device,'input')
        rate=int(prop['default_samplerate'])
        ch=min(2,int(prop['max_input_channels']))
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
                blocks.append(data.mean(axis=1)); ns+=n
                while blocks and ns-len(blocks[0])>=window: ns-=len(blocks.popleft())
                cond.notify()
        with sd.InputStream(device=device,samplerate=rate,channels=ch,dtype='float32',callback=cb,blocksize=0) as stream:
            consumed=0; old_epoch=0
            while not self.stop.is_set():
                with cond:
                    cond.wait_for(lambda: self.stop.is_set() or epoch!=old_epoch or (seq-consumed>=interval and ns>=warmup),timeout=.4)
                    if self.stop.is_set(): break
                    if epoch!=old_epoch: eng.reset(); old_epoch=epoch
                    if not stream.active: raise RuntimeError('音频设备已停止，请重新选择输入')
                    if seq-consumed<interval or ns<warmup: continue
                    parts=list(blocks); end=last; consumed=seq
                eng.step(mono(np.concatenate(parts)[-window:],rate,c.rate),end)
