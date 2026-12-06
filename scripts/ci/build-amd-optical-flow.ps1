# SPDX-License-Identifier: GPL-3.0-only
# The 2.x header SDK used for FSR does not provide the classical optical flow API.
param([Parameter(Mandatory = $true)][string]$SdkDir)
$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $true
$pin = 'c6efa6bf7f2027b3ec94f28578bb5965eabb9e55'
$checkout = Join-Path $SdkDir 'ffx114'
$build = Join-Path $SdkDir 'ffx114-build'
$dest = Join-Path (Resolve-Path (Join-Path $PSScriptRoot '../..')) 'third_party_local/amd/FidelityFX-SDK/sdk'
git init -q $checkout
git -C $checkout fetch -q --depth 1 https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK.git $pin
git -C $checkout -c advice.detachedHead=false -c core.autocrlf=false checkout -q --detach FETCH_HEAD
if ((git -C $checkout rev-parse HEAD).Trim() -ne $pin) { throw 'Unexpected FidelityFX source commit' }
$source = Join-Path $checkout 'sdk'
# AMD 1.1.4 enables /WX in its DX12 backend. Keep the warnings visible with newer MSVC.
$backend = Join-Path $source 'src/backends/dx12/CMakeLists.txt'
$content = [IO.File]::ReadAllText($backend)
if (-not $content.Contains('"/WX"')) { throw 'Unexpected FidelityFX DX12 warning configuration' }
[IO.File]::WriteAllText($backend, $content.Replace('"/WX"', '"/WX-"'))
cmake -S $source -B $build -G 'Visual Studio 17 2022' -A x64 -DFFX_API_BACKEND=DX12_X64 -DFFX_OF=ON -DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreaded
cmake --build $build --config Release --parallel 2 --target ffx_opticalflow_x64 ffx_backend_dx12_x64
New-Item -ItemType Directory -Force (Join-Path $dest 'bin/ffx_sdk') | Out-Null
Copy-Item -Recurse (Join-Path $source 'include') $dest
Copy-Item (Join-Path $checkout 'LICENSE.txt') $dest
foreach ($name in 'ffx_opticalflow_x64.lib', 'ffx_backend_dx12_x64.lib') {
    $file = Join-Path $source "bin/ffx_sdk/$name"
    if (-not (Test-Path $file -PathType Leaf)) { throw "Missing compiled library: $name" }
    Copy-Item $file (Join-Path $dest 'bin/ffx_sdk')
    Get-FileHash $file
}
