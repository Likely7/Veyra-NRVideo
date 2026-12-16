"""Stage the Windows x64 GameSub runtime next to a built Veyra player."""

import argparse
import hashlib
import json
from pathlib import Path
import shutil
import subprocess
import tempfile
import urllib.request
import zipfile
from package_hud import stage_hud
from python.gamesub.update_manager import BASE_REVISION, HOST_VERSION

SOURCE = Path(__file__).resolve().parent

PYTHON_URL = 'https://www.python.org/ftp/python/3.12.10/python-3.12.10-embed-amd64.zip'
PYTHON_SHA256 = '4acbed6dd1c744b0376e3b1cf57ce906f9dc9e95e68824584c8099a63025a3c3'
GTAVI_DB_RELEASE = '2026-12-03-r3'
GTAVI_DBS = (
    (
        'Radio_library_CHS.zip',
        'GameSub/Radio_library_CHS.sqlite',
        'Radio_library_CHS.sqlite',
        f'https://github.com/liusihang/GTAVI-Radio-ZH/releases/download/{GTAVI_DB_RELEASE}/Radio_library_CHS.zip',
        '9c6ea4fea8fc10370198754bbae51ec077f444fff3063096e4ddf8ffbcb599c0',
    ),
    (
        'Radio_library_CHT.zip',
        'GameSub/Radio_library_CHT.sqlite',
        'Radio_library_CHT.sqlite',
        f'https://github.com/liusihang/GTAVI-Radio-ZH/releases/download/{GTAVI_DB_RELEASE}/Radio_library_CHT.zip',
        '7cf9a827e6393bb2e246a73b1b1592b8e3a6b962ffdaa92d939dab4ef023145d',
    ),
)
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
    'numba', 'llvmlite', 'llvmlite.libs',
}


def sha256_file(path):
    with path.open('rb') as stream:
        return hashlib.file_digest(stream, 'sha256').hexdigest()


def download_checked(url, dest, expected_sha256):
    if dest.is_file() and sha256_file(dest) == expected_sha256:
        return
    dest.parent.mkdir(parents=True, exist_ok=True)
    temporary = dest.with_suffix(dest.suffix + '.download')
    urllib.request.urlretrieve(url, temporary)
    actual = sha256_file(temporary)
    if actual != expected_sha256:
        temporary.unlink(missing_ok=True)
        raise ValueError(f'SHA256 mismatch for {dest.name}: {actual} != {expected_sha256}')
    temporary.replace(dest)


def prepare(runtime, libs, *, compact=False, db_cache=None):
    download_checked(PYTHON_URL, runtime, PYTHON_SHA256)
    libs.mkdir(parents=True, exist_ok=True)
    wheels = {**WHEELS, **(COMPACT_WHEELS if compact else {})}
    subprocess.run([
        'uv', 'pip', 'install', '--target', str(libs), '--python-version', '3.12',
        '--python-platform', 'x86_64-pc-windows-msvc', '--no-deps',
        *(f'{name}=={version}' for name, version in wheels.items()),
    ], check=True)
    if db_cache is not None:
        for archive_name, _, _, url, expected in GTAVI_DBS:
            download_checked(url, db_cache / archive_name, expected)


def copy_runtime(source, dest):
    if sha256_file(source) != PYTHON_SHA256:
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
                            ignore=shutil.ignore_patterns('__pycache__', '*.pyc', '.github', 'tests', 'include',
                                '*.h', '*.hpp', '*.c', '*.cpp', '*.lib', '*.a', '*.pdb', '*.obj'))
        elif path.is_file():
            shutil.copy2(path, dest / name)
    binaries = dest / '_sounddevice_data' / 'portaudio-binaries'
    for path in binaries.iterdir():
        if path.suffix in {'.dll', '.dylib'} and path.name not in {'libportaudio64bit.dll', 'libportaudio64bit-asio.dll'}:
            path.unlink()


def copy_databases(db_cache, dest):
    for archive_name, member, target_name, _, expected in GTAVI_DBS:
        archive_path = db_cache / archive_name
        if not archive_path.is_file():
            raise ValueError(f'缺少字幕数据库压缩包：{archive_path}。先用 --prepare --include-gtavi-db 下载。')
        if sha256_file(archive_path) != expected:
            raise ValueError(f'字幕数据库 SHA256 不匹配：{archive_path}')
        with zipfile.ZipFile(archive_path) as archive:
            with archive.open(member) as src, (dest / target_name).open('wb') as dst:
                shutil.copyfileobj(src, dst, length=1024 * 1024)


