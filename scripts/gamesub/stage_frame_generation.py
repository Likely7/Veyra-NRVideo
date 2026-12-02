# SPDX-License-Identifier: GPL-3.0-only
"""Stage pinned frame-generation dependencies from their verified release archives."""

import argparse
import hashlib
import json
from pathlib import Path
import shutil
import subprocess
import sys
from tempfile import TemporaryDirectory
from urllib.request import Request, urlopen
from zipfile import ZipFile

AMD = 'https://raw.githubusercontent.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK/60f4ea81909200d8542eca14dccb2628b763a9a3/'
INTEL = 'https://raw.githubusercontent.com/intel/xess/8fe81bdbbaf00b3c1b733fd0d830c333dc84e6f0/'
PRACTICAL = 'https://raw.githubusercontent.com/hzwer/Practical-RIFE/bbfd2ea90910789a860ea3e2b32a240cd577b75e/'
VSMLRT = 'https://raw.githubusercontent.com/AmusementClub/vs-mlrt/06cee6f29b55f032aedd597901c58f6784984a8d/'
MODEL_RELEASE = 'https://github.com/AmusementClub/vs-mlrt/releases/download/external-models/'
CUDA_WHEEL = 'https://files.pythonhosted.org/packages/30/a5/a515b7600ad361ea14bfa13fb4d6687abf500adc270f19e89849c0590492/nvidia_cuda_runtime_cu12-12.8.90-py3-none-win_amd64.whl'
CUDA_SHA256 = 'c0c6027f01505bfed6c3b21ec546f69c687689aad5f1a377554bc6ca4aa993a8'
NVIDIA_URL = 'https://github.com/Likely7/Veyra-NRVideo/releases/download/v2.2.2/Veyra-2.2.2-NVIDIA-win64-portable.zip'
NVIDIA_DONOR = 'f0cc58393401c72718a12c830f6dd60d1d924b937b0463eee1b2a9da3819c037'
NOTICE = 'licenses/frame-generation/'
REPORT = 'FRAME-GENERATION.json'

