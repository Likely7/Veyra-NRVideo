"""ctypes access to the shared, incremental C++ police fingerprint frontend.

A new reference index must be built with this frontend. Existing landmark
indexes are deliberately incompatible. No reference audio is inferred from DCT.
"""
from functools import lru_cache
import ctypes as C
import json
import os
from pathlib import Path
import sys
import threading

import numpy as np

DLL_ENV = 'GAMESUB_STREAM_NATIVE_DLL'
SAMPLE_RATE = 11025
HOP = 256


class StreamNativeError(RuntimeError):
    pass


def _library_path():
    configured = os.environ.get(DLL_ENV)
    if configured:
        path = Path(configured).resolve()
        if not path.is_file():
            raise StreamNativeError(f'{DLL_ENV} does not name a file: {path}')
        return path
    name = 'gs_stream_native.dll' if sys.platform == 'win32' else ('libgs_stream_native.dylib' if sys.platform == 'darwin' else 'libgs_stream_native.so')
    module = Path(__file__).resolve()
    for path in (module.with_name(name), module.parents[1]/'native'/name,
                 module.parents[2]/'native'/name,
                 module.parents[2]/'native/stream/build'/name,
                 module.parents[2]/'native/stream/build/Release'/name):
        if path.is_file():
            return path
    raise StreamNativeError(f'Native stream library is missing; set {DLL_ENV} to the compiled library')


@lru_cache(maxsize=4)
def _load(path):
    lib = C.CDLL(str(path))
    specs = {
        'gs_stream_error': (C.c_char_p, []),
        'gs_stream_index_open': (C.c_void_p, [C.c_char_p]),
        'gs_stream_index_close': (None, [C.c_void_p]),
        'gs_stream_catalog': (C.c_char_p, [C.c_void_p]),
        'gs_stream_session_new': (C.c_void_p, [C.c_void_p, C.c_uint32, C.c_double, C.c_uint32, C.c_uint32, C.c_uint32, C.c_uint64]),
        'gs_stream_session_close': (None, [C.c_void_p]),
        'gs_stream_push': (C.c_int64, [C.c_void_p, C.POINTER(C.c_float), C.c_uint64, C.c_int64]),
        'gs_stream_reset': (C.c_int, [C.c_void_p]),
        'gs_stream_query': (C.c_char_p, [C.c_void_p]),
        'gs_stream_status': (C.c_char_p, [C.c_void_p]),
        'gs_stream_builder_new': (C.c_void_p, [C.c_char_p, C.c_uint32, C.c_uint64]),
        'gs_stream_builder_add': (C.c_int, [C.c_void_p, C.c_char_p, C.c_char_p, C.POINTER(C.c_float), C.c_uint64]),
        'gs_stream_builder_finish': (C.c_int, [C.c_void_p]),
        'gs_stream_builder_close': (None, [C.c_void_p]),
    }
    for name, (result, args) in specs.items():
        fn = getattr(lib, name)
        fn.restype, fn.argtypes = result, args
    return lib


def _check(lib, result, *, negative=False):
    if result is None or (result < 0 if negative else not result):
        raise StreamNativeError((lib.gs_stream_error() or b'Native stream operation failed').decode('utf-8', 'replace'))
    return result


def _pcm(samples):
    data = np.asarray(samples, dtype=np.float32)
    if data.ndim != 1:
        raise ValueError('Stream PCM must be one independent mono view')
    if not np.isfinite(data).all():
        raise ValueError('Stream PCM must contain finite samples')
    return np.ascontiguousarray(data)


class _Handle:
    _close_name = ''

    def _require(self):
        if self._handle is None:
            raise StreamNativeError('Native stream object is closed')
        return self._handle

    def close(self):
        with self._lock:
            if self._handle is not None:
                getattr(self._lib, self._close_name)(self._handle)
                self._handle = None

    def __enter__(self):
        self._require()
        return self

    def __exit__(self, *_):
        self.close()

    def __del__(self):
        if getattr(self, '_handle', None) is not None:
            self.close()


