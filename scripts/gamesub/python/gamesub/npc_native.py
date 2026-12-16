"""Equivalent NPC SQLite retrieval and votes; admission stays with Library/Tracker."""
import ctypes as ct
from functools import lru_cache
from pathlib import Path
import sys
import _sqlite3
import sqlite3
from contextlib import closing

import numpy as np

from .fingerprint import HOP, Library
from .native_compat import NativeCompatError, _load_library, _index_array, _native_array


class _View(ct.Structure):
    _fields_=[('groups',ct.c_uint64),('hits',ct.c_uint64),('scores',ct.c_uint64),
              ('keys',ct.POINTER(ct.c_int64)),('offsets',ct.POINTER(ct.c_uint64)),
              ('pairs',ct.POINTER(ct.c_int64)),('score_keys',ct.POINTER(ct.c_int64)),
              ('score_values',ct.POINTER(ct.c_uint64))]


@lru_cache(maxsize=1)
def _backend():
    lib=_load_library()
    # Earlier ABI-2 DLLs remain valid for police, but do not implement NPC.
    if lib is None or not hasattr(lib,'gs_npc_api_version'):return None
    lib.gs_npc_api_version.argtypes=[];lib.gs_npc_api_version.restype=ct.c_uint32
    if lib.gs_npc_api_version()!=1:raise NativeCompatError('NPC native API differs')
    ptr,u64,i64,u32=ct.c_void_p,ct.c_uint64,ct.c_int64,ct.c_uint32
    signatures={
        'gs_npc_open':(ct.c_int,[ct.c_char_p,ct.c_char_p,u32,ct.POINTER(ptr)]),
        'gs_npc_close':(None,[ptr]),
        'gs_npc_votes':(ct.c_int,[ptr,ptr,ptr,u64,ptr,u64,u32,ptr,u64,ct.POINTER(ptr)]),
        'gs_npc_vote_view':(ct.c_int,[ptr,ct.POINTER(_View)]),
        'gs_npc_vote_slot':(u64,[ptr,i64,i64]),
        'gs_npc_score':(u64,[ptr,i64,i64]),
        'gs_npc_vote_free':(None,[ptr]),
        'gs_npc_times':(ct.c_int,[ptr,i64,i64,i64,i64,ct.POINTER(ptr)]),
        'gs_npc_support':(ct.c_int,[ptr,ptr,ptr,u64,ptr,u64,i64,i64,ct.POINTER(ptr)]),
    }
    try:
        for name,(restype,args) in signatures.items():
            f=getattr(lib,name);f.restype=restype;f.argtypes=args
    except AttributeError as exc:raise NativeCompatError('Incomplete NPC native API') from exc
    if hasattr(lib, 'gs_packed_probe'):
        lib.gs_packed_probe.restype = ct.c_int
        lib.gs_packed_probe.argtypes = [ptr,u32,u64,ptr,u32,ptr,u64,u32,u32,
                                        ptr,ptr,u64,ptr,u64,u32,i64,ct.POINTER(ptr)]
    if hasattr(lib,'gs_npc_open_index'):
        lib.gs_npc_open_index.restype=ct.c_int
        lib.gs_npc_open_index.argtypes=[ptr,u32,u64,ptr,u32,u64,ptr,u64,u32,u32,ct.POINTER(ptr)]
    return lib


def _sqlite_runtime():
    if sys.platform=='win32':
        # CPython's bundled SQLite, beside its extension or in runtime/DLLs.
        paths=[Path(getattr(_sqlite3,'__file__',sys.executable)).with_name('sqlite3.dll'),
               Path(sys.executable).parent/'DLLs/sqlite3.dll',
               Path(sys.executable).with_name('sqlite3.dll')]
        for p in paths:
            if p.is_file():return str(p.resolve())
        raise NativeCompatError('CPython SQLite runtime was not found')
    # dlsym resolves the SQLite dependency already used by CPython. No search
    # of unrelated user directories, additional download or global setting.
    return str(Path(getattr(_sqlite3,'__file__',sys.executable)).resolve())