# The five GPU DLLs match the upstream Veyra 2.2.2 distributed bytes.
DOWNLOADS = (
    (AMD + 'Kits/FidelityFX/signedbin/amd_fidelityfx_loader_dx12.dll',
     'e2d85aa05a9bd9ed8b38935fdf5199372cca6f74c12015143bb6f945ee1608aa',
     'runtime_local/amd/fidelityfx/amd_fidelityfx_loader_dx12.dll'),
    (AMD + 'Kits/FidelityFX/signedbin/amd_fidelityfx_framegeneration_dx12.dll',
     '02297beedd285e822d3a64f314cf00faf378dcec0edc47ff0c4dd71b3a8c2f18',
     'runtime_local/amd/fidelityfx/amd_fidelityfx_framegeneration_dx12.dll'),
    (AMD + 'Kits/FidelityFX/signedbin/amd_fidelityfx_upscaler_dx12.dll',
     'd0dcccc74a43c44ba435b7a369b456e0970d8a4464e4bd683119b374f2c9fb46',
     'runtime_local/amd/fidelityfx/amd_fidelityfx_upscaler_dx12.dll'),
    (AMD + 'Kits/FidelityFX/docs/license.md',
     '6757f2fec461238da6f84f83536ec195e8c036b1773a06f6f34301b9ed8c0963', NOTICE + 'FidelityFX-LICENSE.md'),
    (AMD + '3rdpartynotice.md',
     '94401a90486d1b53b528bb7f845a7b8daf7227b60eb7c0fc3b8c5571ba202a27', NOTICE + 'FidelityFX-THIRD-PARTY.md'),
    (INTEL + 'bin/libxell.dll',
     'd2030dcd694fda8f2ec7e044b13e6db8f0b56d4ba9113a5efad334e3f3ded8c7', 'runtime_local/intel/experimental/libxell.dll'),
    (INTEL + 'bin/libxess_fg.dll',
     'ec5e0c65e075570c6ede72618bb666d0be0c2e10b2ea9762c0fe8cb8e375ab27', 'runtime_local/intel/experimental/libxess_fg.dll'),
    (INTEL + 'LICENSE.txt',
     '784be42c39a4a4d03cf85d88e15e59d75828fca773ce45b8dbfffbd7eaf208df', NOTICE + 'XeSS-LICENSE.txt'),
    (INTEL + 'third-party-programs.txt',
     'e8d8899dbfc4de0e8ca25560be9358e03c1405d7c956d20a1838c3c709b9b51c', NOTICE + 'XeSS-THIRD-PARTY.txt'),
    (PRACTICAL + 'LICENSE',
     '7932fb49341512b959b1744a6d9cbb39e5a1ec89da438a34d0454d5d8df9fecd', NOTICE + 'Practical-RIFE-LICENSE.txt'),
    (VSMLRT + 'LICENSE',
     '3972dc9744f6499f0f9b2dbf76696f2ae7ad8af9b23dde66d6af86c9dfb36986', NOTICE + 'vs-mlrt-LICENSE.txt'),
)
MODELS = {
    'rife_v4.26': 'dfdabd84a2a3db773f87604b8cc255e94a6a72f13550d910ccd3b4ee2606cd4f',
    'rife_v4.22_lite': 'e7c3872fd217663911f0b89a5940bdc314f5a061fd5fa8639fd1674d31d2f1cf',
}
NUGET = (
    ('ort/runtimes/win-x64/native/onnxruntime.dll',
     'e7eedec6a6f26dc39dc948276a75ef6d2bee3fff944d874ceed0bbd3b97bff40', 'runtime/rife/onnxruntime.dll'),
    ('ort/runtimes/win-x64/native/onnxruntime_providers_shared.dll',
     '265c8daf29637cb259cac8be9f08f2cd45f3883f0f0e4949cbfddd5b4cbec3b6', 'runtime/rife/onnxruntime_providers_shared.dll'),
    ('ort/LICENSE', 'c250d6278f0b47a6439fb7592b08b58a55eb9f535aa49a1db63211c3f982b674', NOTICE + 'ONNXRuntime-LICENSE.txt'),
    ('ort/ThirdPartyNotices.txt',
     'fb0af774b4d7cffc5b9d046f2aaeade2f37df2f80abf8033c95dfffcc77a8866', NOTICE + 'ONNXRuntime-THIRD-PARTY.txt'),
    ('dml/bin/x64-win/DirectML.dll',
     '9c9e6d822561c6c41b90e6994b3e8857cf1d66dbfb1e0c4c799c7c89b4e92da1', 'runtime/rife/DirectML.dll'),
    ('dml/LICENSE.txt', 'a05138e3a085ff60a44881eedfa58dccb03ecc1d7b1f6ae888418e8c2fec4b8d', NOTICE + 'DirectML-LICENSE.txt'),
    ('dml/ThirdPartyNotices.txt',
     '2c95795c13ff48a58b6ed916f37901c23d964b5d9d601af422f17ad2172e7950', NOTICE + 'DirectML-THIRD-PARTY.txt'),
)


def sha(path):
    with path.open('rb') as payload:
        return hashlib.file_digest(payload, 'sha256').hexdigest()


def require_hash(path, expected):
    got = sha(path)
    if got != expected:
        raise ValueError(f'{path.name}: SHA-256 {got}, expected {expected}')


def fetch(cache, url, expected, cache_name=None):
    path = cache / (cache_name or url.rsplit('/', 1)[-1])
    if not path.exists():
        cache.mkdir(parents=True, exist_ok=True)
        with TemporaryDirectory(dir=cache) as td:
            part = Path(td) / path.name
            request = Request(url, headers={'User-Agent': 'Veyra-GameSub frame generation staging'})
            with urlopen(request, timeout=90) as src, part.open('wb') as out:
                shutil.copyfileobj(src, out, 1 << 20)
            require_hash(part, expected)
            part.replace(path)
    require_hash(path, expected)
    return path


def install(source, stage, rel):
    target = stage / rel
    if target.exists():
        if sha(target) != sha(source):
            raise FileExistsError(f'Refusing to replace a different staged file: {target}')
    else:
        target.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(source, target)
    return {'path': rel, 'bytes': target.stat().st_size, 'sha256': sha(target)}


def stage_cuda(cache, output):
    wheel = fetch(cache, CUDA_WHEEL, CUDA_SHA256)
    output.mkdir(parents=True, exist_ok=True)
    with ZipFile(wheel) as archive:
        content = archive.read('nvidia/cuda_runtime/include/cuda.h')
    (output / 'cuda.h').write_bytes(content)
    print(f'CUDA 12.8 driver declarations for the VFG build: {output / "cuda.h"}')


