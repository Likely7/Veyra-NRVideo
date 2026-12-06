"""Read-only real-time VASR acceptance of a packaged GameSub runtime and all resources."""
import argparse
import json
import os
from pathlib import Path
import sys
import threading
import time

p=argparse.ArgumentParser()
p.add_argument('--module-root',type=Path)
p.add_argument('--resources',type=Path,required=True)
p.add_argument('--audio',type=Path,required=True)
p.add_argument('--start',type=float,default=0)
p.add_argument('--seconds',type=float,default=16)
p.add_argument('--output',type=Path,required=True)
p.add_argument('--expected-id',default=None)
p.add_argument('--evaluate-stream-catalog',action='store_true',
    help='Test harness only: evaluate the supplied native index as the complete experimental search corpus; output records its real size.')
a=p.parse_args()
if a.module_root:sys.path.insert(0,str(a.module_root.resolve()))
import soundfile as sf
from gamesub import veyra_worker as w
from gamesub.resources import Resource,load_resources
from gamesub.police_metadata import PoliceCatalog

resources=load_resources(a.resources)
trace=[];events=[];failures=[];opens=[];catalogs=[];opened=set();ready=threading.Event()
# Test-only taps around the real implementation: never supply the expected ID to search.
from gamesub.multi import MultiEngine
from gamesub.live import Engine
group_work=[];verifications=[];final_state=[]
coverage={}
old_init=MultiEngine.__init__
def init(self,*args,**kwargs):
    if a.evaluate_stream_catalog:
        from gamesub.stream_provider import configured_provider,PoliceStreamProvider
        prov=configured_provider(resources)
        if not isinstance(prov,PoliceStreamProvider): raise ValueError('expected an explicit native stream index for corpus experiment')
        coverage.update(mode='experimental_index_catalog_only', genuinely_complete=sorted(prov.complete_resources),
                        indexed_tracks={k:len(v) for k,v in prov.index.catalog.items()})
        # This harness intentionally compares the experimental search corpus,
        # leaving dct/templates/metadata and the other three real resources intact.
        # The application never replaces a full library by a subset.
        prov.complete_resources=set(prov.resources)
        kwargs['candidate_provider']=prov
    old_init(self,*args,**kwargs)
    provider=getattr(self,'provider',None)
    if provider is not None:
        original=provider.propose
        def propose(group,window,resources):
            start=time.perf_counter()
            result=original(group,window,resources)
            if group=='police':
                group_work.append(dict(provider=type(provider).__name__, diagnostics=dict(getattr(provider,'last_diagnostics',{})), end=window.end,age_ms=(w._clock_us()/1e6-window.end)*1000,
                    work_ms=(time.perf_counter()-start)*1000,
                    candidates={k:list(dict.fromkeys(row['audio_id'] for prop in proposals for row in prop.rows))
                                for k,proposals in result.items()}))
            return result
        provider.propose=propose
MultiEngine.__init__=init
old_close=MultiEngine.close
def close(self):
    final_state.append(dict(diagnostics=self.snapshot().get('diagnostics'),provider_error=getattr(self,'provider_error',None)))
    return old_close(self)
MultiEngine.close=close
old_priority=getattr(Engine,'step_priority',None)
if old_priority:
    def priority(self,y,end,proposals,**kwargs):
        start=time.perf_counter()
        before=self.priority_over_budget
        result=old_priority(self,y,end,proposals,**kwargs)
        if result or proposals or before!=self.priority_over_budget:
            verifications.append(dict(channel=getattr(self.lib,'replay_resource',None), end=end,
                work_ms=(time.perf_counter()-start)*1000,age_ms=(w._clock_us()/1e6-end)*1000,
                over_budget=before!=self.priority_over_budget,state=self.d.line.state,
                match=result.discovery.audio_id if result and result.discovery else None))
        return result
    Engine.step_priority=priority
original_open=Resource.open
original_catalog=PoliceCatalog.__init__
def catalog(self,*args,**kwargs):
    started=time.perf_counter()
    original_catalog(self,*args,**kwargs)
    catalogs.append(dict(thread=threading.current_thread().name,ms=(time.perf_counter()-started)*1000))
