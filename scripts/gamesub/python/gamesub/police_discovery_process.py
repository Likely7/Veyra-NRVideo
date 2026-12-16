"""Persistent police discovery workers. Only the parent can confirm a caption."""
from concurrent.futures import Future, TimeoutError as FutureTimeout
import dataclasses
import json
from pathlib import Path
import queue
import struct
import subprocess
import sys
import threading
import time



_HEADER = struct.Struct('<4sB3xII')
_MAGIC = b'GSDP'
_INIT, _PROPOSE, _RESET, _CLOSE, _RESIDUAL = 1, 2, 3, 4, 5
_MAX_REQUEST_JSON = 64 * 1024
_MAX_RESPONSE_JSON = 2 * 1024 * 1024
_MAX_PCM = 8 * 1024 * 1024
_MAX_ERROR = 2048


class DiscoveryProcessError(RuntimeError):
    pass


def _exact(stream, size):
    pieces = []
    while size:
        block = stream.read(size)
        if not block:
            raise EOFError('police discovery child pipe closed')
        pieces.append(block)
        size -= len(block)
    return b''.join(pieces)


def _read_packet(stream, *, response=False):
    magic, opcode, meta_size, pcm_size = _HEADER.unpack(_exact(stream, _HEADER.size))
    if (magic != _MAGIC or meta_size > (_MAX_RESPONSE_JSON if response else _MAX_REQUEST_JSON)
            or pcm_size > _MAX_PCM or (response and pcm_size)):
        raise DiscoveryProcessError('invalid police discovery frame')
    metadata = json.loads(_exact(stream, meta_size).decode('utf-8'))
    if not isinstance(metadata, dict):
        raise DiscoveryProcessError('police discovery metadata must be an object')
    return opcode, metadata, _exact(stream, pcm_size)


def _write_packet(stream, opcode, metadata, pcm=b'', *, response=False):
    encoded = json.dumps(metadata, separators=(',', ':'), allow_nan=False).encode('utf-8')
    if (len(encoded) > (_MAX_RESPONSE_JSON if response else _MAX_REQUEST_JSON)
            or len(pcm) > _MAX_PCM or (response and pcm)):
        raise DiscoveryProcessError('police discovery frame exceeds its limit')
    for block in (_HEADER.pack(_MAGIC, opcode, len(encoded), len(pcm)), encoded, pcm):
        remaining = memoryview(block)
        while remaining:
            written = stream.write(remaining)
            if not written:
                raise BrokenPipeError('police discovery pipe did not accept data')
            remaining = remaining[written:]
    stream.flush()


def _encode_proposals(values):
    output = {}
    for name, proposals in values.items():
        encoded = []
        for proposal in proposals:
            rows = []
            for row in proposal.rows:
                item = dict(row)
                item['hits'] = [list(pair) for pair in item.get('hits', ())]
                rows.append(item)
            encoded.append(dict(view=proposal.view, rows=rows,
                switch_evidence=dataclasses.asdict(proposal.switch_evidence)
                if proposal.switch_evidence is not None else None))
        output[name] = encoded
    return output


def _decode_proposals(values):
    from .fingerprint import Evidence, Match
    from .priority_verify import CandidateProposal
    output = {}
    for name, proposals in values.items():
        decoded = []
        for proposal in proposals:
            rows = []
            for item in proposal['rows']:
                row = dict(item)
                row['hits'] = {tuple(pair) for pair in row.get('hits', ())}
                rows.append(row)
            guard = proposal.get('switch_evidence')
            if guard is not None:
                guard = dict(guard)
                for key in ('discovery', 'continuation'):
                    if guard.get(key) is not None:
                        guard[key] = Match(**guard[key])
                guard = Evidence(**guard)
            decoded.append(CandidateProposal(proposal['view'], tuple(rows), guard))
        output[name] = tuple(decoded)
    return output


def _resource_spec(resource):
    return dict(id=resource.id, backend=resource.backend,
        database=str(resource.database.resolve()), index=str(resource.index.resolve()),
        config=dataclasses.asdict(resource.config), priority=resource.priority,
        revision=resource.revision,
        templates=str(resource.templates.resolve()) if resource.templates is not None else None,
        track_index=str(resource.track_index.resolve()) if resource.track_index is not None else None)


