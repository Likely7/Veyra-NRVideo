"""Offline binary spectrum references for short, already-nominated police cues."""
from collections import OrderedDict
from dataclasses import dataclass
from functools import lru_cache
import json
import struct
import zlib

import numpy as np
from numpy.lib.stride_tricks import sliding_window_view
from scipy import fft

from .resource_files import TEMPLATE_FILES as FILES, bundle_paths

RATE = 11025
SHORT_SECONDS = 2.
FORMAT = 'police-short-binary-spectrum-v1'
BINDING_KEYS = ('resource_id', 'audio_revision', 'fingerprint')
ENTRY = np.dtype([('track', '<u4'), ('offset', '<u4'), ('bytes', '<u4')])
_HEADER = struct.Struct('<4sIB')
_WIDTH, _HOP, _GRID, _BANDS, _FFT = 176, 220, 22, 17, 512
_STRIDE = _HOP//_GRID
# The native-input resampler can reach 10 matcher samples across a boundary.
_FRESH_GUARD = 12
# The binary packet contains at most one activity bit and 32 feature bits/frame.
_MAX_SAMPLES = 3*RATE


@lru_cache(maxsize=1)
def _analysis_weights():
    freqs = fft.rfftfreq(_FFT, 1/RATE)
    centers = 650*np.sinh(np.linspace(*np.arcsinh(np.array([300.,3500.])/650.),_BANDS))
    minimum = .95*RATE/_WIDTH
    left = np.maximum(minimum, np.diff(centers, prepend=300.))
    right = np.maximum(minimum, np.diff(centers, append=3500.))
    dx = freqs[:, None]-centers
    bands = np.maximum(0., 1-abs(dx)/np.where(dx<0, left, right))
    bands[(freqs<220)|(freqs>3800)] = 0
    return (np.hanning(_WIDTH+2)[1:-1].astype('float32'),
            np.asarray(bands/np.maximum(1e-9,bands.sum(0)), 'float32'))


def _frames(samples, step):
    if len(samples)<_WIDTH:
        return np.empty((0,_BANDS), np.float32), np.empty(0,np.float32)
    window, weights = _analysis_weights()
    frame = sliding_window_view(np.asarray(samples,np.float32), _WIDTH)[::step]
    spec = fft.rfft(frame*window,n=_FFT,axis=1)
    power = (spec.real**2+spec.imag**2) @ weights
    energy = power.sum(1)
    db = 10*np.log10(np.maximum(power,1e-19))
    db -= db.max(1,keepdims=True)
    return np.maximum(-44.,db), energy


def _temporal(values, step):
    out = np.zeros_like(values)
    out[step:] = values[step:]-values[:-step]
    return out


@dataclass(frozen=True)
class Spectrum:
    samples: int
    shape: np.ndarray
    motion: np.ndarray
    active: np.ndarray


def encode(samples):
    """Build from the unfiltered reference PCM, never from its DCT approximation."""
    if not 0<len(samples)<=_MAX_SAMPLES or not np.isfinite(samples).all():
        raise ValueError('Invalid source for short spectral template')
    levels, energy = _frames(samples, _HOP)
    active = energy >= 1e-4*max(1e-19,float(energy.max(initial=0)))
    shape = np.diff(levels,axis=1)
    bits = np.concatenate((shape>=0,_temporal(shape,1)>=0), axis=1)
    payload = np.packbits(active,bitorder='little').tobytes()+np.packbits(bits,bitorder='little').tobytes()
    return _HEADER.pack(b'SPF1',len(samples),2)+zlib.compress(payload,6)


