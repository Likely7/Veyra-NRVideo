"""Build and exercise the real streaming targets on a Windows CI runner."""
import argparse
import json
import os
from pathlib import Path
import re
import subprocess

ROOT = Path(__file__).resolve().parents[2]
BUILD = Path('C:/b')
PREFIX = Path('C:/v/installed/x64-windows-static')
VERSION = os.environ['VEYRA_FULL_VERSION']
# Nanopb invokes protoc again from Python, independently of CMake's PROTOC
# cache entry. Keep the pinned executable discoverable by that child too.
os.environ['PATH'] = 'C:/streaming/protoc/bin;' + os.environ['PATH']
TESTS = ['veyra_gamesub_host_tests', 'veyra_subtitle_overlay_tests',
         'veyra_update_checker_tests', 'veyra_remoteplay_feedback_wire_tests',
         'veyra_remoteplay_udp_buffer_tests', 'veyra_remoteplay_boundary_tests',
         'veyra_remoteplay_trigger_filter_tests', 'veyra_remoteplay_profile_tests',
         'veyra_moonlight_protocol_tests', 'veyra_moonlight_model_tests', 'veyra_xbox_tests',
         'veyra_xbox_web_gamepad_tests']


def run(*args, timeout=900):
    print('Running:', *map(str, args), flush=True)
    subprocess.run(list(map(str, args)), check=True, timeout=timeout)


def configure():
    os.environ['PKG_CONFIG_PATH'] = str(PREFIX / 'lib/pkgconfig')
    qt = os.environ['QT_ROOT_DIR']
    args = ['cmake', '--preset', 'x64-release', '-B', str(BUILD),
            '-DVEYRA_BUILD_QML_UI=ON', f'-DVEYRA_DISPLAY_VERSION={VERSION}',
            '-DVEYRA_UPDATE_PUBLIC_KEY=', '-DCMAKE_AUTOGEN_PARALLEL=2',
            '-DVEYRA_ENABLE_EXPERIMENTAL_DLSSNR=ON',
            f'-DVEYRA_DLSS_SDK_ROOT={ROOT}/third_party_local/nvidia/DLSS_SDK_310.9.16',
            '-DVEYRA_FFMPEG_ROOT=C:/v/installed/x64-windows',
            f'-DVEYRA_LIBASS_ROOT={PREFIX}', '-DVEYRA_LIBDOVI_ROOT=C:/dovi',
            '-DVEYRA_CUDA_DRIVER_INCLUDE_DIR=C:/cuda-hdr/nvidia/cuda_runtime/include',
            '-DVEYRA_ORT_DML_ROOT=C:/streaming/ort-sdk',
            '-DVEYRA_ENABLE_REMOTEPLAY=ON', '-DVEYRA_ENABLE_MOONLIGHT=ON', '-DVEYRA_ENABLE_XBOX=ON',
            '-DVEYRA_RP_CHIAKI_SOURCE_DIR=C:/streaming/chiaki-stage',
            '-DVEYRA_RP_CHIAKI_VERIFY_DIR=C:/streaming/chiaki-clean',
            '-DVEYRA_MOONLIGHT_SOURCE_DIR=C:/streaming/moonlight',
            f'-DCMAKE_PREFIX_PATH={PREFIX};{qt}', f'-DOPENSSL_ROOT_DIR={PREFIX}',
            '-DOPENSSL_USE_STATIC_LIBS=TRUE',
            '-DPKG_CONFIG_ARGN=--static',
            '-DPKG_CONFIG_EXECUTABLE=C:/v/installed/x64-windows/tools/pkgconf/pkgconf.exe',
            '-DPROTOC=C:/streaming/protoc/bin/protoc.exe',
            '-DPROTOBUF_PROTOC_EXECUTABLE=C:/streaming/protoc/bin/protoc.exe']
    run(*args)
    commands = subprocess.check_output(['ninja', '-C', str(BUILD), '-t', 'commands', 'veyra_qml_ui'], text=True)
    if 'NvOfSession.cpp' not in commands or 'NvOfSessionStub.cpp' in commands:
        raise RuntimeError('Required NVIDIA optical flow implementation is absent')
    # MSVC link commands may refer to a Ninja response file, not list their inputs.
    ninja = (BUILD / 'build.ninja').read_text(encoding='utf-8')
    link = re.search(r'^build veyra_qml_ui\.exe:.*?(?=\n\n|\Z)', ninja, re.M | re.S)
    if not link or not all(name in link.group() for name in
                           ('ffx_opticalflow_x64.lib', 'ffx_backend_dx12_x64.lib')):
        raise RuntimeError('Required AMD optical flow libraries are absent from the link rule')
    required = ['VEYRA_ENABLE_REMOTEPLAY', 'VEYRA_ENABLE_MOONLIGHT', 'VEYRA_ENABLE_XBOX',
                'VEYRA_HAS_NGX_CORE_CACHE', 'VEYRA_HAVE_CUDA_DRIVER_HEADERS',
                'VEYRA_HAS_RIFE_DML', 'VEYRA_HAS_FSR', 'VEYRA_HAS_XESS', 'VEYRA_HAS_AMF', 'VEYRA_HAS_AMD_OF']
    for flag in required:
        if not re.search(r'[/-]D' + flag + r'=1\b', commands):
            raise RuntimeError('Required compiled feature absent: ' + flag)
    (BUILD / 'streaming-features.json').write_text(json.dumps(required, indent=2))


def build():
    run('protoc', '--version', timeout=30)
    # Build each bounded dependency layer in parallel.
    for target in ('veyra_base', 'veyra_gfx', 'veyra_pipeline', 'veyra_media',
                   'veyra_sources', 'veyra_engine', 'veyra_qml_bridge', 'veyra_qml_ui',
                   'veyra_portable_launcher', 'veyra_update_worker', 'veyra_virtualcam_components', *TESTS):
        run('cmake', '--build', BUILD, '--parallel', str(max(2, min(8, os.cpu_count() or 2))), '--target', target)
    targets = subprocess.check_output(['ninja', '-C', str(BUILD), '-t', 'targets', 'all'], text=True)
    shaders = sorted({line.split(':')[0] for line in targets.splitlines() if line.startswith('veyra_shader_')})
    run('cmake', '--build', BUILD, '--parallel', str(max(2, min(8, os.cpu_count() or 2))), '--target', *shaders)



def test():
    os.environ['PATH'] = ';'.join((str(Path(os.environ['QT_ROOT_DIR']) / 'bin'),
                                 'C:/v/installed/x64-windows/bin', 'C:/dovi/bin', os.environ['PATH']))
    os.environ['QT_QPA_PLATFORM'] = 'offscreen'
    os.environ['PKG_CONFIG_PATH'] = str(PREFIX / 'lib/pkgconfig')
    results = []
    for name in TESTS:
        run(BUILD / (name + '.exe'), timeout=300)
        results.append(name)
    (BUILD / 'streaming-tests.json').write_text(json.dumps({'passed': results, 'hardware_tested': False}, indent=2))


if __name__ == '__main__':
    p = argparse.ArgumentParser()
    p.add_argument('phase', choices=['configure', 'build', 'test'])
    globals()[p.parse_args().phase]()
