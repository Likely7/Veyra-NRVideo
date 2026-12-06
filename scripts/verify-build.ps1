<#
.SYNOPSIS
  Post-build verification: unit tests + deployment consistency + zero errors in runtime logs.

.DESCRIPTION
  Fusion 2026-11-10 Three types of problems exposed when upgrading to 2.1.4, run it after each build:
    1. Unit testing (preset library encode/decode, effect chain, repair contract) - grabbing version number/self-test regression;
    2. Deployment consistency (the exe in the deployment directory must be equal to the exe just built) - to prevent only changing the source code without changing the program;
    3. Start/exit while running, only look at the newly added log lines this time - catch errors that only occur when running
       (For example, "Mode session encoding verification failed" in 2.1.4, QML binding deleted attributes).

  If any item fails, the exit code is 1 and the failed item is printed.

.PARAMETER BuildDir
  Build directory, must be specified explicitly.

.PARAMETER DeployDir
  The deployed running directory must be specified explicitly. Verification writes only the task evidence directory.

.PARAMETER SkipBuild
  Skip building and just run tests and runtime checks.

.PARAMETER RunSeconds
  Startup time for runtime checks, default 8 seconds (--exit-after).

.EXAMPLE
  powershell -ExecutionPolicy Bypass -File scripts/verify-build.ps1

.EXAMPLE
  powershell -ExecutionPolicy Bypass -File scripts/verify-build.ps1 -SkipBuild
#>
[CmdletBinding()]
param(
    [Parameter(Mandatory=$true)][string]$BuildDir,
    [Parameter(Mandatory=$true)][string]$DeployDir,
    [string]$EvidenceDir = 'E:/project/Veyra/tests/verify-build',
    [string]$VcVars = '',
    [switch]$SkipBuild,
    [ValidateRange(1,240)][int]$RunSeconds = 8
)

$ErrorActionPreference = 'Stop'
$failures = New-Object System.Collections.Generic.List[string]

function Fail([string]$msg) {
    $failures.Add($msg) | Out-Null
    Write-Host "FAIL  $msg" -ForegroundColor Red
}
function Ok([string]$msg) {
    Write-Host "OK    $msg" -ForegroundColor Green
}
function Info([string]$msg) {
    Write-Host "      $msg" -ForegroundColor DarkGray
}

Write-Host '=== 1/4 Build ===' -ForegroundColor Cyan
if ($SkipBuild) {
    Info 'Skip (-SkipBuild)'
} else {
    $vcvars = $VcVars
    if (-not $vcvars) {
        $vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio/Installer/vswhere.exe'
        if (Test-Path -LiteralPath $vswhere) {
            $vs = & $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
            if ($vs) { $vcvars = Join-Path $vs 'VC/Auxiliary/Build/vcvars64.bat' }
        }
    }
    if (-not (Test-Path $vcvars)) { Fail "vcvars64.bat not found: $vcvars" }
    $targets = 'veyra_qml_ui veyra_preset_library_tests veyra_effect_chain_tests veyra_repair_contract_tests veyra_live_timing_tests'
    $cmd = "call `"$vcvars`" >nul && cmake --build `"$BuildDir`" --target $targets -j 2"
    cmd /c $cmd
    if ($LASTEXITCODE -ne 0) { Fail "Build failed (exit $LASTEXITCODE)" } else { Ok 'Build passes' }
}

Write-Host ''
Write-Host '=== 2/4 Unit Test ===' -ForegroundColor Cyan

# Some tests dynamically link FFmpeg (veyra_engine's AV library), and the DLL is not in the build directory:
# Find the FFmpeg root from CMakeCache and inject bin into PATH, otherwise the test exits with 0xC0000135.
$ffmpegBin = $null
$cache = Join-Path $BuildDir 'CMakeCache.txt'
if (Test-Path $cache) {
    $m = Select-String -Path $cache -Pattern '^VEYRA_FFMPEG_ROOT:PATH=(.+)$' | Select-Object -First 1
    if ($m) {
        $root = $m.Matches[0].Groups[1].Value.Trim()
        $candidate = Join-Path $root 'bin'
        if (Test-Path $candidate) { $ffmpegBin = $candidate }
    }
}
if ($ffmpegBin) {
    $env:PATH = "$ffmpegBin;$env:PATH"
    Info "FFmpeg DLL: $ffmpegBin"
} else {
    Info 'FFmpeg bin was not found. If the test reports 0xC0000135, please check VEYRA_FFMPEG_ROOT of CMakeCache.'
}
$tests = @('veyra_preset_library_tests', 'veyra_effect_chain_tests', 'veyra_repair_contract_tests', 'veyra_live_timing_tests')
foreach ($t in $tests) {
    $exe = Join-Path $BuildDir "$t.exe"
    if (-not (Test-Path $exe)) { Fail "$t.exe does not exist"; continue }
    # Run from the build directory: the test binaries load runtime DLLs relative to cwd.
    Push-Location $BuildDir
    try { $out = & $exe 2>&1 | Out-String; $rc = $LASTEXITCODE }
    finally { Pop-Location }
    $pass = ([regex]::Matches($out, 'PASS')).Count
    $fail = ([regex]::Matches($out, 'FAIL')).Count
    if ($rc -ne 0) {
        Fail "$t exit code $rc"
        $out -split "`n" | Select-String -Pattern 'FAIL' | Select-Object -First 5 | ForEach-Object { Info $_.Line.Trim() }
    } elseif ($fail -gt 0) {
        Fail "$t has $fail FAILs (PASS $pass)"
    } else {
        Ok "$t pass (PASS $pass)"
    }
}

