[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$Build,
    [Parameter(Mandatory)][string]$Qt,        # Qt 6.8.3, MSVC x64
    [Parameter(Mandatory)][string]$FFmpeg,    # matching patched 9.0.2 SDK
    [Parameter(Mandatory)][string]$LibDovi,   # libdovi 3.4.0
    [Parameter(Mandatory)][string]$OpenSSL,  # prefix containing include/ and lib/
    [Parameter(Mandatory)][string]$LibAss,   # 0.17.5, see -AssStatic
    [Parameter(Mandatory)][string]$OrtDml,   # ort/build/native/include + dml/include
    [Parameter(Mandatory)][string]$CudaDriver, # contains the pinned cuda.h for VFG
    [string]$DonorVirtualCamera,             # optional verified v2.2.2 virtualcam/ directory
    [switch]$AssStatic
)
$ErrorActionPreference = 'Stop'
$root=(Resolve-Path (Join-Path $PSScriptRoot '../..')).Path
foreach ($cmd in 'cmake','ninja','cl') { Get-Command $cmd -ErrorAction Stop | Out-Null }
foreach ($dir in $Qt,$FFmpeg,$LibDovi,$OpenSSL,$LibAss,$OrtDml) { if (-not (Test-Path -PathType Container -LiteralPath $dir)) { throw "Missing SDK prefix: $dir" } }
if (-not (Test-Path -PathType Leaf -LiteralPath (Join-Path $CudaDriver 'cuda.h'))) { throw "Missing CUDA driver headers: $CudaDriver" }
$src=(Resolve-Path (Join-Path $root 'third_party_local/nvidia/DLSS_SDK_310.9.16')).Path
$params=@('-S',$root,'-B',$Build,'-G','Ninja','-DCMAKE_BUILD_TYPE=Release','-DCMAKE_AUTOGEN_PARALLEL=2',
  '-DVEYRA_BUILD_QML_UI=ON','-DVEYRA_DISPLAY_VERSION=2.2.2-GameSub.2','-DVEYRA_UPDATE_PUBLIC_KEY=',
  '-DVEYRA_ENABLE_EXPERIMENTAL_DLSSNR=ON',"-DVEYRA_DLSS_SDK_ROOT=$src","-DVEYRA_FFMPEG_ROOT=$FFmpeg",
  "-DCMAKE_PREFIX_PATH=$Qt",'-DVEYRA_ENABLE_LIBDOVI=ON',"-DVEYRA_LIBDOVI_ROOT=$LibDovi",
  "-DOPENSSL_ROOT_DIR=$OpenSSL","-DVEYRA_ORT_DML_ROOT=$OrtDml","-DVEYRA_CUDA_DRIVER_INCLUDE_DIR=$CudaDriver",
  '-DVEYRA_ENABLE_REMOTEPLAY=OFF','-DVEYRA_ENABLE_MOONLIGHT=OFF','-DVEYRA_ENABLE_XBOX=OFF')
if ($AssStatic) { $params += "-DVEYRA_LIBASS_ROOT=$LibAss",'-DVEYRA_LIBASS_DYNAMIC_ROOT=' }
else { $params += "-DVEYRA_LIBASS_DYNAMIC_ROOT=$LibAss",'-DVEYRA_LIBASS_ROOT=' }
$params += "-DVEYRA_GAMESUB_VCAM_DIR=$DonorVirtualCamera"
& cmake @params
if ($LASTEXITCODE -ne 0) { throw 'CMake configuration failed' }
& cmake --build $Build --target veyra_qml_ui --parallel 2
if ($LASTEXITCODE -ne 0) { throw 'Player build failed' }
$player=Join-Path $Build 'veyra_qml_ui.exe'
if (-not (Test-Path -LiteralPath $player)) { throw 'Rebuilt player not found' }
Get-FileHash -Algorithm SHA256 -LiteralPath $player
