"""Offline DCT references for police waveform verification.

Packets preserve the tested two-second codec split. Only the preparation
script sees source audio; the runtime reader has no asset decoder or fallback.
"""
from collections import OrderedDict
import json
import math
import struct
import zlib

import numpy as np
from scipy.fft import dct, idct

from .resource_files import TEMPLATE_FILES, bundle_paths

RATE = 11025
FORMAT = 'police-dct-templates-v1'
FILTER = 'butter4-300-3500-causal-emphasis09-v1'
HEADER = struct.Struct('<4sBBHIIHH')
ENTRY = np.dtype([('offset', '<u8'), ('bytes', '<u4')])


class FilteredReference(np.ndarray):
    """Reference already processed by WaveformVerifier's preparation filter."""


def _pack(values, bits):
    a = np.asarray(values, dtype=np.uint32).reshape(-1)
    planes = ((a[:, None] >> np.arange(bits, dtype=np.uint32)) & 1).astype(np.uint8)
    return np.packbits(planes.reshape(-1), bitorder='little').tobytes()


def _unpack(data, bits, count):
    a = np.unpackbits(np.frombuffer(data, np.uint8), bitorder='little')[:count*bits]
    return (a.reshape(count, bits).astype(np.uint32) << np.arange(bits, dtype=np.uint32)).sum(1)


def encode(filtered):
    """Encode already-filtered 11025 Hz PCM, byte-equivalent to the pilot."""
    n = len(filtered)
    if not n or not np.isfinite(filtered).all():
        raise ValueError('Waveform template requires finite, nonempty reference PCM')
    width, keep = (176, 176) if n < 2*RATE else (352, 2)
    blocks = math.ceil(n/width)
    x = np.pad(np.asarray(filtered, dtype=float), (0, blocks*width-n)).reshape(blocks, width)
    c = dct(x, type=2, norm='ortho', axis=1)
    if keep == width:
        selected, positions = c, b''
    else:
        indices = np.sort(np.argpartition(abs(c), width-keep, axis=1)[:, -keep:], axis=1)
        selected = np.take_along_axis(c, indices, axis=1)
        positions = _pack(indices, 9)
    scales = (np.max(abs(selected), axis=1)/7).astype('<f2')
    safe = np.maximum(scales.astype(float), np.finfo(np.float16).smallest_subnormal)
    q = np.clip(np.rint(selected/safe[:, None]), -7, 7).astype(np.int32)+7
    norms = np.sqrt(np.sum(x*x, axis=1)).astype('<f2')
    if not np.isfinite(scales).all() or not np.isfinite(norms).all():
        raise ValueError('Waveform template scale exceeds packet range')
    payload = norms.tobytes()+scales.tobytes()+positions+_pack(q, 4)
    return HEADER.pack(b'WVT1', 0, 4, width, n, blocks, keep, 4)+zlib.compress(payload, 9)


