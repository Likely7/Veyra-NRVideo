"""Nominate a masked source after suppressing an already confirmed reference.

These are discovery proposals only. The original mixed PCM still owns every
alignment, confirmation and two-source acceptance decision in Sequence.
"""
from collections import defaultdict
import math
import numpy as np
from .fingerprint import HOP,audio_views
from .priority_verify import CandidateProposal


def _subtract(present, ref, gain, sr):
    """Track changing gain only where the local template has sufficient energy."""
    block = round(.09*sr)
    size = len(ref)//block
    if size < 3:
        return present-gain*ref
    x = ref[:size*block].reshape(size,block)
    y = present[:size*block].reshape(size,block)
    energy = np.einsum('ij,ij->i', x, x)
    # Shrink noisy estimates towards the global fit, especially over pauses.
    prior = max(1e-10, .08*energy.mean())
    local = (np.einsum('ij,ij->i', x, y)+prior*gain)/(energy+prior)
    local = np.clip(local/gain, .25, 2.)*gain
    if np.ptp(local) < .25*abs(gain):
        return present-gain*ref
    smooth = np.interp(np.arange(len(ref)), (np.arange(size)+.5)*block, local)
    return present-smooth*ref


def proposals(lib,pcm,end,sources,channel_mask=0):
    if len(sources)!=1:return ()  # The display and verifier admit at most two sources.
    rid,position=sources[0]
    reference=lib.references(rid)
    if reference is None:return ()
    reference=lib.verifier._filter(reference)
    out=[];sr=lib.cfg.rate;duration=len(pcm)/sr
    offset=round((position-duration)*sr)
    qfirst=max(0,-offset);rfirst=max(0,offset)
    length=min(len(pcm)-qfirst,len(reference)-rfirst)
    if length<round(.35*sr):return ()
    ref=reference[rfirst:rfirst+length]
    power=float(ref@ref)
    if power<1e-8:return ()
    for view,samples in audio_views(pcm,channel_mask):
        query=lib.verifier._filter(samples)
        present=query[qfirst:qfirst+length]
        dot=float(present@ref);mixed_power=float(present@present)
        if abs(dot)/math.sqrt(max(1e-20,power*mixed_power))<.3:continue
        residual=query.copy()
        early = getattr(lib, 'early_sequence', False)
        if early:
            residual[qfirst:qfirst+length] = _subtract(present, ref, dot/power, sr)
        else:
            residual[qfirst:qfirst+length] -= (dot/power)*ref
        if float(residual@residual)<.03*float(query@query):continue
        hashes=defaultdict(set)
        lib._add(hashes,residual,lib.raw,(0,HOP//2))
        lib._add(hashes,residual,lib.target,(0,HOP//2))
        lib.last_diagnostics.update(cache_hits=0,sqlite_reads=0)
        if early:
            rows=lib._candidates(hashes,duration,early=True,short_rescue=True)
        else:
            rows=lib._candidates(hashes,duration)
        values=[]
        for row in rows:
            aid=lib.tracks[row['n']][0]
            # Suppression may leave some of the known recording behind. It is
            # neither another source nor an independent confirmation of it.
            public=lambda x:lib.canonical_source(x) if hasattr(lib,'canonical_source') else x
            if public(aid)==public(rid):continue
            values.append(dict(row,audio_id=aid))
        if values:out.append(CandidateProposal(view,tuple(values)))
    return tuple(out)