def _dependency_roots(app):
    # Distribution wheels live next to app/, not in a machine-wide site.
    candidates = [app.parent/'libs', Path(sys.executable).parent.parent/'libs']
    # Development and controlled tests use an explicit virtual environment.
    if sys.prefix != sys.base_prefix:
        prefix = Path(sys.prefix)
        candidates += [prefix/'Lib/site-packages',
                       prefix/'lib'/f'python{sys.version_info.major}.{sys.version_info.minor}'/'site-packages']
    return list(dict.fromkeys(str(path.resolve()) for path in candidates if path.is_dir()))


class _DiscoveryProcess:
    def __init__(self, provider):
        if getattr(provider, 'phase', None) not in ('fast', 'rescue') or getattr(provider, 'closed', False):
            raise ValueError('Only an open legacy provider can be isolated')
        self.by_id = dict(provider.by_id)
        self.resources = self.complete_resources = frozenset(provider.complete_resources)
        self.cfg = next(iter(self.by_id.values())).config
        if any((r.config.rate, r.config.window) != (self.cfg.rate, self.cfg.window)
               for r in self.by_id.values()):
            raise ValueError('Police discovery process requires a shared PCM rate/window')
        self.phase = provider.phase
        self.fast_scan = provider.fast_scan
        self.minimum_interval = getattr(provider, 'minimum_interval', 0.)
        self.rescue_provider = provider.rescue_provider
        self.last_diagnostics = {}
        self.startup_ms = None
        self.child_info = None
        self.closed = False
        self._rpc_lock = threading.Lock()
        self._busy = threading.Event()
        self._ready = Future()
        self._requests = queue.Queue()
        self._timeout = 30.
        app = Path(__file__).resolve().parent.parent
        child = Path(__file__).with_name('_police_discovery_child.py')
        command = [sys.executable, '-I', '-S', '-u', '-B', str(child), '--app', str(app)]
        for root in _dependency_roots(app):
            command += ['--dependency-root', root]
        options = {}
        if sys.platform == 'win32':
            options['creationflags'] = subprocess.CREATE_NO_WINDOW | subprocess.BELOW_NORMAL_PRIORITY_CLASS
        self._specs = [_resource_spec(r) for r in self.by_id.values()]
        self._started = time.perf_counter()
        # No stderr log, unbounded stderr reader or contamination of the protocol.
        # Child exceptions return a bounded diagnostic through the framed pipe.
        self.process = subprocess.Popen(command, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                        stderr=subprocess.DEVNULL, bufsize=0, **options)
        self.child_pid = self.process.pid
        self._thread = threading.Thread(target=self._io, name='GameSub-police-process', daemon=True)
        self._thread.start()
        # Initialization runs concurrently with the parent's six resource owners.
        # The first RPC waits for the real initialized response, not construction.
        provider.rescue_provider = None
        provider.close()

    def _exchange(self, opcode, metadata, pcm=b''):
        _write_packet(self.process.stdin, opcode, metadata, pcm)
        reply_opcode, reply, _ = _read_packet(self.process.stdout, response=True)
        if reply_opcode != (opcode | 128):
            raise DiscoveryProcessError('police discovery response differs from request')
        if not reply.get('ok'):
            raise DiscoveryProcessError(str(reply.get('error', 'child failed'))[:_MAX_ERROR])
        return reply

    def _io(self):
        pending = None
        try:
            info = self._exchange(_INIT, dict(resources=self._specs, phase=self.phase))
            self.startup_ms = (time.perf_counter()-self._started)*1000
            self.child_info = info
            self._ready.set_result(info)
            while True:
                item = self._requests.get()
                if item is None:
                    return
                opcode, metadata, pcm, pending = item
                reply = self._exchange(opcode, metadata, pcm)
                pending.set_result(reply)
                pending = None
                if opcode == _CLOSE:
                    return
        except BaseException as exc:
            error = DiscoveryProcessError(f'Police discovery process failed: {exc}')
            if not self._ready.done():
                self._ready.set_exception(error)
            if pending is not None and not pending.done():
                pending.set_exception(error)

    def _stop_process(self):
        if self.process.poll() is None:
            self.process.kill()
        try:
            self.process.wait(timeout=3)
        finally:
            for stream in (self.process.stdin, self.process.stdout):
                try: stream.close()
                except OSError: pass
            self._requests.put(None)

    def _rpc(self, opcode, metadata, pcm=b'', *, timeout=None):
        limit = self._timeout if timeout is None else timeout
        with self._rpc_lock:
            if self.closed:
                raise DiscoveryProcessError('Police discovery process is closed')
            self._busy.set()
            try:
                self._ready.result(timeout=limit)
                if self.process.poll() is not None:
                    raise DiscoveryProcessError(f'Police discovery child exited {self.process.returncode}')
                reply = Future()
                self._requests.put((opcode, metadata, pcm, reply))
                return reply.result(timeout=limit)
            except FutureTimeout as exc:
                self._stop_process()
                raise DiscoveryProcessError('Police discovery child timed out') from exc
            finally:
                self._busy.clear()

    def propose(self, group, window, resources):
        return self._search(group, window, resources, _PROPOSE)

    def propose_batches(self, group, window, resources):
        yield self.propose(group, window, resources)
        if self.phase == 'rescue' and any(len(v) == 1 for v in getattr(window, 'police_sources', {}).values()):
            yield self._search(group, window, resources, _RESIDUAL)

    def _search(self, group, window, resources, opcode):
        if group != 'police':
            return {}
        if self.closed:
            raise DiscoveryProcessError('Police discovery process is closed')
        wanted = [r for r in resources if r.id in self.complete_resources]
        if any(r != self.by_id[r.id] for r in wanted):
            raise ValueError('Isolated police resources changed without reconfiguration')
        active = [r.id for r in wanted if len(window.samples)/window.rate >= r.config.warmup]
        if not active:
            return {}
        started = time.perf_counter()
        # Reuse the actual window crop/resample, preserving original channels.
        import numpy as np
        pcm = np.ascontiguousarray(window.pcm(self.cfg, multichannel=True), dtype='<f4')
        prepared = time.perf_counter()
        reply = self._rpc(opcode, dict(sources=getattr(window, 'police_sources', {}) if opcode == _RESIDUAL else {},
            rate=self.cfg.rate, shape=list(pcm.shape),
            end=window.end, channel_mask=window.channel_mask,
            expected=getattr(window, 'expected', {}), resources=active), pcm.tobytes())
        result = _decode_proposals(reply['proposals'])
        if not set(result).issubset(active):
            raise DiscoveryProcessError('Police child returned an unrelated resource')
        self.last_diagnostics = dict(reply.get('diagnostics', {}), isolated_fast=self.phase == 'fast',
            child_pid=self.child_pid, child_work_ms=reply['work_ms'],
            parent_pcm_ms=(prepared-started)*1000,
            parent_roundtrip_ms=(time.perf_counter()-prepared)*1000, startup_ms=self.startup_ms)
        return result

    def reset(self):
        self._rpc(_RESET, {})
        self.last_diagnostics = {}

    def kill(self):
        self.closed = True
        self._stop_process()
        self._thread.join(timeout=1)

    def close(self):
        if self.closed:
            return
        # A cancelled startup or an in-flight job must not hold host shutdown.
        if self._busy.is_set() or not self._ready.done() or self._ready.exception() is not None:
            self.kill()
            return
        try:
            self._rpc(_CLOSE, {}, timeout=2.)
            self.process.wait(timeout=3)
        finally:
            self.closed = True
            self._stop_process()
            self._thread.join(timeout=1)


def make_isolated_fast(provider):
    """Keep legacy groups unchanged. Isolate expensive unified enhancement too."""
    from .compat_group import LegacyPoliceProvider
    if not isinstance(provider, LegacyPoliceProvider) or provider.phase != 'fast':
        raise TypeError('Expected fast LegacyPoliceProvider')
    split = provider.early_sequence and all(r.backend == 'police_unified' for r in provider.by_id.values())
    fast = _DiscoveryProcess(provider)
    if split:
        try:
            fast.rescue_provider = _DiscoveryProcess(fast.rescue_provider)
        except BaseException:
            fast.close()
            fast.rescue_provider.close()
            raise
    return fast
