"""Optional lossless C++ retrieval; a present but invalid backend never falls back.

ctypes.CDLL releases the GIL while native retrieval runs. The existing Python
candidate filters and PCM verification still decide whether anything is accepted.
"""
import ctypes
from functools import lru_cache
import os
from pathlib import Path
import sys

import numpy as np


ABI_VERSION = 2


class NativeCompatError(RuntimeError):
    pass


class _NativeBuffer:
    __slots__ = ('__array_interface__',)

    def __init__(self, pointer, shape):
        address = ctypes.cast(pointer, ctypes.c_void_p).value
        if not address:
            raise NativeCompatError('Invalid native result pointer')
        self.__array_interface__ = {
            'version': 3,
            'shape': shape,
            'typestr': np.dtype(pointer._type_).str,
            'data': (address, True),
        }


def _native_array(pointer, shape):
    # Borrow the native result while its handle is held by the caller.
    # ctypeslib.as_array(pointer, shape) creates a length-specific pointer type,
    # which ctypes keeps in its process-wide pointer cache.
    return np.asarray(_NativeBuffer(pointer, shape))


class _ResultView(ctypes.Structure):
    _fields_ = [('abi_version', ctypes.c_uint32), ('reserved', ctypes.c_uint32),
                ('center_count', ctypes.c_uint64), ('hit_count', ctypes.c_uint64),
                ('centers', ctypes.POINTER(ctypes.c_uint64)),
                ('hit_offsets', ctypes.POINTER(ctypes.c_uint64)),
                ('hit_pairs', ctypes.POINTER(ctypes.c_int64))]


@lru_cache(maxsize=1)
def _load_library():
    configured = os.environ.get('GAMESUB_COMPAT_LIBRARY')
    if configured:
        path = Path(configured).expanduser().resolve()
        if not path.is_file():
            raise NativeCompatError(f'Configured GameSub compatibility library is missing: {path}')
    else:
        name = ('gamesub_compat.dll' if sys.platform == 'win32' else
                'libgamesub_compat.dylib' if sys.platform == 'darwin' else 'libgamesub_compat.so')
        path = Path(__file__).with_name(name)
        if not path.is_file():
            return None
    try:
        lib = ctypes.CDLL(str(path))
        lib.gamesub_compat_abi_version.argtypes = []
        lib.gamesub_compat_abi_version.restype = ctypes.c_uint32
        if lib.gamesub_compat_abi_version() != ABI_VERSION:
            raise NativeCompatError('GameSub compatibility library ABI differs')
        ptr, u32, u64 = ctypes.c_void_p, ctypes.c_uint32, ctypes.c_uint64
        lib.gamesub_compat_target_candidates.argtypes = [
            ptr, u32, u64, ptr, u32, u64, ptr, u64, u32, u32,
            ptr, ptr, u64, ptr, u64, u32, u32, ctypes.POINTER(ptr)]
        lib.gamesub_compat_target_candidates.restype = ctypes.c_int
        lib.gamesub_compat_result_view.argtypes = [ptr, ctypes.POINTER(_ResultView)]
        lib.gamesub_compat_result_view.restype = ctypes.c_int
        lib.gamesub_compat_result_free.argtypes = [ptr]
        lib.gamesub_compat_result_free.restype = None
        f64=ctypes.c_double
        lib.gs_peak_prune.argtypes=[u32,u32,ptr,ptr,ptr,f64,u32,u32,ptr]
        lib.gs_peak_prune.restype=ctypes.c_int
        lib.gs_peak_pair.argtypes=[ptr,u64,u32,u32,u32,u32,ptr,u64]
        lib.gs_peak_pair.restype=ctypes.c_int64
        if hasattr(lib, 'gs_time_median21'):
            lib.gs_time_median21.argtypes = [u32, u32, ptr, ptr]
            lib.gs_time_median21.restype = ctypes.c_int
        return lib
    except (OSError, AttributeError) as exc:
        raise NativeCompatError(f'Could not load GameSub compatibility library: {exc}') from exc


def _index_array(value, name, widths):
    array = np.asarray(value)
    if (array.ndim != 1 or array.dtype.kind != 'u' or array.dtype.itemsize not in widths
            or not array.dtype.isnative or not array.flags.c_contiguous or not array.flags.aligned):
        raise NativeCompatError(f'Unsupported native compatibility index array: {name}')
    return array