def write_report(stage, report):
    (stage / REPORT).write_text(json.dumps(report, indent=2) + '\n', encoding='utf-8')


def stage_public(stage, cache, ort_root, tar):
    import numpy as np
    import onnx
    import onnxruntime as ort

    receipt = []
    for url, digest, rel in DOWNLOADS:
        receipt.append(install(fetch(cache, url, digest, Path(rel).name), stage, rel) | {'source': url})
    for member, digest, rel in NUGET:
        source = ort_root / member
        require_hash(source, digest)
        receipt.append(install(source, stage, rel) | {'source': member})

    with TemporaryDirectory(dir=cache) as td:
        inputs = Path(td) / 'rife_v2'
        inputs.mkdir()
        for model, digest in MODELS.items():
            archive = fetch(cache, MODEL_RELEASE + model + '.7z', digest)
            member = f'rife_v2/{model}.onnx'
            with (Path(td) / member).open('wb') as out:
                subprocess.run([tar, '-xOf', str(archive), member], stdout=out, check=True)
        subprocess.run([sys.executable, str(Path(__file__).resolve().parents[2] / 'tools/rife_models/make_rife_models.py'), td, td], check=True)
        for model, digest in MODELS.items():
            name = model + '_fp16.onnx'
            source = Path(td) / name
            onnx.checker.check_model(str(source))
            graph = onnx.load(source).graph
            if [i.name for i in graph.input] != ['img0', 'img1', 'timestep']:
                raise ValueError(f'{name}: does not match Veyra’s three-input RIFE contract')
            options = ort.SessionOptions()
            options.intra_op_num_threads = 2
            session = ort.InferenceSession(str(source), options, providers=['CPUExecutionProvider'])
            black = np.zeros((1, 3, 128, 128), dtype=np.float32)
            time = np.full((1, 1, 128, 128), .5, dtype=np.float32)
            result, = session.run(['output'], {'img0': black, 'img1': black + .5, 'timestep': time})
            if result.shape != black.shape or not np.isfinite(result).all():
                raise ValueError(f'{name}: invalid output from the 128×128 inference probe')
            print(f'{name}: ONNX validation and CPU inference passed')
            receipt.append(install(source, stage, 'runtime/rife/' + name) |
                           {'source': MODEL_RELEASE + model + '.7z', 'source_sha256': digest})
    write_report(stage, {'bundled': ['FSR 3.1 / FSR 4 ML', 'XeSS FG', 'RIFE 2X/3X'],
                         'from_driver': ['AMD AMF FRC'], 'from_vendor_on_demand': ['ANR FG'],
                         'optional_local': ['NVIDIA DLSS / VFG'], 'files': receipt})
    print(f'Validated {len(receipt)} frame-generation runtime, model and notice files')