def decode(packet, *, max_samples):
    """Decode a bounded packet; malformed references fail the resource closed."""
    if len(packet) < HEADER.size:
        raise ValueError('Truncated waveform template header')
    magic, kind, levels, width, n, blocks, keep, bits = HEADER.unpack_from(packet)
    if (magic != b'WVT1' or kind != 0 or levels != 4 or bits != 4
            or width not in (176, 352) or not 0 < n <= max_samples
            or blocks != math.ceil(n/width)):
        raise ValueError('Invalid waveform template header')
    if (width, keep) != ((176, 176) if n < 2*RATE else (352, 2)):
        raise ValueError('Unknown waveform template codec')
    position_bytes = 0 if keep == width else math.ceil(blocks*keep*9/8)
    payload_bytes = 4*blocks+position_bytes+math.ceil(blocks*keep*4/8)
    try:
        inflater = zlib.decompressobj()
        payload = memoryview(inflater.decompress(packet[HEADER.size:], payload_bytes+1))
        if (len(payload) != payload_bytes or not inflater.eof
                or inflater.unused_data or inflater.unconsumed_tail):
            raise ValueError('Invalid waveform template payload length')
    except zlib.error as exc:
        raise ValueError('Corrupt waveform template payload') from exc
    norms = np.frombuffer(payload[:2*blocks], '<f2')
    scales = np.frombuffer(payload[2*blocks:4*blocks], '<f2').astype(float)
    if not np.isfinite(norms).all() or not np.isfinite(scales).all() or np.any(scales < 0):
        raise ValueError('Invalid waveform template scale')
    offset = 4*blocks
    if keep != width:
        indices = _unpack(payload[offset:offset+position_bytes], 9, blocks*keep).reshape(blocks, keep)
        if np.any(indices >= width) or np.any(np.diff(indices.astype(np.int32), axis=1) <= 0):
            raise ValueError('Invalid waveform template coefficient positions')
    offset += position_bytes
    q = _unpack(payload[offset:], 4, blocks*keep).reshape(blocks, keep).astype(np.int32)
    if np.any(q > 14):
        raise ValueError('Invalid waveform template coefficient value')
    selected = (q-7)*scales[:, None]
    if keep == width:
        c = selected
    else:
        c = np.zeros((blocks, width), dtype=float)
        np.put_along_axis(c, indices, selected, axis=1)
    return idct(c, type=2, norm='ortho', axis=1).reshape(-1)[:n].view(FilteredReference)


class TemplateReferences:
    """Seek packets by the immutable library's track number; bounded PCM cache."""
    def __init__(self, db, directory, rate):
        self.db = db
        paths = bundle_paths(directory, TEMPLATE_FILES)
        self.meta = json.loads(paths['templates.json'].read_text('utf-8'))
        observed = dict(db.execute('SELECT key,value FROM meta'))
        count, maximum = db.execute('SELECT count(*),max(n) FROM tracks').fetchone()
        if (rate != RATE or self.meta.get('format') != FORMAT or self.meta.get('filter') != FILTER
                or self.meta.get('rate') != rate or self.meta.get('tracks') != count
                or self.meta.get('max_track') != maximum
                or any(self.meta.get(key) != observed.get(key) for key in ('resource_id','audio_revision','fingerprint'))):
            raise ValueError('Waveform templates differ from the library/configuration')
        self.entries = np.load(paths['entries.npy'], mmap_mode='r', allow_pickle=False)
        if self.entries.dtype != ENTRY or self.entries.shape != (maximum+1,):
            self.entries._mmap.close()
            raise ValueError('Incomplete waveform template index')
        if paths['packets.bin'].stat().st_size != self.meta['packet_bytes']:
            self.entries._mmap.close()
            raise ValueError('Incomplete waveform template data')
        self.stream = paths['packets.bin'].open('rb')
        self.pcm = OrderedDict()

    def __call__(self, audio_id):
        if audio_id in self.pcm:
            self.pcm.move_to_end(audio_id)
            return self.pcm[audio_id]
        row = self.db.execute('SELECT n,duration FROM tracks WHERE id=?', (audio_id,)).fetchone()
        if row is None:
            return None
        n, duration = row
        entry = self.entries[n]
        first, size = int(entry['offset']), int(entry['bytes'])
        if size < HEADER.size or first+size > self.meta['packet_bytes']:
            raise ValueError(f'Missing waveform template: {audio_id}')
        self.stream.seek(first)
        packet = self.stream.read(size)
        if len(packet) != size:
            raise ValueError(f'Truncated waveform template: {audio_id}')
        x = decode(packet, max_samples=math.ceil(duration*RATE)+RATE)
        self.pcm[audio_id] = x
        while len(self.pcm) > 32:
            self.pcm.popitem(last=False)
        return x

    def close(self):
        self.stream.close()
        self.entries._mmap.close()
        self.pcm.clear()
