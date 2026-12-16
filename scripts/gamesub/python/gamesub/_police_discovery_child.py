"""Private isolated CPU discovery process, launched only by the provider factory."""
import argparse
import os
from pathlib import Path
import sys
import time

p = argparse.ArgumentParser()
p.add_argument('--app', type=Path, required=True)
p.add_argument('--dependency-root', type=Path, action='append', default=[])
a = p.parse_args()
# -I -S prevents ambient PYTHONPATH/user/global site processing. Add only the
# same application and its bundled wheels, or the parent's explicit venv roots.
script_dir = str(Path(__file__).resolve().parent)
app = str(a.app.resolve())
roots = [str(path.resolve()) for path in a.dependency_root]
sys.path = [app, script_dir, *roots, *[path for path in sys.path if 'site-packages' not in path]]
output = sys.stdout.buffer
if sys.platform == 'win32':
    import msvcrt
    msvcrt.setmode(sys.stdin.fileno(), os.O_BINARY)
    msvcrt.setmode(output.fileno(), os.O_BINARY)
sys.stdout = sys.stderr
from gamesub.police_discovery_process import (
    _INIT, _PROPOSE, _RESIDUAL, _RESET, _CLOSE, _MAX_ERROR, _read_packet, _write_packet, _encode_proposals)

provider = None
resources = {}
try:
    while True:
        try:
            opcode, metadata, data = _read_packet(sys.stdin.buffer)
        except EOFError:
            break
        try:
            started = time.perf_counter()
            if opcode == _INIT:
                if provider is not None:
                    raise ValueError('duplicate police discovery initialization')
                import numpy as np
                from gamesub.config import Config
                from gamesub.resources import Resource
                from gamesub.multi import AudioWindow
                from gamesub.compat_group import LegacyPoliceProvider
                for spec in metadata['resources']:
                    spec = dict(spec)
                    spec['config'] = Config(**spec['config'])
                    spec['database'], spec['index'] = Path(spec['database']), Path(spec['index'])
                    if spec.get('track_index') is not None:
                        spec['track_index'] = Path(spec['track_index'])
                    if spec.get("templates") is not None:
                        spec["templates"] = Path(spec["templates"])
                    resource = Resource(**spec)
                    resources[resource.id] = resource
                provider = LegacyPoliceProvider(tuple(resources.values()), phase=metadata['phase'])
                if provider.rescue_provider is not None:
                    provider.rescue_provider.close()
                provider.rescue_provider = None
                provider._open()
                reply = dict(ok=True, pid=os.getpid(), loaded=sorted(provider.complete_resources),
                             isolated=sys.flags.isolated, no_site=sys.flags.no_site)
            elif provider is None:
                raise ValueError('police discovery is not initialized')
            elif opcode in (_PROPOSE, _RESIDUAL):
                shape = tuple(metadata['shape'])
                if (not 1 <= len(shape) <= 2 or type(shape[0]) is not int or shape[0] <= 0
                        or (len(shape) == 2 and (type(shape[1]) is not int or not 1 <= shape[1] <= 8))):
                    raise ValueError('invalid police discovery PCM shape')
                audio = np.frombuffer(data, dtype='<f4').reshape(shape)
                if not np.isfinite(audio).all():
                    raise ValueError('police discovery PCM is nonfinite')
                window = AudioWindow(audio, int(metadata['rate']), float(metadata['end']),
                                     int(metadata['channel_mask']))
                window.expected = metadata.get('expected', {})
                active = tuple(resources[name] for name in metadata['resources'])
                if opcode == _RESIDUAL:
                    window.police_sources = metadata['sources']
                    values = provider.residual(window, active)
                else:
                    values = provider.propose('police', window, active)
                reply = dict(ok=True, proposals=_encode_proposals(values),
                    diagnostics=provider.last_diagnostics, work_ms=(time.perf_counter()-started)*1000)
            elif opcode == _RESET:
                provider.reset()
                reply = dict(ok=True)
            elif opcode == _CLOSE:
                provider.close()
                reply = dict(ok=True)
            else:
                raise ValueError('unknown police discovery command')
            _write_packet(output, opcode | 128, reply, response=True)
            if opcode == _CLOSE:
                break
        except BaseException as exc:
            _write_packet(output, opcode | 128,
                dict(ok=False, error=f'{type(exc).__name__}: {exc}'[:_MAX_ERROR]), response=True)
finally:
    if provider is not None:
        provider.close()
