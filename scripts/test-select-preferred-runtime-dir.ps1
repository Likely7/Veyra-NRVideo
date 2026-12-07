# Prove Find-OriginalRuntimeDir picks the newest installed Veyra runtime.
# Safe to run on Linux: uses a temporary directory tree, not a real install.
#   /tmp/pwsh/pwsh -NoProfile -File scripts/test-select-preferred-runtime-dir.ps1

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

. (Join-Path $PSScriptRoot 'Select-PreferredRuntimeDir.ps1')

$script:Failed = 0
function Expect-Eq([string]$Name, $Actual, $Expected) {
    if ("$Actual" -ne "$Expected") {
        Write-Host "FAIL: $Name" -ForegroundColor Red
        Write-Host "  expected: $Expected"
        Write-Host "  actual:   $Actual"
        $script:Failed++
    } else {
        Write-Host "PASS: $Name"
    }
}

function New-RuntimeTree([string]$Root, [string[]]$Versions, [switch]$WithRootRuntimeLocal, [string[]]$VersionedRuntimeLocal) {
    New-Item -ItemType Directory -Force -Path $Root | Out-Null
    foreach ($v in $Versions) {
        New-Item -ItemType Directory -Force -Path (Join-Path $Root "versions/$v/runtime") | Out-Null
    }
    if ($WithRootRuntimeLocal) {
        New-Item -ItemType Directory -Force -Path (Join-Path $Root 'runtime_local') | Out-Null
    }
    foreach ($v in $VersionedRuntimeLocal) {
        New-Item -ItemType Directory -Force -Path (Join-Path $Root "versions/$v/runtime_local") | Out-Null
    }
}

function Find-In([string]$Root, [string]$Name = 'runtime') {
    $searchRoots = @($Root, (Split-Path -Parent $Root)) | Where-Object { $_ }
    return Find-OriginalRuntimeDir -Orig $Root -Name $Name -SearchRoots $searchRoots
}

$stamp = [DateTime]::Now.ToString('yyyyMMddHHmmssfff')
$work = Join-Path ([IO.Path]::GetTempPath()) "veyra-runtime-select-$stamp"
New-Item -ItemType Directory -Force -Path $work | Out-Null
try {
    # 2.2.4 must win even when its path is longer (the old sort used FullName length).
    $caseA = Join-Path $work 'case-2.2.4-over-2.2.3'
    New-RuntimeTree $caseA @('2.2.3-6f50f7c78b0a', '2.2.4-0123456789abcdef0123456789ab') -WithRootRuntimeLocal
    $gotA = Find-In $caseA
    Expect-Eq '2.2.4 is picked over 2.2.3 (longer path)' $gotA (Join-Path $caseA 'versions/2.2.4-0123456789abcdef0123456789ab/runtime')
    $verA = Get-VeyraVersionFromPath $gotA
    Expect-Eq 'log version for 2.2.4' "Using runtimes from Veyra $verA" 'Using runtimes from Veyra 2.2.4'
    $rtlA = Find-In $caseA 'runtime_local'
    Expect-Eq 'runtime_local stays at the install root' $rtlA (Join-Path $caseA 'runtime_local')

    # Numeric semver: string sort would pick 2.9.0 over 2.10.0.
    $caseB = Join-Path $work 'case-2.10.0-over-2.9.0'
    New-RuntimeTree $caseB @('2.9.0-aaaaaaaa', '2.10.0-bbbbbbbb')
    $gotB = Find-In $caseB
    Expect-Eq '2.10.0 is picked over 2.9.0' $gotB (Join-Path $caseB 'versions/2.10.0-bbbbbbbb/runtime')
    $verB = Get-VeyraVersionFromPath $gotB
    Expect-Eq 'log version for 2.10.0' "Using runtimes from Veyra $verB" 'Using runtimes from Veyra 2.10.0'

    # Same version, two hashes: newest LastWriteTime wins; shortest path is the tie-break.
    $caseC = Join-Path $work 'case-same-version-newer-mtime'
    New-RuntimeTree $caseC @('2.2.4-oldhash', '2.2.4-newhashxx')
    $old = Get-Item (Join-Path $caseC 'versions/2.2.4-oldhash/runtime')
    $new = Get-Item (Join-Path $caseC 'versions/2.2.4-newhashxx/runtime')
    $old.LastWriteTime = [datetime]'2024-01-01 12:00:00'
    $new.LastWriteTime = [datetime]'2026-12-01 12:00:00'
    $gotC = Find-In $caseC
    Expect-Eq 'same semver prefers newer LastWriteTime' $gotC $new.FullName

    # runtime_local under a version folder must not beat the shared root copy.
    $caseD = Join-Path $work 'case-root-runtime_local'
    New-RuntimeTree $caseD @('2.2.4-abcdef') -WithRootRuntimeLocal -VersionedRuntimeLocal @('2.2.4-abcdef')
    $rtlD = Find-In $caseD 'runtime_local'
    Expect-Eq 'root runtime_local wins over versions\\...\\runtime_local' $rtlD (Join-Path $caseD 'runtime_local')
}
finally {
    if (Test-Path -LiteralPath $work) { Remove-Item -LiteralPath $work -Recurse -Force }
}

if ($script:Failed -gt 0) {
    Write-Host "$($script:Failed) test(s) failed." -ForegroundColor Red
    exit 1
}
Write-Host 'All tests passed.' -ForegroundColor Green
exit 0
