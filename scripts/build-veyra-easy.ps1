#Requires -Version 7.2
<#
.SYNOPSIS
    One-command Windows build of CodyKoInABox's Veyra into a portable folder.

.DESCRIPTION
    Mirrors .github/workflows/windows-build.yml (the CI "Windows build
    (reproducible)" job) on your own PC:

      1. Check and install missing tools with winget (Git, Python, CMake,
         Ninja, Rust, OpenSSL, Visual Studio 2022 Build Tools)
      2. Load the Visual Studio x64 build environment (like ilammy/msvc-dev-cmd)
      3. Stage the pinned SDK headers (scripts/ci/fetch-sdks.ps1)
      4. Install Qt 6.8.3 (aqtinstall, like jurplel/install-qt-action)
      5. Build libdovi 3.4.0 with cargo-c 0.10.26
      6. Build FFmpeg 9.0.2 + dav1d + zlib + libass with vcpkg at the pinned commit
      7. Stage the CUDA driver headers
      8. Configure (preset x64-release) and build veyra_qml_ui and the shaders
      9. Stage the portable folder (windeployqt + the same checks as CI)

    Every finished step leaves a marker, so running it again after a failure
    continues where it stopped. Use -Clean to start over.

    Normally started by double-clicking Build-Veyra.cmd in the repo root.

.PARAMETER DepsRoot
    Where tools and libraries are built. Must not contain spaces.
    Default: C:\veyra-deps

.PARAMETER OriginalVeyraDir
    Optional. Folder of an official Veyra install (or its veyra_qml_ui.exe).
    Its proprietary runtimes (runtime\, runtime_local\ GPU files) are copied
    into the portable folder so DLSS, XeSS and RIFE can work.

.PARAMETER ImportOriginalSettings
    Together with -OriginalVeyraDir: also copy the official Veyra's saved presets
    and settings into the portable folder (same as running
    scripts\import-original-settings.ps1 afterwards). Close Veyra first.

.PARAMETER Clean
    Delete this script's build state (markers, Qt, vcpkg tree, libdovi, build
    folder, portable folder) and start over. The FFmpeg binary cache in
    <DepsRoot>\vc is kept because it is keyed by exact inputs and saves ~30 min.

.PARAMETER RunTests
    Also build and run the unit tests CI runs (adds a few minutes).

.PARAMETER Yes
    Do not ask before installing missing tools.

.PARAMETER NoExplorer
    Do not open the portable folder in Explorer at the end.
