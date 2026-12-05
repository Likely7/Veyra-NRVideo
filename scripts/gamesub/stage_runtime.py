"""Stage the Windows x64 GameSub runtime next to a built Veyra player."""

import argparse
import hashlib
from pathlib import Path
import shutil
import subprocess
import tempfile
import urllib.request
import zipfile
from package_hud import stage_hud

SOURCE = Path(__file__).resolve().parent

PYTHON_URL = 'https://www.python.org/ftp/python/3.12.10/python-3.12.10-embed-amd64.zip'
PYTHON_SHA256 = '4acbed6dd1c744b0376e3b1cf57ce906f9dc9e95e68824584c8099a63025a3c3'
WHEELS = {
    'cffi': '2.1.1', 'numpy': '2.5.5', 'psutil': '7.2.2', 'pycparser': '3.12',
    'scipy': '1.18.1', 'sounddevice': '0.5.6', 'soundfile': '0.14.0',
    'srt': '3.5.3', 'typing-extensions': '4.16.0', 'webvtt-py': '0.8.0',
    'pyaudiowpatch': '0.2.12.9',
    'numba': '0.68.1', 'llvmlite': '0.50.0',
}
COMPACT_WHEELS = {'zstandard': '0.25.0'}

MODULES = {
    'cffi', 'numpy', 'numpy.libs', 'psutil', 'pycparser', 'scipy', 'scipy.libs',
    '_sounddevice.py', '_sounddevice_data', 'sounddevice.py', '_soundfile.py',
    '_soundfile_data', 'soundfile.py', 'srt.py', 'srt_tools', 'typing_extensions.py',
    'webvtt', '_cffi_backend.cp312-win_amd64.pyd', 'licensing',
    'pyaudiowpatch', '_portaudiowpatch.cp312-win_amd64.pyd',
    'numba', 'llvmlite',
}


def prepare(runtime, libs, *, compact=False):
    if not runtime.is_file():
        runtime.parent.mkdir(parents=True, exist_ok=True)
        temporary = runtime.with_suffix('.download')
        urllib.request.urlretrieve(PYTHON_URL, temporary)
        temporary.replace(runtime)
    libs.mkdir(parents=True, exist_ok=True)
    wheels = {**WHEELS, **(COMPACT_WHEELS if compact else {})}
    subprocess.run([
        'uv', 'pip', 'install', '--target', str(libs), '--python-version', '3.12',
        '--python-platform', 'x86_64-pc-windows-msvc', '--no-deps',
        *(f'{name}=={version}' for name, version in wheels.items()),
    ], check=True)


def copy_runtime(source, dest):
    if hashlib.sha256(source.read_bytes()).hexdigest() != PYTHON_SHA256:
        raise ValueError(f'CPython 3.12.10 x64 嵌入包 SHA256 不匹配：{source}')
    with zipfile.ZipFile(source) as archive:
        archive.extractall(dest)
    (dest / 'python312._pth').write_text('python312.zip\n.\n../libs\n../app\nimport site\n', encoding='ascii')


def copy_libs(source, dest, *, compact=False):
    wheels = {**WHEELS, **(COMPACT_WHEELS if compact else {})}
    selected = MODULES | ({"zstandard"} if compact else set()) | {
        f'{name.replace("-", "_")}-{version}.dist-info' for name, version in wheels.items()
    }
    required = selected - {'licensing', 'srt_tools'}
    missing = sorted(name for name in required if not (source / name).exists())
    if missing:
        raise ValueError(f'缺少 Windows 库：{", ".join(missing)}。先用 --prepare 安装。')
    dest.mkdir()
    for name in sorted(selected):
        path = source / name
        if path.is_dir():
            shutil.copytree(path, dest / name,
                            ignore=shutil.ignore_patterns('__pycache__', '*.pyc', '.github', 'tests'))
        elif path.is_file():
            shutil.copy2(path, dest / name)
    binaries = dest / '_sounddevice_data' / 'portaudio-binaries'
    for path in binaries.iterdir():
        if path.suffix in {'.dll', '.dylib'} and path.name not in {'libportaudio64bit.dll', 'libportaudio64bit-asio.dll'}:
            path.unlink()