def _query(query):
    hashes=[];times=[];offsets=[0]
    for h,ts in query.items():
        hashes.append(h);times.extend(ts);offsets.append(len(times))
    return (np.asarray(hashes,np.int64),np.asarray(offsets,np.uint64),np.asarray(times,np.int64))


def _array(ptr,size,width=1):
    if not size:return np.empty((0,width),np.int64) if width>1 else np.empty(0,np.int64)
    if not ptr:raise NativeCompatError('Invalid NPC result pointer')
    return _native_array(ptr,(size,width) if width>1 else (size,))


class _Result:
    def __init__(self,lib,status,handle):
        self.lib,self.handle=lib,handle
        if status or not handle:
            self.close();raise NativeCompatError(f'NPC native calculation failed (status {status})')
        v=_View()
        if lib.gs_npc_vote_view(handle,ct.byref(v)):
            self.close();raise NativeCompatError('Invalid NPC result')
        self.keys=_array(v.keys,v.groups,2)
        self.offsets=_array(v.offsets,v.groups+1)
        self.hits=_array(v.pairs,v.hits,2)
        self.score_keys=_array(v.score_keys,v.scores,2)
        self.score_values=_array(v.score_values,v.scores)

    def close(self):
        if self.handle:
            self.lib.gs_npc_vote_free(self.handle);self.handle=None

    def __del__(self):self.close()


class _Votes:
    def __init__(self,result):self.result=result
    def __len__(self):return len(self.result.keys)
    def __iter__(self):
        # Retain the result owner while callers iterate a temporary vote view.
        for row in self.result.keys:yield tuple(map(int,row))
    def get(self,key,default=None):
        r=self.result;slot=r.lib.gs_npc_vote_slot(r.handle,*key)
        if slot==2**64-1:return default
        a,b=map(int,r.offsets[slot:slot+2])
        return [tuple(row) for row in r.hits[a:b].tolist()]


class _Scores:
    def __init__(self,result):self.result=result
    def __getitem__(self,key):return int(self.result.lib.gs_npc_score(self.result.handle,*key))
    def most_common(self):
        for key,count in zip(self.result.score_keys,self.result.score_values):
            yield tuple(map(int,key)),int(count)


def packed_probe(index, query, minimum, expected):
    """Preserve the original evidence floor, score ties and switch evidence."""
    backend = _backend()
    if not hasattr(backend, 'gs_packed_probe'):
        return None
    counts = _index_array(index.counts, 'counts', (2,4))
    offsets = _index_array(index.offsets, 'offsets', (4,8))
    packed = _index_array(index.packed, 'packed', (4,))
    if len(offsets) != len(counts)+1:
        raise NativeCompatError('Invalid packed probe directory')
    h, o, t = _query(query)
    handle = ct.c_void_p()
    status = backend.gs_packed_probe(
        counts.ctypes.data, counts.itemsize, len(counts), offsets.ctypes.data, offsets.itemsize,
        packed.ctypes.data, len(packed), index.frame_bits, index.cap,
        h.ctypes.data, o.ctypes.data, len(h), t.ctypes.data, len(t),
        minimum, expected, ct.byref(handle))
    result = _Result(backend, status, handle)
    return _Votes(result), _Scores(result)


