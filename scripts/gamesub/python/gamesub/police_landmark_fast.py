"""Numba preparation-only equivalents of vendor.landmark's three hot loops."""
import numpy as np
from numba import njit


@njit(cache=True)
def eligible_offsets(keys, minimum):
    """Merge three sorted offset streams without sorting a 3N concatenation.

    Counts equal unique(concatenate(keys-1, keys, keys+1), return_counts=True).
    Only eligible centers are retained, in the same ascending order.
    """
    n=len(keys)
    centers=np.empty(n,np.int64)
    counts=np.empty(n,np.int64)
    i=j=k=used=0
    sentinel=9223372036854775807
    while i<n or j<n or k<n:
        a=keys[i]-1 if i<n else sentinel
        b=keys[j] if j<n else sentinel
        c=keys[k]+1 if k<n else sentinel
        center=min(a,b,c)
        count=0
        while i<n and keys[i]-1==center:
            i+=1;count+=1
        while j<n and keys[j]==center:
            j+=1;count+=1
        while k<n and keys[k]+1==center:
            k+=1;count+=1
        if count>=minimum:
            centers[used]=center;counts[used]=count;used+=1
    return centers[:used],counts[:used]


@njit(cache=True)
def forward(s, threshold, gaussian, decay, max_peaks):
    rows, cols = s.shape
    peaks = np.zeros((rows, cols))
    for col in range(cols):
        # Original sorts descending (value, frequency), after testing against
        # the threshold at the start of the column, not after each update.
        candidates = []
        for f in range(rows):
            local = (f == 0 or s[f, col] >= s[f-1, col]) and (f == rows-1 or s[f+1, col] < s[f, col])
            if local and s[f, col] > threshold[f]:
                candidates.append((s[f, col], f))
        candidates.sort(reverse=True)
        for val, f in candidates[:max_peaks]:
            for j in range(rows):
                threshold[j] = max(threshold[j], val * gaussian[rows - f + j])
            peaks[f, col] = 1
        threshold *= decay
    return peaks


@njit(cache=True)
def backward(s, peaks, threshold, gaussian, decay):
    rows, cols = s.shape
    for col in range(cols, 0, -1):
        candidates = []
        for f in range(rows):
            if peaks[f, col-1]:
                candidates.append((s[f, col-1], f))
        candidates.sort(reverse=True)
        for val, f in candidates:
            if val >= threshold[f]:
                for j in range(rows):
                    threshold[j] = max(threshold[j], val * gaussian[rows - f + j])
                if col < cols:
                    peaks[f, col] = 0
            else:
                peaks[f, col-1] = 0
        threshold *= decay
    return peaks


@njit(cache=True)
def pair(peaks, mindt, targetdt, targetdf, fanout):
    result = np.empty((len(peaks) * fanout, 4), np.int64)
    n = 0
    for i in range(len(peaks)):
        col, f = peaks[i]
        count = 0
        for j in range(i+1, len(peaks)):
            col2, f2 = peaks[j]
            if col2 >= col + targetdt or count >= fanout:
                break
            if col2 >= col + mindt and abs(f2-f) < targetdf:
                result[n] = (col, f, f2, col2-col)
                n += 1
                count += 1
    return result[:n]