def stage_local_nvidia(stage, source, full=False):
    require_hash(source, NVIDIA_DONOR)
    report = json.loads((stage / REPORT).read_text(encoding='utf-8'))
    required = {
        'runtime/config/ngx-local.json',
        'runtime/experimental/nvngx_truehdr.dll',
        'runtime/experimental/nvngx_vsr.dll',
        'licenses/NVIDIA_RTX_VIDEO_SDK_LICENSE.pdf',
        'licenses/NVIDIA_OPTICAL_FLOW_SDK_LICENSE.pdf',
        'licenses/NVIDIA_NIS_MIT.txt',
        'runtime/experimental/nvngx_dlss.dll',
        'runtime/experimental/nvngx_dlssg.dll',
        'runtime/experimental/dlssg-lite/nvngx_dlssg.dll',
        'runtime/experimental/fallback-dlssg-310.7/nvngx_dlssg.dll',
        'runtime/experimental/release-runtime-manifest.json',
        'runtime/nvidia-vfg/cudart64_12.dll',
        'runtime/nvidia-vfg/NVCVImage.dll',
        'runtime/nvidia-vfg/nvngxruntime.dll',
        'runtime/nvidia-vfg/NVVideoEffects.dll',
        'runtime/nvidia-vfg/nvVFXVideoFrameGeneration.dll',
        'runtime/nvidia-vfg/nvVFXVideoSuperRes.dll',
        'runtime/nvidia-vfg/nvngx_vsr.dll',
        'vfg-runtime-manifest.json',
        'licenses/NVIDIA-DLSS-SDK-310.9.16-LICENSE.txt',
        'licenses/NVIDIA_RTX_SDK_LICENSE.txt',
        'licenses/DLSSG-Transfusion-MIT.txt',
        'licenses/RTX30-Broadcast-FrameGen-MIT.txt',
        'licenses/RTX40MFG_LICENSE.txt',
    }
    nr = {'runtime/experimental/nr-original/nvngx_dlssnr.dll', 'runtime/experimental/nr-ampere/nvngx_dlssnr.dll'}
    if full:
        required |= nr
    prefixes = ('runtime/experimental/dlssg-kernels/', 'licenses/nvidia-vfg/')
    base = 'Veyra-2.2.2-NVIDIA-win64-portable/versions/2.2.2/'
    with ZipFile(source) as archive, TemporaryDirectory(dir=stage.parent) as td:
        names = {i.filename.removeprefix(base): i for i in archive.infolist()
                 if not i.is_dir() and i.filename.startswith(base)}
        runtime = {n for n in names if n.startswith(('runtime/experimental/', 'runtime/nvidia-vfg/', 'runtime/config/'))}
        if runtime - (required | nr | {n for n in names if n.startswith(prefixes)}):
            raise ValueError('The pinned NVIDIA component list is incomplete')
        if not required <= names.keys():
            raise ValueError(f'Official donor is missing: {sorted(required - names.keys())}')
        if not all(any(n.startswith(p) for n in names) for p in prefixes):
            raise ValueError('Official donor is missing its DLSS compatibility assets or VFG notices')
        receipt = []
        for rel in sorted(required | {n for n in names if n.startswith(prefixes)}):
            local = Path(td) / 'member'
            with archive.open(names[rel]) as src, local.open('wb') as out:
                shutil.copyfileobj(src, out, 1 << 20)
            receipt.append(install(local, stage, rel) | {'source': base + rel})
    features = ['NVIDIA DLSS Super Resolution / Frame Generation', 'NVIDIA VFG', 'NVIDIA RTX Video Super Resolution / HDR']
    if full:
        features.append('Veyra experimental NR profiles')
    report['bundled'] = list(dict.fromkeys(report['bundled'] + features))
    report.pop('optional_local', None)
    report['local_vendor_archive_sha256'] = NVIDIA_DONOR
    by_path = {row['path']:row for row in report['files']}
    by_path.update({row['path']:row for row in receipt})
    report['files'] = list(by_path.values())
    write_report(stage, report)
    print(f'Validated {len(receipt)} local NVIDIA files from the unchanged official donor')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest='mode', required=True)
    cuda = commands.add_parser('cuda-headers')
    cuda.add_argument('--cache', required=True, type=Path)
    cuda.add_argument('--output', required=True, type=Path)
    public = commands.add_parser('public')
    public.add_argument('--cache', required=True, type=Path)
    public.add_argument('--stage', required=True, type=Path)
    public.add_argument('--ort-root', required=True, type=Path)
    public.add_argument('--tar', default='tar')
    for mode in ('nvidia-release', 'complete-nvidia'):
        cmd = commands.add_parser(mode)
        cmd.add_argument('--stage', required=True, type=Path)
        cmd.add_argument('--donor', type=Path, help='Existing official v2.2.2 NVIDIA ZIP; omit to download from upstream')
    private = commands.add_parser('local-nvidia')
    private.add_argument('--stage', required=True, type=Path)
    private.add_argument('--donor', required=True, type=Path)
    args = parser.parse_args()
    if args.mode == 'cuda-headers':
        stage_cuda(args.cache, args.output)
        return
    if not (args.stage / 'veyra_qml_ui.exe').is_file():
        parser.error('--stage must contain the built Windows player')
    if args.mode == 'public':
        stage_public(args.stage, args.cache, args.ort_root, args.tar)
    elif args.donor:
        stage_local_nvidia(args.stage, args.donor, full=args.mode=='complete-nvidia')
    else:
        with TemporaryDirectory() as td:
            donor = fetch(Path(td), NVIDIA_URL, NVIDIA_DONOR)
            stage_local_nvidia(args.stage, donor, full=args.mode=='complete-nvidia')


if __name__ == '__main__':
    main()