Write-Host ''
Write-Host '=== 3/4 Deployment Consistency ===' -ForegroundColor Cyan
$built = Join-Path $BuildDir 'veyra_qml_ui.exe'
$deployed = Join-Path $DeployDir 'veyra_qml_ui.exe'
$runtimeOk = $false
if (-not (Test-Path $built)) {
    Fail "Build product does not exist: $built"
} elseif (-not (Test-Path $deployed)) {
    Fail "The deployment directory does not exist or does not have exe: $deployed"
} else {
    $h1 = (Get-FileHash $built -Algorithm SHA256).Hash.ToLower()
    $h2 = (Get-FileHash $deployed -Algorithm SHA256).Hash.ToLower()
    if ($h1 -ne $h2) {
        Fail "The deployment exe is inconsistent with the build (deployment $($h2.Substring(0,16)) / build $($h1.Substring(0,16))), deploy first and then verify"
    } else {
        Ok "Deploy exe consistent ($($h1.Substring(0,16))...)"
        $runtimeOk = $true
    }
}

Write-Host ''
Write-Host '=== 4/4 Runtime Log ===' -ForegroundColor Cyan
if (-not $runtimeOk) {
    Info 'Skip (deployment inconsistent or missing)'
} else {
    $logsDir = Join-Path $EvidenceDir ('run-' + [guid]::NewGuid().ToString('N'))
    New-Item -ItemType Directory -Force -Path $logsDir | Out-Null
    $log = Join-Path $logsDir 'veyra-qml.log'
    $before = 0
    if (Test-Path $log) { $before = (Get-Item $log).Length }
    $dataDir = Join-Path $logsDir 'profile'
    New-Item -ItemType Directory -Force -Path $dataDir | Out-Null
    '{"introMusic":false,"introAnimation":false,"prewarmEnhancement":false}' | Set-Content -LiteralPath (Join-Path $dataDir 'qml-preferences.v1.json') -Encoding utf8
    $previousLog = $env:VEYRA_LOG_FILE
    $env:VEYRA_LOG_FILE = $log
    $proc = Start-Process -FilePath $deployed `
        -ArgumentList @('--data-dir', ('"' + $dataDir + '"'), '--exit-after', "$($RunSeconds * 1000)") `
        -WorkingDirectory $DeployDir -WindowStyle Hidden -PassThru -Wait
    $env:VEYRA_LOG_FILE = $previousLog
    if ($proc.ExitCode -ne 0) {
        Fail "Runtime startup exit code $($proc.ExitCode)"
    } else {
        Ok "Runtime starts/exits normally (--exit-after $RunSeconds)"
    }
    Start-Sleep -Milliseconds 500
    $text = ''
    if (Test-Path $log) {
        $fs = [System.IO.File]::Open($log, 'Open', 'Read', 'ReadWrite')
        try {
            if ($fs.Length -gt $before) {
                $fs.Position = $before
                $sr = New-Object System.IO.StreamReader($fs)
                $text = $sr.ReadToEnd()
                $sr.Dispose()
            }
        } finally { $fs.Dispose() }
    }
    $errors = @($text -split "`n" | Where-Object { $_ -match '\[ERROR\]' })
    $warns  = @($text -split "`n" | Where-Object { $_ -match '\[WARN \]' })
    if ($errors.Count -gt 0) {
        Fail "There are $($errors.Count) ERRORs in this run"
        $errors | Select-Object -First 5 | ForEach-Object { Info $_.Trim() }
    } else {
        Ok 'There are 0 ERRORs in this run'
    }
    if ($warns.Count -gt 0) {
        Info "There are also $($warns.Count) WARNs (not judged as failure, just take a look manually)"
        $warns | Select-Object -First 5 | ForEach-Object { Info $_.Trim() }
    }
}

Write-Host ''
if ($failures.Count -eq 0) {
    Write-Host '=== All passed ===' -ForegroundColor Green
    exit 0
} else {
    Write-Host "=== $($failures.Count) items failed ===" -ForegroundColor Red
    $failures | ForEach-Object { Write-Host "  - $_" -ForegroundColor Red }
    exit 1
}