def stage(player_dir, runtime, libs, *, opus_dll=None, opus_license=None, resources=None, compact=False):
    player_dir = player_dir.resolve(strict=True)
    if (opus_dll is None) != (opus_license is None):
        raise ValueError('Supply both --opus-dll and --opus-license for police audio decoding')
    for path in (opus_dll, opus_license):
        if path is not None and not path.is_file():
            raise FileNotFoundError(path)
    def portable_root(path):
        marker = path / 'portable-package.txt'
        return (path / 'Veyra.exe').is_file() and marker.is_file() and marker.read_bytes() in (
            b'VEYRA_PORTABLE_V1\nNVIDIA\n', b'VEYRA_PORTABLE_V1\nAMD\n')
    if (player_dir / 'veyra_qml_ui.exe').is_file():
        if player_dir.parent.name == 'versions' and portable_root(player_dir.parent.parent):
            player_dir = player_dir.parent.parent
    elif not portable_root(player_dir):
        raise FileNotFoundError(f'Expected a Veyra portable root or veyra_qml_ui.exe under {player_dir}')
    if compact and (resources is None or not portable_root(player_dir)):
        raise ValueError('Compact resources require a resource manifest and the portable launcher')
    dest = player_dir / 'GameSub'
    if dest.exists():
        raise FileExistsError(f'{dest} already exists; keep a backup or choose a fresh player directory')
    with tempfile.TemporaryDirectory(prefix='.gamesub-', dir=player_dir) as temp:
        layout = Path(temp) / 'GameSub'
        layout.mkdir()
        copy_runtime(runtime, layout / 'runtime')
        copy_libs(libs, layout / 'libs', compact=compact)
        if opus_dll is not None:
            # OpusDecoder resolves the DLL beside the embedded Python executable.
            shutil.copy2(opus_dll, layout / 'runtime' / 'opus.dll')
            (layout / 'licenses').mkdir()
            shutil.copy2(opus_license, layout / 'licenses' / 'Opus-LICENSE.txt')
        shutil.copytree(SOURCE / 'python' / 'gamesub', layout / 'app' / 'gamesub',
                        ignore=shutil.ignore_patterns('__pycache__', '*.pyc'))
        shutil.copy2(SOURCE / 'engine.json', layout)
        stage_hud(layout / 'ui')
        if resources is not None:
            from stage_gamesub_resources import stage_resources
            stage_resources(resources, layout, compact=compact)
        layout.rename(dest)
    return dest


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--player-dir', type=Path, required=True)
    p.add_argument('--cache', type=Path, required=True,
                   help='Download cache for Python and Windows wheels, outside the source tree')
    p.add_argument('--prepare', action='store_true',
                   help='Download CPython and use uv to install the pinned Windows wheels')
    p.add_argument('--opus-dll', type=Path,
                   help='Optional x64 Opus DLL for original audio decoding; copied beside embedded Python')
    p.add_argument('--opus-license', type=Path,
                   help='License from the exact Opus source used for --opus-dll')
    p.add_argument('--resources', type=Path,
                   help='Stage the source manifest as flat police/music/npc/radio resource directories')
    p.add_argument('--compact-resources', action='store_true',
                   help='Distribute one index and prepare byte-exact resources on first launch')
    args = p.parse_args()
    runtime = args.cache / 'python.zip'
    libs = args.cache / 'libs'
    try:
        if args.prepare:
            prepare(runtime, libs, compact=args.compact_resources)
        dest = stage(args.player_dir, runtime, libs,
                     opus_dll=args.opus_dll, opus_license=args.opus_license, resources=args.resources, compact=args.compact_resources)
    except (OSError, ValueError, subprocess.CalledProcessError, zipfile.BadZipFile) as exc:
        p.exit(1, f'{exc}\n')
    if args.resources is not None:
        print(f'GameSub runtime and resources staged at {dest}.')
    else:
        print(f'GameSub runtime staged at {dest}; place Radio_library_CHS.sqlite, '
              'Radio_library_CHT.sqlite or the legacy library.sqlite there.')


if __name__ == '__main__':
    main()