def target_candidates(query, index, minimum_votes, offset_limit):
    """Return (chosen packed centers, ordered-set hits, row counts), or None.

    None means the optional native library is absent or this is a legacy index
    interface. A loaded library's input/ABI/runtime failures raise instead.
    """
    if not all(hasattr(index, name) for name in ('counts', 'offsets', 'packed', 'frame_bits', 'cap')):
        return None
    lib = _load_library()
    if lib is None:
        return None
    counts = _index_array(index.counts, 'counts', (2, 4))
    offsets = _index_array(index.offsets, 'offsets', (4, 8))
    packed = _index_array(index.packed, 'packed', (4,))
    if (len(offsets) != len(counts) + 1 or not 1 <= index.frame_bits <= 31
            or not 1 <= index.cap < 2**32 or not 3 <= minimum_votes < 2**32
            or not 1 <= offset_limit < 2**32):
        raise NativeCompatError('Invalid native compatibility index/configuration')
    hashes, times, starts = [], [], [0]
    for h, ts in query.items():
        hashes.append(int(h))
        times.extend(int(t) for t in ts)
        starts.append(len(times))
    try:
        hashes = np.asarray(hashes, np.int64)
        times = np.asarray(times, np.int64)
        starts = np.asarray(starts, np.uint64)
    except (OverflowError, ValueError) as exc:
        raise NativeCompatError('Query coordinates exceed the native compatibility ABI') from exc
    handle = ctypes.c_void_p()
    status = lib.gamesub_compat_target_candidates(
        counts.ctypes.data, counts.dtype.itemsize, len(counts),
        offsets.ctypes.data, offsets.dtype.itemsize, len(offsets), packed.ctypes.data, len(packed),
        index.frame_bits, index.cap, hashes.ctypes.data, starts.ctypes.data, len(hashes),
        times.ctypes.data, len(times), minimum_votes, offset_limit, ctypes.byref(handle))
    if status or not handle:
        if handle:
            lib.gamesub_compat_result_free(handle)
        raise NativeCompatError(f'GameSub compatibility candidate retrieval failed (status {status})')
    try:
        view = _ResultView()
        status = lib.gamesub_compat_result_view(handle, ctypes.byref(view))
        if (status or view.abi_version != ABI_VERSION or view.reserved
                or view.center_count > offset_limit or not view.hit_offsets
                or (view.center_count and not view.centers) or (view.hit_count and not view.hit_pairs)):
            raise NativeCompatError('Invalid GameSub compatibility result header')
        chosen = _native_array(view.centers, (view.center_count,)).tolist() if view.center_count else []
        starts = _native_array(view.hit_offsets, (view.center_count + 1,)).copy()
        if starts[0] != 0 or starts[-1] != view.hit_count or np.any(starts[1:] < starts[:-1]):
            raise NativeCompatError('Invalid GameSub compatibility hit ranges')
        pairs = (_native_array(view.hit_pairs, (view.hit_count, 2))
                 if view.hit_count else np.empty((0, 2), np.int64))
        # Copy the bounded native output in bulk before releasing the handle.
        # Iterating over an ndarray row by row boxes both scalars per hit.
        offsets_list = starts.tolist()
        pairs_list = pairs.tolist()
        hits = {center: set(map(tuple, pairs_list[offsets_list[i]:offsets_list[i+1]]))
                for i, center in enumerate(chosen)}
        row_counts = {}
        for h in hashes.tolist():
            count = int(counts[h]) if 0 <= h < len(counts) else 0
            row_counts[h] = count if count <= index.cap else 0
        return chosen, hits, row_counts
    finally:
        lib.gamesub_compat_result_free(handle)

def analyzer_loops():
    lib=_load_library()
    if lib is None:
        from .police_landmark_fast import forward,backward,pair
        return forward,backward,pair
    def prune(s,threshold,gaussian,decay,max_peaks,peaks):
        s=np.ascontiguousarray(s,dtype=np.float64)
        t=np.ascontiguousarray(threshold,dtype=np.float64)
        g=np.ascontiguousarray(gaussian,dtype=np.float64)
        reverse=peaks is not None
        peaks=np.ascontiguousarray(peaks,dtype=np.float64) if reverse else np.zeros_like(s)
        if s.ndim!=2 or t.shape!=(s.shape[0],) or g.shape!=(2*s.shape[0]+1,) or peaks.shape!=s.shape:
            raise NativeCompatError('Invalid spectral array dimensions')
        if s.size and lib.gs_peak_prune(*s.shape,s.ctypes.data,t.ctypes.data,g.ctypes.data,
                                       decay,int(max_peaks),int(reverse),peaks.ctypes.data):
            raise NativeCompatError('Native spectral pruning failed')
        return peaks
    def pair(points,mindt,targetdt,targetdf,fanout):
        a=np.ascontiguousarray(points,dtype=np.int64).reshape((-1,2))
        out=np.empty((len(a)*int(fanout),4),dtype=np.int64)
        n=lib.gs_peak_pair(a.ctypes.data,len(a),int(mindt),int(targetdt),int(targetdf),int(fanout),
                           out.ctypes.data,len(out))
        if n<0:raise NativeCompatError('Native peak pairing failed')
        return out[:n]
    return (lambda s,t,g,d,k:prune(s,t,g,d,k,None),
            lambda s,p,t,g,d:prune(s,t,g,d,0,p),pair)

def time_median21(spectrum):
    """Nearest-edge median along time, with the same result on earlier runtimes."""
    lib = _load_library()
    if not hasattr(lib, 'gs_time_median21') or spectrum.dtype != np.float64:
        from scipy.ndimage import median_filter
        return median_filter(spectrum, size=(1, 21), mode='nearest')
    s = np.ascontiguousarray(spectrum)
    out = np.empty_like(s)
    rows, cols = s.shape
    if lib.gs_time_median21(rows, cols, s.ctypes.data, out.ctypes.data):
        raise NativeCompatError('Time median filter failed')
    return out
