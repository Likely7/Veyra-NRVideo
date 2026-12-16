"""Verify an already identified track when another speaker masks its landmarks."""
import numpy as np
from scipy.ndimage import maximum_filter1d, uniform_filter1d
from .vendor import stft

_WINDOW=np.hanning(514)[1:-1]
# Compare the predicted timing with deliberately misaligned copies of the SAME
# reference. Loud steady vowels can match many frequencies at every offset.
_SHIFTS=np.arange(-22,23)
_MID=22

def verify_position(db,n,y,center):
    """Return (reference origin frame, distinct matched hashes, last query frame)."""
    if len(y)<512 or not np.any(y): return None
    frames=1+len(y)//256
    rows=db.execute('SELECT t,h FROM fp WHERE n=? AND t BETWEEN ? AND ?',
                    (n,center+1,center+frames-3)).fetchall()
    return verify_rows(rows,y,center)

def verify_index_position(index,n,y,center):
    if len(y)<512 or not np.any(y): return None
    frames=1+len(y)//256
    return verify_rows(index.reference_rows(n,center+1,center+frames-3),y,center)

def verify_rows(rows,y,center,*,cache=None,view=None):
    """Use the same spectral check with SQL or exact compact reference rows."""
    if len(y)<512 or not np.any(y): return None
    frames=1+len(y)//256
    if len(rows)<9: return None
    t,h=np.asarray(rows,dtype=np.int32).T
    t=t-center
    u=t+(h&63)
    f=h>>12
    g=f+(((h>>6)+32)%64-32)
    # Use pairs ending in the last ~0.9s, ignoring the padded right boundary.
    keep=(u>=frames-40)&(u<frames-1)&(f>=4)&(g>=4)&(g<256)
    t,u,f,g,h=(a[keep] for a in (t,u,f,g,h))
    recent=u>frames-21
    if len(t)<9 or np.count_nonzero(recent)<4: return None
    # One spectrum per original PCM view and tick, even when several
    # references and alternative alignments compete for the same samples.
    key=('overlap',view)
    peaks=cache.get(key) if cache is not None else None
    if peaks is None:
        spec=np.abs(stft.stft(y,n_fft=512,hop_length=256,window=_WINDOW)).T[:,:256]
        spec=np.log(np.maximum(spec.max()*1e-6,spec)+1e-10)
        contrast=spec-uniform_filter1d(spec,13,axis=1)
        contrast-=.75*uniform_filter1d(contrast,21,axis=0)
        peaks=(spec>=maximum_filter1d(spec,5,axis=1)) & (contrast>.40)
        peaks=maximum_filter1d(peaks,3,axis=0)
        if cache is not None:cache[key]=peaks
    # Each vote needs both original frequency bins at their original separation.
    # Only decoys wrap; exclude wrapped pairs from the actual candidate.
    hits=(peaks[(t[:,None]+_SHIFTS)%frames,f[:,None]]
          & peaks[(u[:,None]+_SHIFTS)%frames,g[:,None]])
    near=_SHIFTS[_MID-2:_MID+3]
    hits[:,_MID-2:_MID+3]&=(t[:,None]+near>=0)&(u[:,None]+near<frames-1)
    votes=hits.sum(axis=0); fresh=hits[recent].sum(axis=0)
    k=_MID-2+int(np.argmax((votes+.4*fresh)[_MID-2:_MID+3]))
    far=np.abs(_SHIFTS)>5
    for counts,z,margin in ((votes,4.,6),(fresh,2.,3)):
        bg=counts[far]
        if counts[k]<bg.max()+margin or counts[k]-bg.mean()<z*(2+bg.std()): return None
    accepted=hits[:,k]
    ends=np.unique(u[accepted&recent])
    if len(ends)<3 or len(np.unique(f[accepted]))<5: return None
    shift=int(_SHIFTS[k])
    return center-shift,len(np.unique(h[accepted])),int(ends[-1])+shift