#>
[CmdletBinding()]
param(
    [string]$DepsRoot = 'C:\veyra-deps',
    [string]$OriginalVeyraDir,
    [switch]$ImportOriginalSettings,
    [switch]$Clean,
    [switch]$RunTests,
    [switch]$Yes,
    [switch]$NoExplorer
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
# Native exit codes are checked explicitly by Invoke-Logged.
$PSNativeCommandUseErrorActionPreference = $false
$ProgressPreference = 'SilentlyContinue'

# ---------------------------------------------------------------------------
# Pins. Keep these equal to .github/workflows/windows-build.yml (env: block and
# step bodies). The script refuses to run when the workflow disagrees.
# ---------------------------------------------------------------------------
$VcpkgCommit    = '30ef65cad98f08e7197c9a1656fbd871bcb72f2d'
$QtVersion      = '6.8.3'
$QtArch         = 'win64_msvc2022_64'
$AqtSpec        = 'aqtinstall==3.3.*'
$CargoCVersion  = '0.10.26'
$CudaWheel      = 'nvidia-cuda-runtime-cu12==12.8.90'
$DlssSdkFolder  = 'DLSS_SDK_310.9.16'
$VcpkgPackages  = @('ffmpeg[core,avcodec,avformat,avfilter,swresample,swscale,dav1d,zlib]:x64-windows',
                    'libass:x64-windows-static')
$TotalSteps     = 9

$RepoRoot = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'))
. (Join-Path $PSScriptRoot 'Select-PreferredRuntimeDir.ps1')
$OutDir   = Join-Path $RepoRoot 'out'
$LogFile  = Join-Path $OutDir 'build-veyra-easy.log'
$Stage    = Join-Path $OutDir 'Veyra-portable'
$script:CurrentStep = 'Starting up'
$script:CurrentHint = 'Read the log file for the last error message.'

New-Item -ItemType Directory -Force -Path $OutDir | Out-Null
"==== build-veyra-easy.ps1 started $(Get-Date -Format o) ====" | Out-File -FilePath $LogFile -Append -Encoding utf8

# ---------------------------------------------------------------------------
# Output helpers
# ---------------------------------------------------------------------------
function Add-BuildLog([string]$Text) {
    $Text | Out-File -FilePath $LogFile -Append -Encoding utf8
}
function Say([string]$Text, [ConsoleColor]$Color = 'Gray') {
    Write-Host $Text -ForegroundColor $Color
    Add-BuildLog $Text
}
function Start-Step([int]$Number, [string]$Title, [string]$Hint) {
    $script:CurrentStep = "Step $Number/${TotalSteps}: $Title"
    $script:CurrentHint = $Hint
    Write-Host ''
    Say $script:CurrentStep Cyan
}
function Skip-Step([string]$Why) { Say "  Already done ($Why), skipping." DarkGray }

# Runs a native program, sends all of its output to the log (and a short live
# view to the console) and throws when it exits non-zero.
function Invoke-Logged {
    param(
        [Parameter(Mandatory)][string]$FilePath,
        [string[]]$ArgumentList = @(),
        [string]$WorkingDirectory,
        [switch]$Quiet
    )
    Add-BuildLog ">> $FilePath $($ArgumentList -join ' ')"
    $pushed = $false
    if ($WorkingDirectory) { Push-Location -LiteralPath $WorkingDirectory; $pushed = $true }
    try {
        $ErrorActionPreference = 'Continue'
        & $FilePath @ArgumentList 2>&1 | ForEach-Object {
            $line = "$_"
            $line | Out-File -FilePath $LogFile -Append -Encoding utf8
            if (-not $Quiet) { Write-Host "    $line" -ForegroundColor DarkGray }
        }
        $code = $LASTEXITCODE
    } finally {
        $ErrorActionPreference = 'Stop'
        if ($pushed) { Pop-Location }
    }
    if ($code -ne 0) { throw "'$(Split-Path -Leaf $FilePath)' failed with exit code $code" }
}

function Get-TextHash([string]$Text) {
    $bytes = [Text.Encoding]::UTF8.GetBytes($Text)
    return [Convert]::ToHexString([Security.Cryptography.SHA256]::HashData($bytes))
}
function Get-FilesHash([string[]]$Paths) {
    $all = ($Paths | ForEach-Object { (Get-FileHash -Algorithm SHA256 -LiteralPath $_).Hash }) -join ''
    return Get-TextHash $all
}
function Test-Marker([string]$Name, [string]$Key) {
    $file = Join-Path $MarkerDir "$Name.done"
    return (Test-Path -LiteralPath $file) -and ((Get-Content -LiteralPath $file -Raw).Trim() -eq $Key)
}
function Set-Marker([string]$Name, [string]$Key) {
    Set-Content -LiteralPath (Join-Path $MarkerDir "$Name.done") -Value $Key -Encoding utf8
}
function Update-SessionPath {
    $machine = [Environment]::GetEnvironmentVariable('Path', 'Machine')
    $user    = [Environment]::GetEnvironmentVariable('Path', 'User')
    $extra   = @("$env:USERPROFILE\.cargo\bin", "$env:LOCALAPPDATA\Microsoft\WinGet\Links") -join ';'
    $env:Path = "$machine;$user;$extra"
}
function Remove-IfExists([string]$Path) {
    if (Test-Path -LiteralPath $Path) { Remove-Item -LiteralPath $Path -Recurse -Force }
}

# The portable folder is recreated on every build. Settings the user made in it
# (runtime_local\user-data-*) are moved aside first and put back afterwards.
$SettingsKeep = Join-Path $OutDir 'user-data-keep'
function Save-StageUserData {
    $src = Join-Path $Stage 'runtime_local'
    if (-not (Test-Path -LiteralPath $src)) { return }
    $dirs = @(Get-ChildItem -LiteralPath $src -Directory -Filter 'user-data-*' -ErrorAction SilentlyContinue)
    if ($dirs.Count -eq 0) { return }
    New-Item -ItemType Directory -Force -Path $SettingsKeep | Out-Null
    foreach ($d in $dirs) {
        $dst = Join-Path $SettingsKeep $d.Name
        if (Test-Path -LiteralPath $dst) { Move-Item -LiteralPath $dst -Destination "$dst.$(Get-Date -Format 'yyyyMMdd-HHmmss').bak" }
        Move-Item -LiteralPath $d.FullName -Destination $dst
    }
    Say "  Kept your Veyra settings from the old portable folder in $SettingsKeep" DarkGray
}
function Restore-StageUserData {
    if (-not (Test-Path -LiteralPath $SettingsKeep)) { return }
    $dirs = @(Get-ChildItem -LiteralPath $SettingsKeep -Directory -Filter 'user-data-*' -ErrorAction SilentlyContinue | Where-Object { $_.Name -notmatch '\.bak$' })
    if ($dirs.Count -eq 0) { return }
    $dstRoot = Join-Path $Stage 'runtime_local'
    New-Item -ItemType Directory -Force -Path $dstRoot | Out-Null
    foreach ($d in $dirs) {
        $dst = Join-Path $dstRoot $d.Name
        if (Test-Path -LiteralPath $dst) { continue }
        Move-Item -LiteralPath $d.FullName -Destination $dst
        Say "  Restored your Veyra settings ($($d.Name))." DarkGray
    }
}

# ---------------------------------------------------------------------------
# Failure handler: which step, where the log is, and a likely fix.
# ---------------------------------------------------------------------------
trap {
    $msg = $_.Exception.Message
    Add-BuildLog ($_ | Out-String)
    Add-BuildLog $_.ScriptStackTrace
    Write-Host ''
    Write-Host '==================================================================' -ForegroundColor Red
    Write-Host " BUILD FAILED during: $script:CurrentStep" -ForegroundColor Red
    Write-Host " Error: $msg" -ForegroundColor Red
    Write-Host ''
    Write-Host " Likely fix: $script:CurrentHint" -ForegroundColor Yellow
    Write-Host ''
    Write-Host " Full log: $LogFile" -ForegroundColor Yellow
    Write-Host ' After fixing it, double-click Build-Veyra.cmd again: finished steps are skipped.' -ForegroundColor Yellow
    Write-Host '==================================================================' -ForegroundColor Red
    exit 1
}

# ---------------------------------------------------------------------------
# Sanity checks before touching anything
# ---------------------------------------------------------------------------
if (-not $IsWindows) { throw 'This script builds the Windows app and must run on Windows 10/11 x64.' }
if (-not [Environment]::Is64BitOperatingSystem) { throw 'Veyra needs 64-bit Windows.' }
if (-not (Test-Path -LiteralPath (Join-Path $RepoRoot 'CMakePresets.json'))) {
    throw "CMakePresets.json not found in $RepoRoot. Keep this script inside the Veyra folder (scripts\build-veyra-easy.ps1)."
}
$DepsRoot = [IO.Path]::GetFullPath($DepsRoot)
if ($DepsRoot -match '\s') {
    throw "DepsRoot '$DepsRoot' contains a space. FFmpeg's build cannot handle that. Use a path like C:\veyra-deps."
}
if ($RepoRoot.Length -gt 120) {
    Say "Note: the Veyra folder path is long ($($RepoRoot.Length) characters). If the build fails with 'path too long', move the folder to something short like C:\Veyra." Yellow
}

$MarkerDir = Join-Path $DepsRoot 'markers'
$VcpkgRoot = Join-Path $DepsRoot 'v'          # CI: C:\v
$Overlay   = Join-Path $DepsRoot 'ov'         # CI: C:\vcpkg-overlay
$VCache    = Join-Path $DepsRoot 'vc'         # CI: C:\vcache
$DoviRoot  = Join-Path $DepsRoot 'dovi'       # CI: C:\dovi
$CudaHdr   = Join-Path $DepsRoot 'cuda-hdr'   # CI: C:\cuda-hdr
$SdkSrc    = Join-Path $DepsRoot 'sdk-src'    # CI: C:\sdk-src
$QtOut     = Join-Path $DepsRoot 'Qt'
$PyVenv    = Join-Path $DepsRoot 'py'
$BuildDir  = Join-Path $DepsRoot 'b'          # CI: C:\b
$SdkManifest = Join-Path $DepsRoot 'sdk-manifest.json'
$VcpkgList   = Join-Path $DepsRoot 'vcpkg-list.txt'
$QtRoot    = Join-Path $QtOut "$QtVersion\msvc2022_64"

if ($Clean) {
    Say "Cleaning previous build state under $DepsRoot and $Stage ..." Yellow
    Save-StageUserData
    foreach ($p in $MarkerDir, $VcpkgRoot, $Overlay, $DoviRoot, $CudaHdr, $SdkSrc, $QtOut, $PyVenv, $BuildDir,
                   $SdkManifest, $VcpkgList, $Stage, (Join-Path $RepoRoot 'third_party_local')) {
        Remove-IfExists $p
    }
}
try {
    New-Item -ItemType Directory -Force -Path $DepsRoot, $MarkerDir | Out-Null
} catch {
    throw "Cannot create $DepsRoot ($($_.Exception.Message)). Pick another folder with -DepsRoot D:\veyra-deps."
}

# The pins above must match the workflow in this checkout.
$workflow = Join-Path $RepoRoot '.github\workflows\windows-build.yml'
if (Test-Path -LiteralPath $workflow) {
    $wf = Get-Content -LiteralPath $workflow -Raw
    foreach ($pin in @("VCPKG_COMMIT: $VcpkgCommit", "QT_VERSION: '$QtVersion'", "CARGO_C_VERSION: '$CargoCVersion'", $CudaWheel, $DlssSdkFolder)) {
        if (-not $wf.Contains($pin)) {
            throw "The CI workflow no longer contains '$pin'. Update the pins at the top of scripts/build-veyra-easy.ps1 to match .github/workflows/windows-build.yml."
        }
    }
}

Say ''
Say "CodyKoInABox's Veyra - easy build" Green
Say "  Veyra source : $RepoRoot"
Say "  Dependencies : $DepsRoot"
Say "  Log file     : $LogFile"

# ===========================================================================
# Step 1: prerequisites
# ===========================================================================
Start-Step 1 'Checking the tools needed to build' 'Make sure winget works (install "App Installer" from the Microsoft Store) and that you are online, then run again.'
Update-SessionPath

function Find-VsWithVc {
    $vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
    if (-not (Test-Path -LiteralPath $vswhere)) { return $null }
    $path = (& $vswhere -latest -products * -version '[17.0,18.0)' `
        -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath) -join ''
    if ([string]::IsNullOrWhiteSpace($path)) { return $null }
    if (-not (Test-Path -LiteralPath (Join-Path $path 'VC\Auxiliary\Build\vcvars64.bat'))) { return $null }
    return $path
}
# CI's windows-2022 image builds with Windows SDK 10.0.26100: the code uses its
# 4-argument ID3D12DeviceFactory::CreateDevice, and the shaders need its DXC
# (HLSL 2021: select()). Older SDKs such as 10.0.22621 fail to compile.
$SdkVersion = '10.0.26100.0'
function Find-Sdk {
    $kit = Join-Path ${env:ProgramFiles(x86)} 'Windows Kits\10'
    return (Test-Path -LiteralPath (Join-Path $kit "Include\$SdkVersion\um\d3d12.h")) -and
           (Test-Path -LiteralPath (Join-Path $kit "bin\$SdkVersion\x64\dxc.exe"))
}
function Find-Dxc {
    $kits = Join-Path ${env:ProgramFiles(x86)} 'Windows Kits\10\bin'
    if (-not (Test-Path -LiteralPath $kits)) { return $null }
    return Get-ChildItem -LiteralPath $kits -Directory -ErrorAction SilentlyContinue |
        ForEach-Object { Join-Path $_.FullName 'x64\dxc.exe' } |
        Where-Object { Test-Path -LiteralPath $_ } | Select-Object -First 1
}
function Find-Python {
    # Real CPython 3.9+ only; the Microsoft Store "python" alias is skipped.
    $candidates = @()
    $py = Get-Command py -ErrorAction SilentlyContinue
    if ($py) {
        $p = (& $py.Source -3 -c 'import sys; print(sys.executable)' 2>$null)
        if ($LASTEXITCODE -eq 0 -and $p) { $candidates += "$p".Trim() }
    }
    foreach ($c in (Get-Command python -All -ErrorAction SilentlyContinue)) {
        if ($c.Source -notmatch 'WindowsApps') { $candidates += $c.Source }
    }
    $candidates += Get-ChildItem "$env:LOCALAPPDATA\Programs\Python\Python3*\python.exe", "$env:ProgramFiles\Python3*\python.exe" -ErrorAction SilentlyContinue |
        Sort-Object FullName -Descending | ForEach-Object FullName
    foreach ($c in $candidates) {
        if (-not (Test-Path -LiteralPath $c)) { continue }
        $v = (& $c -c 'import sys; print("%d.%d" % sys.version_info[:2])' 2>$null)
        if ($LASTEXITCODE -eq 0 -and $v -and [version]"$v".Trim() -ge [version]'3.9') { return $c }
    }
    return $null
}
function Find-OpenSsl {
    foreach ($d in "$env:ProgramFiles\OpenSSL", "$env:ProgramFiles\OpenSSL-Win64") {
        if ((Test-Path -LiteralPath "$d\include\openssl\evp.h") -and (Test-Path -LiteralPath "$d\lib\VC\x64\MD\libcrypto.lib")) { return $d }
    }
    return $null
}
function Test-Tool([string]$Name) { [bool](Get-Command $Name -ErrorAction SilentlyContinue) }

$vsOverride = '--quiet --wait --norestart --nocache ' +
    '--add Microsoft.VisualStudio.Workload.VCTools ' +
    '--add Microsoft.VisualStudio.Component.VC.Tools.x86.x64 ' +
    '--add Microsoft.VisualStudio.Component.VC.Redist.14.Latest ' +
    '--add Microsoft.VisualStudio.Component.Windows11SDK.26100 ' +
    '--includeRecommended --addProductLang En-us'

# winget only lists OpenSSL 3.6.1/3.6.2 (whose downloads the publisher has
# removed, HTTP 404) and 4.x, but CI builds against 3.x. Install the newest
# 3.x full (developer) build straight from the publisher, verified with the
# SHA-256 the publisher lists in its hash manifest.
function Install-OpenSsl3Direct {
    $fallback = @{ basever = '3.6.5'; url = 'https://slproweb.com/download/Win64OpenSSL-3_6_5.exe';
                   sha256 = '8b2fcf66088fa0d13fa5729ef374a182adf72edfffde89089b3b1bf48c3f257f' }
    $pick = $null
    try {
        $manifest = Invoke-RestMethod -Uri 'https://raw.githubusercontent.com/slproweb/opensslhashes/master/win32_openssl_hashes.json' -TimeoutSec 60
        $pick = $manifest.files.PSObject.Properties.Value |
            Where-Object { $_.arch -eq 'INTEL' -and $_.bits -eq 64 -and -not $_.light -and $_.installer -eq 'exe' -and $_.basever -like '3.*' } |
            Sort-Object { [version]$_.basever } -Descending | Select-Object -First 1
    } catch { Add-BuildLog "OpenSSL hash manifest unavailable: $_" }
    if (-not $pick) { $pick = $fallback }
    $exe = Join-Path $env:TEMP ("Win64OpenSSL-" + $pick.basever + ".exe")
    Say "  Downloading OpenSSL $($pick.basever) (about 250 MB) ..."
    Add-BuildLog ">> download $($pick.url) -> $exe"
    $oldProgress = $ProgressPreference; $ProgressPreference = 'SilentlyContinue'
    try { Invoke-WebRequest -Uri $pick.url -OutFile $exe -UserAgent 'Mozilla/5.0' -TimeoutSec 1800 }
    finally { $ProgressPreference = $oldProgress }
    $hash = (Get-FileHash -LiteralPath $exe -Algorithm SHA256).Hash.ToLowerInvariant()
    if ($hash -ne $pick.sha256.ToLowerInvariant()) {
        Remove-Item -LiteralPath $exe -Force -ErrorAction SilentlyContinue
        throw "OpenSSL download failed its checksum (got $hash, expected $($pick.sha256))"
    }
    $dir = Join-Path $env:ProgramFiles 'OpenSSL-Win64'
    $iargs = @('/VERYSILENT', '/SP-', '/SUPPRESSMSGBOXES', '/NORESTART', "/DIR=`"$dir`"")
    Add-BuildLog ">> $exe $($iargs -join ' ')"
    $proc = Start-Process -FilePath $exe -ArgumentList $iargs -Verb RunAs -Wait -PassThru
    if ($proc.ExitCode -ne 0) { throw "The OpenSSL installer failed (exit code $($proc.ExitCode))" }
    Remove-Item -LiteralPath $exe -Force -ErrorAction SilentlyContinue
}

$needs = [System.Collections.Generic.List[object]]::new()
if (-not (Test-Tool git))    { $needs.Add(@{ Name = 'Git';    Id = 'Git.Git' }) }
if (-not (Find-Python))      { $needs.Add(@{ Name = 'Python 3.12'; Id = 'Python.Python.3.12' }) }
if (-not (Test-Tool cmake))  { $needs.Add(@{ Name = 'CMake';  Id = 'Kitware.CMake' }) }
if (-not (Test-Tool ninja))  { $needs.Add(@{ Name = 'Ninja';  Id = 'Ninja-build.Ninja' }) }
if (-not ((Test-Tool cargo) -or (Test-Tool rustup))) { $needs.Add(@{ Name = 'Rust (rustup)'; Id = 'Rustlang.Rustup' }) }
if (-not (Find-OpenSsl))     { $needs.Add(@{ Name = 'OpenSSL 3.x (developer files)'; Id = 'ShiningLight.OpenSSL'; Direct = $true }) }
$vsPath = Find-VsWithVc
if (-not $vsPath -or -not (Find-Dxc) -or -not (Find-Sdk)) {
    $needs.Add(@{ Name = $(if ($vsPath) { "Windows SDK $SdkVersion (added to your Visual Studio)" } else { 'Visual Studio 2022 Build Tools (C++ x64 + Windows SDK, ~7 GB)' }); Id = 'Microsoft.VisualStudio.2022.BuildTools'; Override = $vsOverride })
}

if ($needs.Count -gt 0) {
    if (-not (Test-Tool winget)) {
        throw 'winget was not found. Install "App Installer" from the Microsoft Store, then run again.'
    }
    Say '  These tools are missing and will be installed with winget:' Yellow
    foreach ($n in $needs) { Say "    - $($n.Name)" Yellow }
    Say '  Windows may show a few "allow changes" (UAC) prompts. Click Yes on each.' Yellow
    if (-not $Yes) {
        $answer = Read-Host '  Install them now? Type Y and press Enter to continue'
        if ($answer -notmatch '^(y|yes)$') { Say 'Nothing was installed. Run again when you are ready.' Yellow; exit 2 }
    }
    foreach ($n in $needs) {
        $script:CurrentHint = "Install '$($n.Name)' by hand (winget id $($n.Id)), restart the PC if the installer asks, then run again."
        Say "  Installing $($n.Name) ..."
        $wargs = @('install', '--id', $n.Id, '--exact', '--source', 'winget', '--accept-package-agreements', '--accept-source-agreements', '--disable-interactivity')
        if ($n.ContainsKey('Override')) { $wargs += @('--override', $n.Override) }
        # CI builds against OpenSSL 3.x (runner image); pin the same major version.
        if ($n.ContainsKey('Version')) { $wargs += @('--version', $n.Version) }
        if ($n.ContainsKey('Direct')) {
            $script:CurrentHint = "Install OpenSSL 3.x for Windows x64 (the full, non-Light installer) by hand from https://slproweb.com/products/Win32OpenSSL.html into C:\Program Files\OpenSSL-Win64, then run again."
            Install-OpenSsl3Direct
            continue
        }
        if ($n.Id -eq 'Microsoft.VisualStudio.2022.BuildTools' -and $vsPath) {
            # Visual Studio is present but misses a component: add it to the existing install.
            $installer = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\setup.exe'
            $modifyArgs = @('modify', '--installPath', "`"$vsPath`"", '--quiet', '--norestart',
                '--add', 'Microsoft.VisualStudio.Component.VC.Tools.x86.x64',
                '--add', 'Microsoft.VisualStudio.Component.VC.Redist.14.Latest',
                '--add', 'Microsoft.VisualStudio.Component.Windows11SDK.26100',
                '--addProductLang', 'En-us')
            Add-BuildLog ">> $installer $($modifyArgs -join ' ')"
            $proc = Start-Process -FilePath $installer -ArgumentList $modifyArgs -Verb RunAs -Wait -PassThru
            # 3010 = success, restart required.
            if ($proc.ExitCode -notin 0, 3010) { throw "Visual Studio Installer could not add the C++ components (exit code $($proc.ExitCode))" }
            continue
        }
        Add-BuildLog ">> winget $($wargs -join ' ')"
        $ErrorActionPreference = 'Continue'
        & winget @wargs 2>&1 | ForEach-Object { "$_" | Out-File -FilePath $LogFile -Append -Encoding utf8 }
        $code = $LASTEXITCODE
        $ErrorActionPreference = 'Stop'
        # 0 = installed; 0x8A15002B = already installed / no applicable upgrade;
        # 0x8A150109 = installed, restart required to finish.
        if ($code -eq -1978334967) { Say "  $($n.Name) wants a restart. If a later step fails, restart Windows and run again." Yellow }
        elseif ($code -ne 0 -and $code -ne -1978335189) { throw "winget could not install $($n.Name) (exit code $code)" }
        Update-SessionPath
    }
    Update-SessionPath
}

$script:CurrentHint = 'A tool was installed but is not visible yet. Close this window, open a new one (or restart the PC) and double-click Build-Veyra.cmd again.'
if (-not (Test-Tool git))   { throw 'Git is still not found on PATH.' }
if (-not (Test-Tool cmake)) { throw 'CMake is still not found on PATH.' }
if (-not (Test-Tool ninja)) { throw 'Ninja is still not found on PATH.' }
$Python = Find-Python
if (-not $Python) { throw 'Python 3.9+ is still not found.' }
if (-not (Test-Tool rustup) -and -not (Test-Tool cargo)) { throw 'Rust (rustup/cargo) is still not found.' }
if (Test-Tool rustup) {
    # libdovi must be built with the MSVC Rust toolchain.
    Invoke-Logged -FilePath 'rustup' -ArgumentList @('toolchain', 'install', 'stable-x86_64-pc-windows-msvc', '--profile', 'minimal') -Quiet
    Invoke-Logged -FilePath 'rustup' -ArgumentList @('default', 'stable-x86_64-pc-windows-msvc') -Quiet
}
$OpenSslRoot = Find-OpenSsl
if (-not $OpenSslRoot) { throw 'OpenSSL developer files are still not found (expected C:\Program Files\OpenSSL-Win64 or C:\Program Files\OpenSSL).' }
$vsPath = Find-VsWithVc
if (-not $vsPath) { throw 'Visual Studio 2022 C++ build tools are still not found.' }
if (-not (Find-Dxc)) { throw 'dxc.exe (Windows SDK) is still not found under C:\Program Files (x86)\Windows Kits\10\bin.' }
if (-not (Find-Sdk)) { $script:CurrentHint = "Open the Visual Studio Installer, click Modify, and under Individual components tick 'Windows 11 SDK ($SdkVersion)'. Then run again."; throw "Windows SDK $SdkVersion is still not installed." }
$cmakeVersion = [version]((& cmake --version | Select-Object -First 1) -replace '[^0-9.]', '')
if ($cmakeVersion -lt [version]'3.24') { throw "CMake $cmakeVersion is too old (3.24+ needed). Run: winget upgrade Kitware.CMake" }
Say "  Visual Studio: $vsPath"
Say "  Python: $Python   CMake: $cmakeVersion   OpenSSL: $OpenSslRoot"

# ===========================================================================
# Step 2: Visual Studio x64 developer environment (= ilammy/msvc-dev-cmd arch x64)
# ===========================================================================
Start-Step 2 'Loading the Visual Studio x64 build environment' 'Repair "Visual Studio Build Tools 2022" in the Visual Studio Installer (C++ build tools + Windows 11 SDK), then run again.'
$vcvars = Join-Path $vsPath 'VC\Auxiliary\Build\vcvars64.bat'
$envDump = & cmd.exe /d /s /c "`"$vcvars`" $SdkVersion >nul 2>&1 && set"
if ($LASTEXITCODE -ne 0) { throw 'vcvars64.bat failed' }
foreach ($line in $envDump) {
    $i = $line.IndexOf('=')
    if ($i -gt 0) { [Environment]::SetEnvironmentVariable($line.Substring(0, $i), $line.Substring($i + 1), 'Process') }
}
if (-not (Get-Command cl.exe -ErrorAction SilentlyContinue)) { throw 'cl.exe is not available after vcvars64.bat' }
if (-not $env:VCToolsRedistDir) { throw 'VCToolsRedistDir is not set (the "C++ Redistributable" component is missing)' }
Say "  MSVC $env:VCToolsVersion, Windows SDK $env:WindowsSDKVersion"

# ===========================================================================
# Step 3: pinned SDK headers (= "Stage pinned SDK headers and import libraries")
# ===========================================================================
Start-Step 3 'Downloading the pinned SDK headers (DLSS, XeSS, FidelityFX, AMF, NVENC, Optical Flow, libdovi source)' 'Check your internet connection (GitHub must be reachable), then run again.'
$fetchSdks = Join-Path $RepoRoot 'scripts\ci\fetch-sdks.ps1'
$tpl = Join-Path $RepoRoot 'third_party_local'
$sdkKey = Get-FilesHash @($fetchSdks)
$sdkReady = (Test-Marker 'sdks' $sdkKey) -and (Test-Path -LiteralPath "$tpl\nvidia\$DlssSdkFolder\include") -and
            (Test-Path -LiteralPath "$SdkSrc\dovi_tool\dolby_vision") -and (Test-Path -LiteralPath $SdkManifest)
if ($sdkReady) {
    Skip-Step 'headers present'
} else {
    # fetch-sdks.ps1 reports the libdovi source path through GITHUB_ENV.
    $ghEnv = Join-Path $DepsRoot 'fetch-sdks.env'
    Set-Content -LiteralPath $ghEnv -Value '' -Encoding utf8
    $env:GITHUB_ENV = $ghEnv
    try {
        Invoke-Logged -FilePath (Get-Process -Id $PID).Path -ArgumentList @('-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', $fetchSdks,
            '-VeyraRoot', $RepoRoot, '-WorkRoot', $SdkSrc, '-ManifestOut', $SdkManifest)
    } finally {
        Remove-Item Env:GITHUB_ENV -ErrorAction SilentlyContinue
    }
    if (-not (Test-Path -LiteralPath "$tpl\nvidia\$DlssSdkFolder\include")) { throw 'DLSS SDK headers were not staged' }
    Set-Marker 'sdks' $sdkKey
}
$DoviSource = Join-Path $SdkSrc 'dovi_tool'

# ONNX Runtime DirectML and DirectML headers (headers only; the DLLs are loaded
# at run time from the original install's runtime\vfg-dml). Without them the
# VFG "Performance optimized" engine (DirectML + HLSL, what the official build
# runs on NVIDIA for VFG High and Medium) is compiled out, and every VFG run
# falls back to the heavier native CUDA engine.
$OrtDmlRoot = Join-Path $DepsRoot 'ort-dml'
$OrtDmlPackages = @(
    @{ Id = 'microsoft.ml.onnxruntime.directml'; Version = '1.24.4'; Dest = 'ort'; Prefix = 'build/native/include/'; Probe = 'build\native\include\dml_provider_factory.h' },
    @{ Id = 'microsoft.ai.directml'; Version = '1.15.4'; Dest = 'dml'; Prefix = 'include/'; Probe = 'include\DirectML.h' }
)
function Test-OrtDmlHeaders {
    foreach ($pkg in $OrtDmlPackages) {
        if (-not (Test-Path -LiteralPath (Join-Path (Join-Path $OrtDmlRoot $pkg.Dest) $pkg.Probe))) { return $false }
    }
    return $true
}
if (Test-OrtDmlHeaders) {
    Say '  DirectML headers for VFG Performance optimized: present.' DarkGray
} else {
    Say '  Downloading the DirectML headers for VFG Performance optimized (one time, about 215 MB) ...'
    $oldProgress = $ProgressPreference
    $ProgressPreference = 'SilentlyContinue'
    try {
        Add-Type -AssemblyName System.IO.Compression.FileSystem
        foreach ($pkg in $OrtDmlPackages) {
            $nupkg = Join-Path $DepsRoot "$($pkg.Id).$($pkg.Version).nupkg"
            $url = "https://api.nuget.org/v3-flatcontainer/$($pkg.Id)/$($pkg.Version)/$($pkg.Id).$($pkg.Version).nupkg"
            Add-BuildLog "Downloading $url"
            Invoke-WebRequest -Uri $url -OutFile $nupkg -UserAgent 'Mozilla/5.0' -TimeoutSec 1800
            $dest = Join-Path $OrtDmlRoot $pkg.Dest
            $zip = [IO.Compression.ZipFile]::OpenRead($nupkg)
            try {
                foreach ($entry in $zip.Entries) {
                    if (-not $entry.FullName.StartsWith($pkg.Prefix) -or $entry.FullName.EndsWith('/')) { continue }
                    $target = Join-Path $dest ($entry.FullName -replace '/', '\')
                    New-Item -ItemType Directory -Force -Path (Split-Path -Parent $target) | Out-Null
                    [IO.Compression.ZipFileExtensions]::ExtractToFile($entry, $target, $true)
                }
            } finally {
                $zip.Dispose()
            }
            Remove-Item -LiteralPath $nupkg -Force -ErrorAction SilentlyContinue
        }
    } catch {
        Say "  Could not fetch the DirectML headers ($($_.Exception.Message)). VFG will use the native CUDA engine only." Yellow
    } finally {
        $ProgressPreference = $oldProgress
    }
    if (Test-OrtDmlHeaders) { Say '  DirectML headers ready.' DarkGray }
}

# ===========================================================================
# Step 4: Qt (= jurplel/install-qt-action: aqtinstall 3.3.*, win64_msvc2022_64)
# ===========================================================================
Start-Step 4 "Installing Qt $QtVersion (about 1-2 minutes)" "Check your internet connection. If it keeps failing, delete $QtOut and run again."
$windeployqt = Join-Path $QtRoot 'bin\windeployqt.exe'
if ((Test-Marker 'qt' "$QtVersion-$QtArch") -and (Test-Path -LiteralPath $windeployqt)) {
    Skip-Step "Qt found at $QtRoot"
} else {
    if (-not (Test-Path -LiteralPath (Join-Path $PyVenv 'Scripts\python.exe'))) {
        Invoke-Logged -FilePath $Python -ArgumentList @('-m', 'venv', $PyVenv)
    }
    $venvPy = Join-Path $PyVenv 'Scripts\python.exe'
    Invoke-Logged -FilePath $venvPy -ArgumentList @('-m', 'pip', 'install', '--disable-pip-version-check', '--upgrade', $AqtSpec) -Quiet
    Invoke-Logged -FilePath $venvPy -ArgumentList @('-m', 'aqt', 'install-qt', 'windows', 'desktop', $QtVersion, $QtArch, '--autodesktop', '--outputdir', $QtOut)
    if (-not (Test-Path -LiteralPath $windeployqt)) { throw "windeployqt.exe not found under $QtRoot after install" }
    Set-Marker 'qt' "$QtVersion-$QtArch"
}
$env:QT_ROOT_DIR = $QtRoot

# ===========================================================================
# Step 5: libdovi (= "Build libdovi 3.4.0 from source")
# ===========================================================================
Start-Step 5 'Building libdovi 3.4.0 (Dolby Vision metadata; 5-10 minutes the first time)' 'Run "rustup update" in a terminal, then run again. If cargo-c fails to compile, delete %USERPROFILE%\.cargo\bin\cargo-c* and retry.'
$doviCommit = ''
if (Test-Path -LiteralPath (Join-Path $DoviSource '.git')) { $doviCommit = (& git -C $DoviSource rev-parse HEAD).Trim() }
$doviKey = "$CargoCVersion-$doviCommit"
$doviReady = (Test-Marker 'dovi' $doviKey) -and (Test-Path -LiteralPath "$DoviRoot\lib\dovi.lib") -and
             (Test-Path -LiteralPath "$DoviRoot\include\libdovi\rpu_parser.h")
if ($doviReady) {
    Skip-Step 'libdovi built'
} else {
    $haveCargoC = $false
    $ccv = & cargo cinstall --version 2>$null
    if ($LASTEXITCODE -eq 0 -and "$ccv" -match [regex]::Escape($CargoCVersion)) { $haveCargoC = $true }
    if (-not $haveCargoC) {
        Say "  Compiling cargo-c $CargoCVersion (one time) ..."
        Invoke-Logged -FilePath 'cargo' -ArgumentList @('install', 'cargo-c', '--version', $CargoCVersion, '--locked')
    }
    Invoke-Logged -FilePath 'cargo' -ArgumentList @('cinstall', '--release', '--locked', '--prefix', $DoviRoot, '--library-type', 'cdylib') `
        -WorkingDirectory (Join-Path $DoviSource 'dolby_vision')
    # find_library() looks for dovi.lib; cargo-c names the MSVC import library dovi.dll.lib.
    if (-not (Test-Path -LiteralPath "$DoviRoot\lib\dovi.lib") -and (Test-Path -LiteralPath "$DoviRoot\lib\dovi.dll.lib")) {
        Copy-Item -LiteralPath "$DoviRoot\lib\dovi.dll.lib" -Destination "$DoviRoot\lib\dovi.lib"
    }
    if (-not (Test-Path -LiteralPath "$DoviRoot\include\libdovi\rpu_parser.h")) { throw 'libdovi header missing' }
    Get-ChildItem -LiteralPath $DoviRoot -Recurse -File | ForEach-Object { Add-BuildLog $_.FullName }
    Set-Marker 'dovi' $doviKey
}

# ===========================================================================
# Step 6: vcpkg + FFmpeg (= "Fetch vcpkg ..." and "Build FFmpeg 9.0.2 ...")
# ===========================================================================
Start-Step 6 'Building FFmpeg 9.0.2, dav1d, zlib and libass (this can take 25-45 minutes the first time)' "Usually a network hiccup or low disk space. Free up space on $(Split-Path -Qualifier $DepsRoot) and run again; the FFmpeg cache in $VCache keeps finished packages."
$ffmpegInputs = @((Join-Path $RepoRoot 'scripts\ci\make-ffmpeg-overlay.py')) +
    @(Get-ChildItem -LiteralPath (Join-Path $RepoRoot 'scripts\ffmpeg') -Filter *.patch | Sort-Object Name | ForEach-Object FullName)
$ffmpegKey = "$VcpkgCommit-$(Get-FilesHash $ffmpegInputs)-$(Get-TextHash ($VcpkgPackages -join ' '))"
$FfmpegRoot = Join-Path $VcpkgRoot 'installed\x64-windows'
$LibassRoot = Join-Path $VcpkgRoot 'installed\x64-windows-static'
$ffReady = (Test-Marker 'ffmpeg' $ffmpegKey) -and (Test-Path -LiteralPath "$FfmpegRoot\include\libavformat\avformat.h") -and
           (Test-Path -LiteralPath "$FfmpegRoot\include\libavfilter\avfilter.h") -and (Test-Path -LiteralPath $VcpkgList)
if ($ffReady) {
    Skip-Step 'FFmpeg built'
} else {
    $vcpkgExe = Join-Path $VcpkgRoot 'vcpkg.exe'
    $head = ''
    if (Test-Path -LiteralPath (Join-Path $VcpkgRoot '.git')) { $head = (& git -C $VcpkgRoot rev-parse HEAD 2>$null) }
    if ("$head".Trim() -ne $VcpkgCommit) {
        Remove-IfExists $VcpkgRoot
        Invoke-Logged -FilePath 'git' -ArgumentList @('init', '-q', $VcpkgRoot)
        Invoke-Logged -FilePath 'git' -ArgumentList @('-C', $VcpkgRoot, 'remote', 'add', 'origin', 'https://github.com/microsoft/vcpkg.git')
        Invoke-Logged -FilePath 'git' -ArgumentList @('-C', $VcpkgRoot, 'fetch', '-q', '--depth', '1', 'origin', $VcpkgCommit)
        Invoke-Logged -FilePath 'git' -ArgumentList @('-C', $VcpkgRoot, '-c', 'advice.detachedHead=false', 'checkout', '-q', 'FETCH_HEAD')
    }
    if (-not (Test-Path -LiteralPath $vcpkgExe)) {
        Invoke-Logged -FilePath (Join-Path $VcpkgRoot 'bootstrap-vcpkg.bat') -ArgumentList @('-disableMetrics')
    }
    Invoke-Logged -FilePath $Python -ArgumentList @((Join-Path $RepoRoot 'scripts\ci\make-ffmpeg-overlay.py'), $VcpkgRoot, $RepoRoot, $Overlay)

    New-Item -ItemType Directory -Force -Path $VCache | Out-Null
    $env:VCPKG_BINARY_SOURCES = "clear;files,$VCache,readwrite"
    $env:VCPKG_DISABLE_METRICS = '1'
    $savedVcpkgRoot = $env:VCPKG_ROOT
    $env:VCPKG_ROOT = $VcpkgRoot   # ignore any other vcpkg the PC may have
    try {
        # --classic: vcpkg.json in the repo root would otherwise force manifest mode.
        Invoke-Logged -FilePath $vcpkgExe -WorkingDirectory $RepoRoot -ArgumentList (@('install', '--classic', "--overlay-ports=$Overlay", '--clean-after-build') + $VcpkgPackages)
        $list = & $vcpkgExe list --classic
        if ($LASTEXITCODE -ne 0) { throw 'vcpkg list failed' }
        $list | Set-Content -LiteralPath $VcpkgList -Encoding utf8
        $list | ForEach-Object { Add-BuildLog $_ }
        if (-not ($list -match '^ffmpeg:x64-windows')) { throw 'ffmpeg not installed' }
    } finally {
        Remove-Item Env:VCPKG_BINARY_SOURCES, Env:VCPKG_DISABLE_METRICS -ErrorAction SilentlyContinue
        $env:VCPKG_ROOT = $savedVcpkgRoot
    }
    Set-Marker 'ffmpeg' $ffmpegKey
}

# ===========================================================================
# Step 7: CUDA driver headers (= "Stage CUDA driver headers")
# ===========================================================================
Start-Step 7 'Downloading the CUDA driver headers (for native frame generation and VFX super resolution)' 'Check your internet connection (pypi.org must be reachable), then run again.'
$cudaH = Join-Path $CudaHdr 'nvidia\cuda_runtime\include\cuda.h'
if ((Test-Marker 'cuda' $CudaWheel) -and (Test-Path -LiteralPath $cudaH)) {
    Skip-Step 'cuda.h present'
} else {
    # Headers only, from NVIDIA's PyPI wheel; without cuda.h both backends compile out.
    Invoke-Logged -FilePath $Python -ArgumentList @('-m', 'pip', 'install', '--disable-pip-version-check', '--no-deps', '--only-binary=:all:', '--upgrade', '--target', $CudaHdr, $CudaWheel)
    if (-not (Test-Path -LiteralPath $cudaH)) { throw 'cuda.h missing' }
    Set-Marker 'cuda' $CudaWheel
}

# ===========================================================================
# Step 8: configure + build (= "Configure (preset x64-release)" and
#         "Build veyra_qml_ui and shaders"; tests optional)
# ===========================================================================
Start-Step 8 'Compiling Veyra (10-20 minutes the first time, much faster after)' "A compile error usually means the source folder is incomplete or the tools changed. Run again with -Clean (Build-Veyra.cmd -Clean). If it persists, send $LogFile to the developer."
$cache = Join-Path $BuildDir 'CMakeCache.txt'
if (Test-Path -LiteralPath $cache) {
    # A build folder made from a different Veyra checkout cannot be reused.
    $home_ = [regex]::Match((Get-Content -LiteralPath $cache -Raw), '(?m)^CMAKE_HOME_DIRECTORY:INTERNAL=(.+)$').Groups[1].Value.Trim()
    if ($home_ -and ([IO.Path]::GetFullPath($home_).TrimEnd('\') -ne $RepoRoot.TrimEnd('\'))) {
        Say "  Build folder belongs to another checkout ($home_); starting a fresh one." Yellow
        Remove-IfExists $BuildDir
    }
    elseif ((Test-Path -LiteralPath $cache) -and -not (Select-String -LiteralPath $cache -SimpleMatch $SdkVersion -Quiet)) {
        Say "  Build folder was configured with another Windows SDK; starting a fresh one." Yellow
        Remove-IfExists $BuildDir
    }
    elseif (Test-Path -LiteralPath $cache) {
        # A Visual Studio update removes the old MSVC folder; CMake then fails at once.
        $cxx = [regex]::Match((Get-Content -LiteralPath $cache -Raw), '(?m)^CMAKE_CXX_COMPILER:[A-Z]+=(.+)$').Groups[1].Value.Trim()
        if ($cxx -and -not (Test-Path -LiteralPath $cxx)) {
            Say "  Build folder was configured with a compiler that is no longer installed; starting a fresh one." Yellow
            Remove-IfExists $BuildDir
        }
    }
}
$fwd = { param($p) ($p -replace '\\', '/') }
$configureArgs = @(
    '--preset', 'x64-release', '-B', $BuildDir,
    '-DVEYRA_BUILD_QML_UI=ON',
    '-DVEYRA_ENABLE_EXPERIMENTAL_DLSSNR=ON',
    "-DVEYRA_DLSS_SDK_ROOT=$((Resolve-Path -LiteralPath (Join-Path $tpl "nvidia\$DlssSdkFolder")).Path)",
    "-DVEYRA_FFMPEG_ROOT=$(& $fwd $FfmpegRoot)",
    "-DVEYRA_LIBASS_ROOT=$(& $fwd $LibassRoot)",
    "-DVEYRA_LIBDOVI_ROOT=$(& $fwd $DoviRoot)",
    "-DVEYRA_CUDA_DRIVER_INCLUDE_DIR=$(& $fwd (Join-Path $CudaHdr 'nvidia\cuda_runtime\include'))",
    "-DCMAKE_PREFIX_PATH=$QtRoot",
    # CI finds the runner's preinstalled OpenSSL by default search; point at ours explicitly.
    "-DOPENSSL_ROOT_DIR=$(& $fwd $OpenSslRoot)"
)
if (Test-OrtDmlHeaders) {
    # Compiles the DirectML VFG engine (VEYRA_HAS_VFG_AMD_DML), as in the official build.
    $configureArgs += "-DVEYRA_ORT_DML_ROOT=$(& $fwd $OrtDmlRoot)"
}
# MSVC older than 14.44 (VS 17.14, what CI's windows-2022 image ships) hits an
# internal compiler error (C1001 in Hardware.cpp) during /LTCG code generation.
# Build without whole-program optimisation there; updating VS restores it.
$msvcVer = [version](($env:VCToolsVersion -replace '[^0-9.]', '').Trim('.'))
if ($msvcVer -lt [version]'14.44') {
    Say "  MSVC $msvcVer is older than CI's 14.44: building without link-time optimisation (its /LTCG crashes)." Yellow
    Say '  For the fully optimised build, update Visual Studio 2022 in the Visual Studio Installer, then run again.' Yellow
    $configureArgs += '-DVEYRA_ENABLE_LTO=OFF'
} else {
    $configureArgs += '-DVEYRA_ENABLE_LTO=ON'
}
# Not -Quiet: a configure error must be visible in the window, not only in the log.
Invoke-Logged -FilePath 'cmake' -ArgumentList $configureArgs -WorkingDirectory $RepoRoot
Say '  Configured. Compiling (progress is written to the log) ...'
Invoke-Logged -FilePath 'cmake' -ArgumentList @('--build', $BuildDir, '--parallel', '--target', 'veyra_qml_ui')
$shaders = & ninja -C $BuildDir -t targets all | ForEach-Object { ($_ -split ':')[0] } | Where-Object { $_ -match '^veyra_shader_' } | Sort-Object -Unique
if ($LASTEXITCODE -ne 0) { throw 'ninja could not list the shader targets' }
if ($shaders) { Invoke-Logged -FilePath 'cmake' -ArgumentList (@('--build', $BuildDir, '--parallel', '--target') + @($shaders)) -Quiet }
if (-not (Test-Path -LiteralPath (Join-Path $BuildDir 'veyra_qml_ui.exe'))) { throw 'veyra_qml_ui.exe was not produced' }

if ($RunTests) {
    $script:CurrentHint = 'A unit test failed. The app itself was built; run again without -RunTests to package it anyway.'
    Say '  Building and running the CPU-only unit tests (-RunTests) ...'
    $testTargets = @('veyra_logger_tests', 'veyra_edid_peak_tests', 'veyra_dovi_cm4_trim_tests',
        'veyra_dovi_enhanced_curve_tests', 'veyra_instance_recovery_tests',
        'veyra_private_frame_trace_tests', 'veyra_frame_analysis_tests',
        'veyra_caption_presenter_tests',
        'veyra_annexb_parameter_sets_tests', 'veyra_export_timeline_tests',
        'veyra_dlssg_lite_policy_tests', 'veyra_rtx4060ti_profile_tests',
        'veyra_barrier_policy_tests', 'veyra_cpu_thread_policy_tests',
        'veyra_flow_adapt_policy_tests', 'veyra_nvof_input_role_tests',
        'veyra_vrr_profile_tests', 'veyra_audio_gain_tests', 'veyra_parity_tests',
        'veyra_pipeline_tests', 'veyra_scene_tests', 'veyra_ffx_version_select_tests',
        'veyra_capture_latency_queue_tests', 'veyra_decode_packet_buffer_tests',
        'veyra_live_timing_tests', 'veyra_vsr_vfg_hot_path_tests',
        'veyra_present_latency_tests', 'veyra_vfg_overlap_tests',
        'veyra_amd_nr_graph_tests')
    Invoke-Logged -FilePath 'cmake' -ArgumentList (@('--build', $BuildDir, '--parallel', '--target') + $testTargets) -Quiet
    $savedPath = $env:PATH
    try {
        $env:PATH = "$FfmpegRoot\bin;$DoviRoot\bin;$env:PATH"
        Invoke-Logged -FilePath 'ctest' -ArgumentList @('--test-dir', $BuildDir, '--output-on-failure', '--timeout', '180',
            '--exclude-regex', 'screenshot_alpha|veyra_hdmi_bitstream')
        $scratch = Join-Path $env:TEMP 'veyra-unit'
        Remove-IfExists $scratch
        New-Item -ItemType Directory -Force -Path $scratch | Out-Null
        $withDir = @{ 'veyra_logger_tests' = 'logger'; 'veyra_private_frame_trace_tests' = 'private-trace'; 'veyra_frame_analysis_tests' = 'frame-analysis' }
        foreach ($exe in @('veyra_logger_tests', 'veyra_edid_peak_tests', 'veyra_dovi_cm4_trim_tests',
                'veyra_dovi_enhanced_curve_tests', 'veyra_instance_recovery_tests',
                'veyra_private_frame_trace_tests', 'veyra_frame_analysis_tests',
                'veyra_caption_presenter_tests', 'veyra_decode_packet_buffer_tests',
                'veyra_vsr_vfg_hot_path_tests', 'veyra_present_latency_tests',
                'veyra_vfg_overlap_tests',
                'veyra_export_timeline_tests', 'veyra_rtx4060ti_profile_tests',
                'veyra_vrr_profile_tests', 'veyra_audio_gain_tests', 'veyra_parity_tests',
                'veyra_pipeline_tests', 'veyra_scene_tests')) {
            $testArgs = @()
            if ($withDir.ContainsKey($exe)) { $testArgs = @((Join-Path $scratch $withDir[$exe])) }
            Say "    RUN $exe"
            Invoke-Logged -FilePath (Join-Path $BuildDir "$exe.exe") -ArgumentList $testArgs -Quiet
        }
    } finally {
        $env:PATH = $savedPath
    }
}

# ===========================================================================
# Step 9: portable folder (= "Stage portable package", minus zip/attestation)
# ===========================================================================
Start-Step 9 'Packaging the portable Veyra folder' "Close any running Veyra from $Stage (files in use cannot be replaced), then run again."
Save-StageUserData
Remove-IfExists $Stage
New-Item -ItemType Directory -Force -Path $Stage, "$Stage\qml", "$Stage\licenses" | Out-Null
Restore-StageUserData
Copy-Item -LiteralPath (Join-Path $BuildDir 'veyra_qml_ui.exe') -Destination $Stage
Copy-Item -LiteralPath (Join-Path $BuildDir 'qml\Veyra') -Destination "$Stage\qml\Veyra" -Recurse
$shaderRoot = (Resolve-Path -LiteralPath (Join-Path $BuildDir 'shaders')).Path
Get-ChildItem -LiteralPath $shaderRoot -Recurse -Filter *.dxil | ForEach-Object {
    $dst = Join-Path "$Stage\shaders" $_.FullName.Substring($shaderRoot.Length + 1)
    New-Item -ItemType Directory -Force -Path (Split-Path $dst) | Out-Null
    Copy-Item -LiteralPath $_.FullName -Destination $dst
}
Copy-Item -Path "$FfmpegRoot\bin\*.dll" -Destination $Stage
Copy-Item -Path "$DoviRoot\bin\*.dll" -Destination $Stage
$savedPath = $env:PATH
try {
    $env:PATH = "$QtRoot\bin;$env:SystemRoot\System32;$env:SystemRoot"
    # Leave d3dcompiler_47 and DXC to System32: Qt's d3dcompiler_47 is 6.3.9600, without cs_5_1 (#436).
    Invoke-Logged -FilePath $windeployqt -WorkingDirectory $RepoRoot -Quiet -ArgumentList @('--release', '--qmldir', 'qml', '--no-translations',
        '--no-system-d3d-compiler', '--no-system-dxc-compiler',
        '--skip-plugin-types', 'qmltooling,generic', "$Stage\veyra_qml_ui.exe")
} finally {
    $env:PATH = $savedPath
}
foreach ($forbidden in 'dxcompiler.dll', 'dxil.dll', 'd3dcompiler_47.dll') {
    if (Test-Path -LiteralPath (Join-Path $Stage $forbidden)) {
        throw "Forbidden third-party/compiler DLL deployed into the stage: $forbidden"
    }
}
foreach ($file in 'qml/QtCore/qmldir', 'qml/QtCore/qtqmlcoreplugin.dll',
                  'qml/QtQuick/Dialogs/qmldir', 'qml/QtQuick/Dialogs/qtquickdialogsplugin.dll') {
    if (-not (Test-Path -LiteralPath (Join-Path $Stage $file) -PathType Leaf)) { throw "QML deployment is missing $file" }
}
Copy-Item -Path "$env:VCToolsRedistDir\x64\Microsoft.VC143.CRT\*.dll" -Destination $Stage
# The player links OpenSSL's libcrypto (portable-update signature check). CI
# relies on the runner's copy; ship it so the folder runs on any PC.
$crypto = Get-ChildItem -Path "$OpenSslRoot\bin\libcrypto-*-x64.dll", "$OpenSslRoot\libcrypto-*-x64.dll" -ErrorAction SilentlyContinue | Select-Object -First 1
if ($crypto) { Copy-Item -LiteralPath $crypto.FullName -Destination $Stage } else { Say "  Warning: libcrypto DLL not found under $OpenSslRoot; Veyra may not start on PCs without OpenSSL." Yellow }
foreach ($f in 'LICENSE', 'THIRD_PARTY_NOTICES.md', 'README.md', 'README_EN.md') {
    $src = Join-Path $RepoRoot $f
    if (Test-Path -LiteralPath $src) { Copy-Item -LiteralPath $src -Destination $Stage }
}
Copy-Item -Path (Join-Path $RepoRoot 'licenses\*') -Destination "$Stage\licenses" -Recurse
Copy-Item -LiteralPath "$FfmpegRoot\share\ffmpeg\copyright" -Destination "$Stage\licenses\FFMPEG-COPYRIGHT.txt"
Copy-Item -LiteralPath "$FfmpegRoot\share\dav1d\copyright" -Destination "$Stage\licenses\DAV1D-COPYRIGHT.txt"
Copy-Item -LiteralPath "$LibassRoot\share\libass\copyright" -Destination "$Stage\licenses\LIBASS-COPYRIGHT.txt"
Copy-Item -LiteralPath (Join-Path $DoviSource 'LICENSE') -Destination "$Stage\licenses\LIBDOVI-LICENSE.txt"
if ($crypto -and (Test-Path -LiteralPath "$OpenSslRoot\license.txt")) { Copy-Item -LiteralPath "$OpenSslRoot\license.txt" -Destination "$Stage\licenses\OPENSSL-LICENSE.txt" }

$commit = 'unknown (no .git folder; downloaded as a zip)'
if (Test-Path -LiteralPath (Join-Path $RepoRoot '.git')) {
    $c = & git -C $RepoRoot rev-parse HEAD 2>$null
    if ($LASTEXITCODE -eq 0 -and $c) { $commit = "$c".Trim() }
}

# Optional: proprietary runtimes from an official Veyra install.
$runtimeNote = ''
if ($OriginalVeyraDir) {
    $script:CurrentHint = 'Point -OriginalVeyraDir at the folder that contains the official Veyra (the one with veyra_qml_ui.exe and a runtime folder).'
    $orig = $OriginalVeyraDir
    if (Test-Path -LiteralPath $orig -PathType Leaf) { $orig = Split-Path -Parent $orig }
    if (-not (Test-Path -LiteralPath $orig -PathType Container)) { throw "OriginalVeyraDir '$OriginalVeyraDir' does not exist" }
    $orig = (Resolve-Path -LiteralPath $orig).Path
    # Look in the folder, its parent, and up to two levels down. Managed installs
    # keep a runtime_local beside versions\, and one runtime under each
    # versions\<semver>-<hash>\ folder. When several runtime folders exist,
    # use the highest semver (then newest LastWriteTime, then shortest path).
    $searchRoots = @($orig, (Split-Path -Parent $orig)) | Where-Object { $_ }
    $copied = @()
    $rt = Find-OriginalRuntimeDir -Orig $orig -Name 'runtime' -SearchRoots $searchRoots
    if ($rt) {
        $picked = Get-VeyraVersionFromPath $rt
        if ($picked) { Say "  Using runtimes from Veyra $picked" }
        Say "  Copying proprietary runtimes from $rt ..."
        Copy-Item -LiteralPath $rt -Destination (Join-Path $Stage 'runtime') -Recurse -Force
        $copied += 'runtime\'
    }
    $rtl = Find-OriginalRuntimeDir -Orig $orig -Name 'runtime_local' -SearchRoots $searchRoots
    if ($rtl) {
        Say "  Copying GPU files from $rtl (skipping the original's settings, profiles and logs) ..."
        $dstRoot = Join-Path $Stage 'runtime_local'
        New-Item -ItemType Directory -Force -Path $dstRoot | Out-Null
        Get-ChildItem -LiteralPath $rtl -Force | Where-Object { $_.Name -notmatch '^(user-data.*|logs?|profiles?|cache|crash.*)$' -and $_.Extension -notin '.json', '.ini', '.log' } |
            ForEach-Object { Copy-Item -LiteralPath $_.FullName -Destination $dstRoot -Recurse -Force }
        $copied += 'runtime_local\ (GPU files only)'
    }
    foreach ($r in $searchRoots) {
        Get-ChildItem -Path (Join-Path $r 'nvngx_*.dll'), (Join-Path $r '*.addon64') -ErrorAction SilentlyContinue | ForEach-Object {
            Copy-Item -LiteralPath $_.FullName -Destination $Stage -Force; $copied += $_.Name
        }
    }
    if ($copied.Count -eq 0) {
        Say "  Warning: no runtime or runtime_local folder found under $orig. DLSS, XeSS and RIFE will be unavailable." Yellow
        $runtimeNote = "No proprietary runtimes found in $orig."
    } else {
        $runtimeNote = "Proprietary runtimes copied from $orig : $($copied -join ', ')"
    }
}

if ($ImportOriginalSettings) {
    if (-not $OriginalVeyraDir) {
        Say '  -ImportOriginalSettings needs -OriginalVeyraDir; skipping the settings import.' Yellow
    } else {
        try {
            Say '  Importing saved presets and settings from the original Veyra ...'
            & (Join-Path $PSScriptRoot 'import-original-settings.ps1') -OriginalVeyraDir $OriginalVeyraDir -ForkDir $Stage
        } catch {
            Say "  Settings import skipped: $($_.Exception.Message)" Yellow
            Say '  Close Veyra and run .\Import-Original-Settings.cmd to retry; the build itself is fine.' Yellow
        }
    }
}

@"
CodyKoInABox's Veyra - local build made with Build-Veyra.cmd on $(Get-Date -Format 'yyyy-MM-dd HH:mm').
Not an official Veyra release.
$(if ($runtimeNote) { $runtimeNote } else { 'DLSS, XeSS and other proprietary GPU runtimes, RIFE models, and optional audio packages are absent. Rebuild with -OriginalVeyraDir to copy them from an official Veyra install.' })
"@ | Set-Content -LiteralPath "$Stage\LOCAL-BUILD.txt" -Encoding utf8

[ordered]@{
    commit = $commit; builtBy = 'scripts/build-veyra-easy.ps1'; builtAt = (Get-Date -Format o)
    msvc = $env:VCToolsVersion; windowsSdk = $env:WindowsSDKVersion; qt = $QtVersion
    vcpkgCommit = $VcpkgCommit; vcpkgPackages = (Get-Content -LiteralPath $VcpkgList)
    sdks = (Get-Content -LiteralPath $SdkManifest -Raw | ConvertFrom-Json)
    openssl = $OpenSslRoot
    notIncluded = $(if ($runtimeNote) { $runtimeNote } else { 'Proprietary GPU runtimes (runtime/, runtime_local/), BGM, VB-CABLE package' })
} | ConvertTo-Json -Depth 6 | Set-Content -LiteralPath "$Stage\BUILD-INFO.json" -Encoding utf8

$exePath = Join-Path $Stage 'veyra_qml_ui.exe'
$sizeMb = [math]::Round(((Get-ChildItem -LiteralPath $Stage -Recurse -File | Measure-Object Length -Sum).Sum / 1MB), 0)
Say "  veyra_qml_ui.exe  sha256 $((Get-FileHash -LiteralPath $exePath).Hash.ToLowerInvariant())"

$script:CurrentStep = 'Done'
Write-Host ''
Say '==================================================================' Green
Say ' Veyra is built!' Green
Say "   Folder : $Stage  ($sizeMb MB)" Green
Say "   Start  : double-click veyra_qml_ui.exe in that folder" Green
Say '   The folder is portable: copy it anywhere you like.' Green
Say '   (It is recreated on every build; your Veyra settings are kept and put back.)' Green
if (-not $OriginalVeyraDir) {
    Say ''
    Say ' DLSS, XeSS and RIFE need NVIDIA/Intel files that cannot be shipped here.' Yellow
    Say ' To include them from your official Veyra install, run again with:' Yellow
    Say '   Build-Veyra.cmd -OriginalVeyraDir "C:\path\to\original\Veyra"' Yellow
}
Say '==================================================================' Green
"==== finished $(Get-Date -Format o) ====" | Out-File -FilePath $LogFile -Append -Encoding utf8
if (-not $NoExplorer) { Start-Process explorer.exe -ArgumentList "`"$Stage`"" }
exit 0