def stage(player_dir, runtime, libs, *, opus_dll=None, opus_license=None, resources=None, compact=False, db_cache=None, in_dir=False, native_dir=None, unified_police=None, update_host=None):
    player_dir = player_dir.resolve(strict=True)
    if update_host is not None and not HOST_VERSION.fullmatch(update_host):
        raise ValueError('Component update host must use the numeric release version')
    if (opus_dll is None) != (opus_license is None):
        raise ValueError('Supply both --opus-dll and --opus-license for police audio decoding')
    for path in (opus_dll, opus_license):
        if path is not None and not path.is_file():
            raise FileNotFoundError(path)
    def portable_root(path):
        marker = path / 'portable-package.txt'
        return (path / 'Veyra.exe').is_file() and marker.is_file() and marker.read_bytes() in (
            b'VEYRA_PORTABLE_V1\nNVIDIA\n', b'VEYRA_PORTABLE_V1\nAMD\n')
    if not in_dir:
        def portable_root(path):
            marker = path / 'portable-package.txt'
            return (path / 'Veyra.exe').is_file() and marker.is_file() and marker.read_bytes() in (
                b'VEYRA_PORTABLE_V1\nNVIDIA\n', b'VEYRA_PORTABLE_V1\nAMD\n')
        if (player_dir / 'veyra_qml_ui.exe').is_file():
            if player_dir.name == 'app' and portable_root(player_dir.parent):
                player_dir = player_dir.parent
            elif player_dir.parent.name == 'versions' and portable_root(player_dir.parent.parent):
                player_dir = player_dir.parent.parent
        elif not portable_root(player_dir):
            raise FileNotFoundError(f'Expected a Veyra portable root or veyra_qml_ui.exe under {player_dir}')
    if compact and (resources is None or not portable_root(player_dir)):
        raise ValueError('Compact resources require a resource manifest and the portable launcher')
    if unified_police is not None and resources is None:
        raise ValueError('--unified-police requires the base player --resources manifest')
    if resources is not None and native_dir is None:
        manifest = json.loads(Path(resources).read_text('utf-8-sig'))
        if unified_police is not None or any(row.get('enabled', True) and row.get('backend') == 'police_unified'
                                             for row in manifest['resources']):
            raise ValueError('The unified Windows police matcher requires --native-dir')
    native_files = []
    if native_dir is not None:
        for name in ('gamesub_compat.dll', 'gs_stream_native.dll'):
            path = Path(native_dir)/name
            if not path.is_file(): raise FileNotFoundError(path)
            native_files.append(path)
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
        for path in native_files:
            shutil.copy2(path, layout / 'app' / 'gamesub' / path.name)
        stage_hud(layout / 'ui')
        if update_host is not None:
            (layout / 'update-version.json').write_text(
                json.dumps({'plugin': BASE_REVISION, 'host': update_host}) + '\n', encoding='utf-8')
        if resources is not None:
            from stage_gamesub_resources import stage_resources
            stage_resources(resources, layout, compact=compact, unified_police=unified_police)
        if db_cache is not None:
            copy_databases(db_cache, layout)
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
                   help='Stage recognition data and any bundled subtitles from a source manifest')
    p.add_argument('--compact-resources', action='store_true',
                   help='Distribute one index and prepare byte-exact resources on first launch')
    p.add_argument('--unified-police', type=Path, help='Replace legacy police with the restored unified resource manifest')
    p.add_argument('--native-dir', type=Path, help='Optional install directory from the native recognition CMake build')
    p.add_argument('--include-gtavi-db', action='store_true',
                   help='Bundle the verified GTAVI-Radio-ZH CHS and CHT libraries')
    p.add_argument('--in-dir', action='store_true',
                   help='Stage directly under --player-dir for release packaging')
    p.add_argument('--update-host', help='Exact numeric release version used in the component feed')
    args = p.parse_args()
    runtime = args.cache / 'python.zip'
    libs = args.cache / 'libs'
    db_cache = args.cache / 'db' if args.include_gtavi_db else None
    try:
        if args.prepare:
            prepare(runtime, libs, compact=args.compact_resources, db_cache=db_cache)
        dest = stage(args.player_dir, runtime, libs,
                     opus_dll=args.opus_dll, opus_license=args.opus_license, resources=args.resources, compact=args.compact_resources,
                     db_cache=db_cache, in_dir=args.in_dir, native_dir=args.native_dir,
                     unified_police=args.unified_police, update_host=args.update_host)
    except (OSError, ValueError, subprocess.CalledProcessError, zipfile.BadZipFile) as exc:
        p.exit(1, f'{exc}\n')
    if args.include_gtavi_db:
        print(f'GameSub runtime and CHS/CHT subtitle libraries staged at {dest}.')
    elif args.resources is not None:
        print(f'GameSub runtime and resources staged at {dest}.')
    else:
        print(f'GameSub runtime staged at {dest}; place Radio_library_CHS.sqlite, '
              'Radio_library_CHT.sqlite or the legacy library.sqlite there.')


if __name__ == '__main__':
    main()