class StreamIndex(_Handle):
    """Read-only mapped index containing complete per-library track catalogs."""
    _close_name = 'gs_stream_index_close'

    def __init__(self, path):
        self.path = Path(path).resolve()
        self._catalog = None
        self._handle = None
        self._lock = threading.RLock()
        self._lib = _load(_library_path())
        self._handle = _check(self._lib, self._lib.gs_stream_index_open(os.fsencode(self.path)))

    @property
    def catalog(self):
        with self._lock:
            self._require()
            if self._catalog is None:
                self._catalog = json.loads(_check(self._lib, self._lib.gs_stream_catalog(self._handle)))
            return self._catalog

    def track_ids(self, library_id):
        catalog = self.catalog
        if library_id not in catalog:
            raise KeyError(library_id)
        return catalog[library_id]

    @property
    def library_ids(self):
        return tuple(self.catalog)

    def new_session(self, sample_rate=SAMPLE_RATE, window_seconds=2.35, min_votes=6,
                    max_candidates=3, max_postings=1000, vote_budget=2_000_000):
        with self._lock:
            handle = _check(self._lib, self._lib.gs_stream_session_new(self._require(),
                int(sample_rate), float(window_seconds), int(min_votes), int(max_candidates),
                int(max_postings), int(vote_budget)))
            return StreamSession(self, handle)

    session = new_session


class StreamSession(_Handle):
    """One audio view: sample zero is reset's origin; all pushes are continuous.

    Position is at the current consumed input end, including finite frontend
    lookahead. `evidence_serial` only advances when newer contributing target
    frames exist. An incomplete vote window must not count as negative evidence.
    """
    _close_name = 'gs_stream_session_close'

    def __init__(self, index, handle):
        self.index, self._lib, self._handle = index, index._lib, handle
        self._lock = threading.RLock()

    def push(self, samples, start_sample=None):
        data = _pcm(samples)
        with self._lock:
            result = self._lib.gs_stream_push(self._require(), data.ctypes.data_as(C.POINTER(C.c_float)),
                len(data), -1 if start_sample is None else int(start_sample))
            return _check(self._lib, result, negative=True)

    def query(self):
        with self._lock:
            return json.loads(_check(self._lib, self._lib.gs_stream_query(self._require())))

    @property
    def diagnostics(self):
        with self._lock:
            return json.loads(_check(self._lib, self._lib.gs_stream_status(self._require())))

    @property
    def complete(self):
        return self.diagnostics['complete']

    @property
    def samples_seen(self):
        return self.diagnostics['samples_seen']

    def reset(self):
        with self._lock:
            _check(self._lib, self._lib.gs_stream_reset(self._require()), negative=True)

    gap = reset


class StreamIndexBuilder(_Handle):
    """Feed true reference PCM directly; sorted chunks bound posting memory.

    `add_track(library_id, audio_id, pcm)` accepts decoded mono float32 at
    11025 Hz. Every supplied ID enters the catalog, including silent/short PCM.
    `finish()` merges disk chunks and atomically installs a new index file.
    """
    _close_name = 'gs_stream_builder_close'

    def __init__(self, output_path, sample_rate=SAMPLE_RATE, chunk_records=2_000_000):
        self.path = Path(output_path).resolve()
        self.path.parent.mkdir(parents=True, exist_ok=True)
        self._handle = None
        self._lock = threading.RLock()
        self._lib = _load(_library_path())
        self._handle = _check(self._lib, self._lib.gs_stream_builder_new(
            os.fsencode(self.path), int(sample_rate), int(chunk_records)))
        self.finished = False

    def add_track(self, library_id, audio_id, samples):
        data = _pcm(samples)
        with self._lock:
            _check(self._lib, self._lib.gs_stream_builder_add(self._require(),
                str(library_id).encode('utf-8'), str(audio_id).encode('utf-8'),
                data.ctypes.data_as(C.POINTER(C.c_float)), len(data)), negative=True)

    def finish(self):
        with self._lock:
            _check(self._lib, self._lib.gs_stream_builder_finish(self._require()), negative=True)
            self.finished = True
            return self.path