def decode(packet):
    if len(packet)<_HEADER.size:
        raise ValueError('Truncated spectral template')
    magic,length,kind = _HEADER.unpack_from(packet)
    if magic!=b'SPF1' or kind!=2 or not 0<length<=_MAX_SAMPLES:
        raise ValueError('Invalid spectral template header')
    frames=max(0,1+(length-_WIDTH)//_HOP)
    mask=(frames+7)//8
    expected=mask+4*frames
    try:
        inflater=zlib.decompressobj()
        payload=inflater.decompress(packet[_HEADER.size:],expected+1)
        if len(payload)!=expected or not inflater.eof or inflater.unused_data or inflater.unconsumed_tail:
            raise ValueError('Invalid spectral template payload length')
    except zlib.error as exc:
        raise ValueError('Corrupt spectral template') from exc
    active=np.unpackbits(np.frombuffer(payload[:mask],np.uint8),bitorder='little',count=frames).astype(bool)
    bits=np.unpackbits(np.frombuffer(payload[mask:],np.uint8),bitorder='little').reshape(frames,32)
    shape,motion=np.split(bits.astype(np.float32)*2-1,2,axis=1)
    return Spectrum(length,shape,motion,active)


class SpectralReferences:
    """Read a sparse short-track bank bound to the same library as the DCT bank."""
    def __init__(self, db, directory, rate, tracks):
        paths=bundle_paths(directory,FILES)
        meta=json.loads(paths[FILES[0]].read_text('utf-8'))
        observed=dict(db.execute('SELECT key,value FROM meta'))
        if (rate!=RATE or meta.get('format')!=FORMAT or meta.get('rate')!=rate
                or any(not observed.get(key) or meta.get(key)!=observed[key] for key in BINDING_KEYS)):
            raise ValueError('Spectral templates differ from the library/configuration')
        self.entries=np.load(paths[FILES[1]],allow_pickle=False)
        duration_items=getattr(tracks, 'duration_items', None)
        rows=duration_items() if duration_items else ((n, row[2]) for n,row in tracks.items())
        short_ids=np.asarray(sorted(n for n,secs in rows if 0<secs<SHORT_SECONDS),dtype='<u4')
        expected=paths[FILES[2]].stat().st_size
        if (self.entries.dtype!=ENTRY or self.entries.shape!=(len(short_ids),)
                or meta.get('tracks')!=len(short_ids) or meta.get('packet_bytes')!=expected
                or not np.array_equal(self.entries['track'],short_ids)):
            raise ValueError('Incomplete spectral template bank')
        ends=np.cumsum(self.entries['bytes'],dtype=np.uint64)
        if (np.any(self.entries['bytes']<_HEADER.size) or int(ends[-1] if len(ends) else 0)!=expected
                or np.any(self.entries['offset']!=ends-self.entries['bytes'])):
            raise ValueError('Invalid spectral template offsets')
        self.stream=paths[FILES[2]].open('rb')
        self.cache=OrderedDict()

    def __call__(self, track):
        if track in self.cache:
            self.cache.move_to_end(track)
            return self.cache[track]
        i=int(np.searchsorted(self.entries['track'],track))
        if i==len(self.entries) or self.entries['track'][i]!=track:
            return None
        row=self.entries[i]
        self.stream.seek(int(row['offset']))
        packet=self.stream.read(int(row['bytes']))
        if len(packet)!=int(row['bytes']):
            raise ValueError(f'Truncated spectral template: {track}')
        self.cache[track]=decode(packet)
        if len(self.cache)>32:
            self.cache.popitem(last=False)
        return self.cache[track]

    def close(self):
        self.stream.close()
        self.cache.clear()


def _cosine(q, ref):
    numerator=np.einsum('ntd,td->n',q,ref,optimize=False)
    energy=np.einsum('ntd,ntd->n',q,q,optimize=False)
    return numerator/np.sqrt(np.maximum(1e-10,energy*np.sum(ref*ref)))


def _score(qshape, qmotion, rshape, rmotion):
    centered=_cosine(qshape-qshape.mean(1,keepdims=True), rshape-rshape.mean(0,keepdims=True))
    return .22*_cosine(qshape,rshape)+.53*centered+.25*_cosine(qmotion,rmotion)


def verify(samples, ref, position, age, options):
    """Verify only the seeded offset and an independent, wholly new tail.

    Coefficients, geometry and thresholds match the conservative binary
    experiment. This is not a general candidate search or first-stage verifier.
    """
    n=len(samples)
    radius=round(options.tolerance*RATE)
    origin=round(position*RATE)-n
    first=max(0,origin)+radius
    last=min(n+origin,ref.samples)-radius
    short=ref.samples<round((options.minimum_overlap+2*options.tolerance)*RATE)
    minimum=min(options.minimum_overlap,max(.3,.55*ref.samples/RATE)) if short else options.minimum_overlap
    coverage=(last-first)/ref.samples
    if last-first<round(minimum*RATE) or (short and coverage<.75):
        return None
    rows=np.arange(len(ref.active));starts=rows*_HOP
    eligible=(starts>=first)&(starts+_WIDTH<=last)
    used=rows[eligible&ref.active]
    if len(used)<max(8,round(.16*RATE/_HOP)):
        return None
    levels,power=_frames(samples,_GRID)
    contrast=np.diff(levels,axis=1)
    shape=np.clip(contrast/5.,-1.,1.)
    motion=np.clip(_temporal(contrast,_STRIDE)/6.,-1.,1.)
    center=round(-origin/_GRID)
    shifts=np.arange(center-radius//_GRID,center+radius//_GRID+1)
    idx=shifts[:,None]+used[None,:]*_STRIDE
    valid=np.all((idx>=0)&(idx<len(shape)),axis=1)
    idx,shifts=idx[valid],shifts[valid]
    if not len(shifts):
        return None
    rs,rm=ref.shape[used],ref.motion[used]
    scores=_score(shape[idx],motion[idx],rs,rm)
    best=int(np.argmax(scores));score=float(scores[best]);shift=int(shifts[best])
    aligned=(n-shift*_GRID)/RATE
    if abs(aligned-position)>.025:
        return None
    all_idx=shift+rows*_STRIDE
    pool=rows[eligible&(all_idx>=0)&(all_idx<len(shape))]
    base=shift+pool*_STRIDE
    wrong=base[(np.searchsorted(pool,used)[None,:]+np.asarray([round(RATE*t/_HOP) for t in
        (.17,.29,.41,.57,.73,.89)])[:,None])%len(base)]
    floor=max(0.,float(np.quantile(_score(shape[wrong],motion[wrong],rs,rm),.75)))
    rival=max(0.,float(scores[abs(shifts-shift)*_GRID>=round(.055*RATE)].max(initial=0)))
    quality=score-.65*floor-.20*rival
    if quality<.235:
        return None

    # Each FFT window, and the preceding frame used in a time-difference,
    # must be inside the new capture interval. No padding or old-window votes.
    boundary=max(0,n-round(min(age,.35)*RATE))
    fresh=(all_idx*_GRID>=boundary+_FRESH_GUARD)&(all_idx*_GRID+_WIDTH<=n-_FRESH_GUARD)&ref.active
    rr,qi=rows[fresh],all_idx[fresh]
    overlap=min(n,ref.samples+shift*_GRID)-max(boundary,shift*_GRID)
    if overlap<round(.08*RATE) or len(rr)<3 or not np.any(power[qi]>1e-15):
        return None
    adjacent=np.isin(rr-1,rr)

    def tail_score(ridx):
        a=_cosine(shape[qi][None,:],ref.shape[ridx])[0]
        if not np.any(adjacent):
            return float(a)
        b=_cosine(motion[qi[adjacent]][None,:],ref.motion[ridx[adjacent]])[0]
        return float(.70*a+.30*b)

    corr=tail_score(rr)
    decoys=[]
    for seconds in (-.81,-.51,-.25,-.13,.13,.25,.51,.81):
        wrong=rr+round(seconds*RATE/_HOP)
        if wrong[0]>=0 and wrong[-1]<len(rows) and np.all(ref.active[wrong]):
            decoys.append(tail_score(wrong))
    tail_floor=max(0.,float(np.quantile(decoys,.75))) if decoys else 0.
    fresh_quality=corr-.70*tail_floor
    if fresh_quality<.225:
        return None
    return dict(representation='spectral', directed=True, correlation=score, quality=quality,
        decoy_floor=floor, rival=rival, position=aligned, correction=position-aligned,
        overlap=(last-first)/RATE, short_reference=short, reference_coverage=coverage,
        can_confirm=True, fresh_correlation=corr, fresh_quality=fresh_quality,
        fresh_overlap=overlap/RATE, fresh_feature_frames=len(rr),
        fresh_motion_frames=int(adjacent.sum()), fresh_first_sample=int(qi[0]*_GRID),
        fresh_last_sample=int(qi[-1]*_GRID+_WIDTH), fresh_boundary_sample=boundary,
        evidence_age=(n-(int(qi[-1])*_GRID+_WIDTH))/RATE)