PoliceCatalog.__init__=catalog
def resource_open(self):
    started=time.perf_counter()
    lib=original_open(self)
    opens.append(dict(channel=self.id,ms=(time.perf_counter()-started)*1000))
    lib.replay_resource=self.id
    old=lib.evidence
    def evidence(y,end,*args):
        start=time.perf_counter();result=old(y,end,*args)
        trace.append(dict(channel=self.id,end=end,completed=w._clock_us()/1e6,work_ms=(time.perf_counter()-start)*1000,
            discovery=result.discovery.audio_id if result.discovery else None,continuation=result.continuation.audio_id if result.continuation else None))
        return result
    lib.evidence=evidence
    opened.add(self.id)
    return lib
Resource.open=resource_open
os.environ['GAMESUB_OBS_PORT']='0'
old_write=w._write
anchor=0
started=time.perf_counter()
def output(event,**fields):
    if event!='credit':events.append(dict(event=event,received=w._clock_us()/1e6,**fields))
    if event=='ready':ready.set()
w._write=output
r,wr=os.pipe()
def serve():
    try:w._serve_resources(resources,r)
    except BaseException as exc:failures.append(repr(exc))
t=threading.Thread(target=serve,daemon=True);t.start()
try:
    assert ready.wait(15),'worker did not emit ready'
    deadline=time.monotonic()+120
    while len(opened)<len(resources) and not failures and time.monotonic()<deadline:time.sleep(.05)
    assert len(opened)==len(resources),(opened,events,failures)
    startup_ms=(time.perf_counter()-started)*1000
    with sf.SoundFile(a.audio) as f:
        rate=f.samplerate;f.seek(round(a.start*rate));audio=f.read(round(a.seconds*rate),dtype='float32',always_2d=True)
    channels=audio.shape[1]
    assert channels in (1,2)
    anchor=w._clock_us()+150_000
    def send(kind,payload=b'',stamp=0):
        data=memoryview(w.HEADER.pack(w.MAGIC,kind,9,stamp,len(payload),0)+payload)
        while data:data=data[os.write(wr,data):]
    send(w.FrameType.RESET)
    send(w.FrameType.CONFIG,json.dumps(dict(protocol=2,sample_rate=rate,channels=channels,channel_mask=3 if channels==2 else 4,sample_format='f32le')).encode())
    block=rate//100
    for first in range(0,len(audio),block):
        stamp=anchor+first*1_000_000//rate
        wait=(stamp-150_000-w._clock_us())/1e6
        if wait>0:time.sleep(wait)
        send(w.FrameType.AUDIO,audio[first:first+block].astype('<f4',copy=False).tobytes(),stamp)
    time.sleep(1)
    send(w.FrameType.QUIT);t.join(10)
finally:
    os.close(wr);os.close(r);w._write=old_write
summary={}
for c in opened:
    rows=[x for x in trace if x['channel']==c]
    summary[c]=dict(queries=len(rows),max_ms=max((x['work_ms'] for x in rows),default=0),mean_ms=sum(x['work_ms'] for x in rows)/max(1,len(rows)),discoveries=[dict(id=x['discovery'],elapsed=x['end']-anchor/1e6,age=x['completed']-x['end']) for x in rows if x['discovery']])
captions=[e for e in events if e['event']=='caption' and e.get('source')]
ids=sorted({c.get('audio_id') for e in captions for c in e.get('channels',[])})
result=dict(startup_ms=startup_ms,opens=opens,catalogs=catalogs,anchor=anchor,summary=summary,captions=captions,events=events,trace=trace,failures=failures,thread_alive=t.is_alive(),caption_ids=ids)
result.update(coverage=coverage or {'mode':'full'}, group_work=group_work, verifications=verifications, final_state=final_state)
a.output.write_text(json.dumps(result,ensure_ascii=False,indent=2)+'\n',encoding='utf-8')
print(json.dumps(dict(startup_ms=startup_ms,summary=summary,caption_count=len(captions),caption_ids=ids,failures=failures),ensure_ascii=False),flush=True)
assert not t.is_alive() and not failures
assert a.expected_id is None or a.expected_id in ids, 'The known police call never reached a live caption'