class NativeNpcLibrary(Library):
    """Original evidence algorithm with native peak loops, lookup and voting."""
    def __init__(self,path,cfg,backend,index=None):
        super().__init__(path,cfg,readonly=True)
        self.native_backend=backend;self.native_handle=ct.c_void_p()
        self.index=index
        self.probe_index=index
        self.track_postings=getattr(index,'track_postings',None)
        try:
            if index is None:
                status=backend.gs_npc_open(_sqlite_runtime().encode('utf-8'),
                    Path(path).resolve().as_uri().encode('utf-8'),cfg.max_postings,ct.byref(self.native_handle))
            else:
                if not hasattr(backend,'gs_npc_open_index'):
                    raise NativeCompatError('NPC packed storage requires the updated native library')
                if not index.meta.get('full_postings') or index.cap!=cfg.max_postings:
                    raise NativeCompatError('NPC packed storage requires all original postings and the original cap')
                counts=_index_array(index.counts,'counts',(2,4))
                offsets=_index_array(index.offsets,'offsets',(4,8))
                packed=_index_array(index.packed,'packed',(4,))
                self._index_arrays=counts,offsets,packed  # C++ borrows these immutable mapped arrays.
                status=backend.gs_npc_open_index(counts.ctypes.data,counts.dtype.itemsize,len(counts),
                    offsets.ctypes.data,offsets.dtype.itemsize,len(offsets),packed.ctypes.data,len(packed),
                    index.frame_bits,cfg.max_postings,ct.byref(self.native_handle))
            if status or not self.native_handle:
                raise NativeCompatError(f'NPC native database open failed (status {status})')
            from .police_fingerprint import fast_analyzer
            self.an=fast_analyzer(cfg.density)
            self.overlap_an=fast_analyzer(cfg.overlap_density) if self.overlap_an is not None else None
        except BaseException:
            self.close();raise

    def close(self):
        if getattr(self,'native_handle',None):
            self.native_backend.gs_npc_close(self.native_handle);self.native_handle=None
        super().close()

    def _result(self,name,*args):
        if not self.native_handle:raise NativeCompatError('NPC native library is closed')
        handle=ct.c_void_p()
        status=getattr(self.native_backend,name)(self.native_handle,*args,ct.byref(handle))
        return _Result(self.native_backend,status,handle)

    def _calculate(self,query,tracks=None):
        h,o,t=_query(query);ns=np.asarray(tracks if tracks is not None else [],np.int64)
        return self._result('gs_npc_votes',h.ctypes.data,o.ctypes.data,len(h),t.ctypes.data,len(t),
                            int(tracks is not None),ns.ctypes.data,len(ns))

    def _votes(self,query):
        result=self._calculate(query)
        return _Votes(result),_Scores(result)

    def scoped_votes(self,query,tracks):return _Votes(self._calculate(query,tracks))

    def _postings(self,h):
        return self.index.lookup(h).tolist() if self.index is not None else super()._postings(h)

    def scoped_postings(self,h,tracks):
        return self.index.scoped_postings(h,tracks) if self.index is not None else super().scoped_postings(h,tracks)

    def _verify_position(self,n,y,center):
        if self.index is None:return super()._verify_position(n,y,center)
        from .overlap import verify_index_position
        return verify_index_position(self.track_postings or self.index,n,y,center)

    def scoped_times(self,h,n,first,last):
        result=self._result('gs_npc_times',h,n,first,last)
        return tuple(map(int,result.hits[:,1]))

    def scoped_support(self,query,n,center,cutoff):
        fresh={h:[t for t in ts if (t+(h&63))*HOP/self.cfg.rate>=cutoff] for h,ts in query.items()}
        h,o,t=_query(fresh)
        result=self._result('gs_npc_support',h.ctypes.data,o.ctypes.data,len(h),t.ctypes.data,len(t),n,center)
        return {tuple(row) for row in result.hits.tolist()}


def packed_index_path(path):
    """A converted NPC keeps its original DB filename and declares its sidecar."""
    candidate=Path(path).with_name('npc.postings.index.json')
    if not candidate.is_file():return None
    with closing(sqlite3.connect(Path(path).resolve().as_uri()+'?mode=ro',uri=True)) as db:
        row=db.execute("SELECT value FROM meta WHERE key='npc_postings'").fetchone()
    if row is None:return None
    if row[0]!=candidate.name:raise ValueError('Unknown NPC packed index declaration')
    return candidate


def open_npc_library(path,cfg,index=None):
    if index is None:
        declaration=packed_index_path(path)
        if declaration is not None:
            from .compact_postings import CompactPostings
            index=CompactPostings(declaration,path,cfg)
    backend=_backend()
    if backend is not None:return NativeNpcLibrary(path,cfg,backend,index)
    if index is not None:
        from .compact_postings import CompactLibrary
        return CompactLibrary(path,cfg,index)
    return None
