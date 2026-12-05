# SPDX-License-Identifier: GPL-3.0-only
# Collect one app-agnostic sample of an already installed Veyra, then optionally
# compare the upstream install with this fork.
#
# The upstream app has no diagnostics exporter. This script does not read a
# Veyra trace. It records PresentMon (frame time, present mode, and the
# displayed-time columns when PresentMon fills them), a query-only nvidia-smi
# sample, and per-process CPU. A phone slow-motion count is a CSV you fill in.
# It does not set GPU clocks, persistence, or power, and it does not relaunch
# itself as administrator.
#
# Same scenario on both installs, on the 2560x1440 200 Hz panel:
#   1. Close the other Veyra. Adapter GPU numbers include every process on the GPU.
#   2. Open one install, the same Ripsaw input, the same format, and let the picture run.
#      Do not change the script's defaults to match a different panel unless the panel changed.
#   3. Collect the upstream exe, then the fork exe, for the same number of seconds.
#   4. On the fork only, a private frame trace can be turned into latency-run.json
#      with harness.py export-run. Pass that file to -ForkLatency. present_return in
#      that file stops when Present returns. It is not screen latency.
#   5. Optional: film a click marker and the preview in phone slow motion. Count frames
#      from the marker change to the first panel change. Put the camera's own fps in
#      photon-camera.csv. The script does not watch the video. One 200 Hz refresh is
#      5 ms; the camera count is not required to match it.
#
#   powershell -NoProfile -ExecutionPolicy Bypass -File tools\measurement_harness\collect-compare.ps1 `
#     -App original -ExePath 'C:\Program Files\VeyraUpstream\veyra_qml_ui.exe' -WorkDir 'D:\tests\veyra-host'
#   powershell -NoProfile -ExecutionPolicy Bypass -File tools\measurement_harness\collect-compare.ps1 `
#     -App fork -ExePath 'D:\VeyraFork\veyra_qml_ui.exe' -WorkDir 'D:\tests\veyra-host' -Compare
#
# PresentMon is a separate Intel tool (PresentMon.exe). This repository does not ship it.
# If ETW access is denied, open an elevated PowerShell yourself and run the script again.
# This script does not ask PresentMon to relaunch itself for administrator rights.

[CmdletBinding()]
param(
    [Parameter(Mandatory = $true)]
    [ValidateSet('original', 'fork')]
    [string] $App,

    [Parameter(Mandatory = $true)]
    [string] $ExePath,

    [Parameter(Mandatory = $true)]
    [string] $WorkDir,

    [int] $Seconds = 60,
    [string] $PresentMon = '',
    [string] $LaunchArgs = '',
    [switch] $Launch,
    [switch] $Compare,
    [string] $ForkLatency = '',
    [int] $DisplayWidth = 2560,
    [int] $DisplayHeight = 1440,
    [int] $DisplayHz = 200,
    [string] $Python = 'py -3'
)

Set-StrictMode -Version 2.0
$ErrorActionPreference = 'Stop'

$GpuHeader = 'unix_s,utilization_gpu_percent,utilization_memory_percent,clock_sm_mhz,clock_mem_mhz,memory_used_mib,memory_total_mib,power_w,temperature_c'
$CpuHeader = 'unix_s,pid,process_name,cpu_percent_of_one_core,working_set_mib'
$PhoneHeader = 'trial,camera_fps,frames_from_marker_to_panel'
$Invariant = [Globalization.CultureInfo]::InvariantCulture

function Format-InvariantNumber($value) {
    if ($null -eq $value) { return '' }
    return ([double] $value).ToString('G9', $Invariant)
}

function Parse-InvariantNumber([string] $text) {
    if ([string]::IsNullOrWhiteSpace($text)) { return $null }
    $trimmed = $text.Trim()
    if ($trimmed -in @('[N/A]', '[Not Supported]', 'N/A', 'NA')) { return $null }
    $parsed = 0.0
    $styles = [Globalization.NumberStyles]::Float
    if ([double]::TryParse($trimmed, $styles, $Invariant, [ref] $parsed)) { return $parsed }
    if ([double]::TryParse($trimmed, $styles, [Globalization.CultureInfo]::CurrentCulture, [ref] $parsed)) { return $parsed }
    return $null
}

function Write-CsvLine([IO.StreamWriter] $writer, [string[]] $fields) {
    $encoded = foreach ($field in $fields) {
        $text = [string] $field
        if ($text.IndexOfAny([char[]] @(',', '"', "`r", "`n")) -ge 0) {
            '"' + $text.Replace('"', '""') + '"'
        } else {
            $text
        }
    }
    $writer.WriteLine(($encoded -join ','))
}

function Test-WorkDir([string] $path, [string] $repoRoot) {
    if (-not [IO.Path]::IsPathRooted($path)) {
        throw "work dir must be an absolute path"
    }
    $full = [IO.Path]::GetFullPath($path)
    $repo = [IO.Path]::GetFullPath($repoRoot)
    if ($full.TrimEnd('\') -eq $repo.TrimEnd('\')) {
        throw "work dir must be outside the source tree"
    }
    if ($full.StartsWith($repo + '\', [StringComparison]::OrdinalIgnoreCase)) {
        throw "work dir must be outside the source tree"
    }
    $folded = $full.ToLowerInvariant()
    foreach ($blocked in @('\appdata\', '\program files\', '\program files (x86)\', '\veyravirtualcamera\')) {
        if ($folded.Contains($blocked)) {
            throw "work dir looks like a user config or an installed component path"
        }
    }
    if ($full.TrimEnd('\') -eq [IO.Path]::GetPathRoot($full).TrimEnd('\')) {
        throw "work dir must not be a drive root"
    }
    return $full
}

function Get-MatchingProcesses([string] $exeFullPath) {
    $wanted = [IO.Path]::GetFullPath($exeFullPath)
    $found = @()
    foreach ($item in @(Get-CimInstance Win32_Process)) {
        if (-not $item.ExecutablePath) { continue }
        $candidate = [IO.Path]::GetFullPath($item.ExecutablePath)
        if ($candidate -ieq $wanted) { $found += $item }
    }
    return $found
}

function Find-PresentMon([string] $requested) {
    if ($requested) {
        if (-not (Test-Path -LiteralPath $requested)) { throw "PresentMon was not found at $requested" }
        return (Resolve-Path -LiteralPath $requested).Path
    }
    foreach ($name in @('PresentMon.exe', 'PresentMon64.exe')) {
        $command = Get-Command $name -ErrorAction SilentlyContinue
        if ($command) { return $command.Source }
    }
    return $null
}

function Get-PresentMonArguments([string] $exe, [int] $processId, [string] $csvPath, [int] $timedSeconds) {
    $help = ''
    try {
        $help = (& $exe --help 2>&1 | Out-String)
    } catch {
        $help = ''
    }
    if ($help -match '--output_file') {
        return @(
            '--session_name', 'VeyraHostCompare',
            '--stop_existing_session',
            '--process_id', "$processId",
            '--output_file', $csvPath,
            '--timed', "$timedSeconds",
            '--terminate_after_timed',
            '--no_console_stats'
        )
    }
    return @(
        '-process_id', "$processId",
        '-output', $csvPath,
        '-timed', "$timedSeconds"
    )
}

if ($Seconds -lt 5 -or $Seconds -gt 1800) {
    throw "Seconds must be from 5 to 1800"
}
if ($DisplayWidth -lt 1 -or $DisplayHeight -lt 1 -or $DisplayHz -le 0) {
    throw "display width, height, and refresh must be positive"
}

$RepoRoot = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
$WorkFull = Test-WorkDir $WorkDir $RepoRoot
$ExeFull = [IO.Path]::GetFullPath($ExePath)
if (-not (Test-Path -LiteralPath $ExeFull)) {
    throw "exe was not found: $ExeFull"
}

New-Item -ItemType Directory -Force -Path $WorkFull | Out-Null
$OutDir = Join-Path $WorkFull $App
New-Item -ItemType Directory -Force -Path $OutDir | Out-Null

$running = @(Get-MatchingProcesses $ExeFull)
if ($Launch -and $running.Count -gt 0) {
    throw "the exe is already running; close it or collect without -Launch"
}
if ($Launch) {
    $started = Start-Process -FilePath $ExeFull -ArgumentList $LaunchArgs -PassThru
    $deadline = (Get-Date).AddSeconds(30)
    do {
        Start-Sleep -Milliseconds 200
        $running = @(Get-MatchingProcesses $ExeFull)
    } while ($running.Count -eq 0 -and (Get-Date) -lt $deadline)
    if ($running.Count -eq 0) {
        throw "the launched process did not stay running"
    }
}
if ($running.Count -ne 1) {
    throw "expected exactly one running process for this exe path, found $($running.Count). Close the other install before collecting."
}
$target = $running[0]
$targetPid = [int] $target.ProcessId
$notes = @(
    'Query only. GPU clocks, persistence, and power limits were not changed.',
    'PresentMon was not asked to restart as administrator. If ETW access is denied, open an elevated PowerShell yourself.',
    'present_return from a fork trace is not screen latency. PresentMon MsUntilDisplayed is not a phone-camera photon count.'
)

$presentMonPath = Find-PresentMon $PresentMon
$presentMonCommand = @()
$presentMonProcess = $null
$presentCsv = Join-Path $OutDir 'presentmon.csv'
if ($presentMonPath) {
    $presentMonCommand = @(Get-PresentMonArguments $presentMonPath $targetPid $presentCsv $Seconds)
    $presentMonProcess = Start-Process -FilePath $presentMonPath -ArgumentList $presentMonCommand -PassThru -WindowStyle Hidden
    $notes += "PresentMon command recorded in this manifest. Session name VeyraHostCompare does not stop a default PresentMon session on older builds that ignore --session_name."
} else {
    $notes += 'PresentMon was not found on PATH. Frame time, present mode, and displayed-time estimates were not collected.'
}

$gpuName = ''
$nvidia = Get-Command nvidia-smi -ErrorAction SilentlyContinue
$gpuCsv = Join-Path $OutDir 'gpu.csv'
$cpuCsv = Join-Path $OutDir 'cpu.csv'
$gpuWriter = New-Object IO.StreamWriter($gpuCsv, $false, (New-Object Text.UTF8Encoding $false))
$cpuWriter = New-Object IO.StreamWriter($cpuCsv, $false, (New-Object Text.UTF8Encoding $false))
try {
    Write-CsvLine $gpuWriter ($GpuHeader -split ',')
    Write-CsvLine $cpuWriter ($CpuHeader -split ',')
    $process = Get-Process -Id $targetPid
    $previousCpu = $process.TotalProcessorTime.TotalSeconds
    $previousWall = 0.0
    $clock = [Diagnostics.Stopwatch]::StartNew()
    while ($clock.Elapsed.TotalSeconds -lt $Seconds) {
        Start-Sleep -Seconds 1
        try { $process.Refresh() } catch { break }
        if ($process.HasExited) { break }
        $nowCpu = $process.TotalProcessorTime.TotalSeconds
        $wallSeconds = $clock.Elapsed.TotalSeconds
        $cpuStep = $wallSeconds - $previousWall
        $cpuValue = ''
        if ($cpuStep -gt 0) {
            # 100 means this process occupied one logical core for the whole step.
            $cpuValue = Format-InvariantNumber ((($nowCpu - $previousCpu) / $cpuStep) * 100.0)
        }
        $previousCpu = $nowCpu
        $previousWall = $wallSeconds
        $unix = [DateTimeOffset]::UtcNow.ToUnixTimeMilliseconds() / 1000.0
        if ($nvidia) {
            $raw = & nvidia-smi --query-gpu=utilization.gpu,utilization.memory,clocks.sm,clocks.mem,memory.used,memory.total,power.draw,temperature.gpu --format=csv,noheader,nounits
            if (-not $gpuName) {
                $nameRaw = & nvidia-smi --query-gpu=name --format=csv,noheader
                $named = @(@($nameRaw) | Where-Object { $_ })
                if ($named.Count -gt 0) { $gpuName = [string] $named[0] }
                if ($named.Count -gt 1) {
                    $notes += 'nvidia-smi listed more than one GPU. Only the first row is sampled.'
                }
            }
            $line = @(@($raw) | Where-Object { $_ })[0]
            $parts = @()
            if ($line) { $parts = @($line -split ',') }
            $numbers = @()
            for ($i = 0; $i -lt 8; $i++) {
                $token = ''
                if ($i -lt $parts.Count) { $token = $parts[$i] }
                $parsed = Parse-InvariantNumber $token
                $numbers += (Format-InvariantNumber $parsed)
            }
            Write-CsvLine $gpuWriter (@((Format-InvariantNumber $unix)) + $numbers)
        }
        Write-CsvLine $cpuWriter @(
            (Format-InvariantNumber $unix),
            "$targetPid",
            $process.ProcessName,
            $cpuValue,
            (Format-InvariantNumber ($process.WorkingSet64 / 1048576.0))
        )
    }
} finally {
    $gpuWriter.Dispose()
    $cpuWriter.Dispose()
}
if (-not $nvidia) {
    $notes += 'nvidia-smi was not on PATH. GPU rows were not written.'
}

if ($presentMonProcess -and -not $presentMonProcess.HasExited) {
    $null = $presentMonProcess.WaitForExit(15000)
    if (-not $presentMonProcess.HasExited) {
        Stop-Process -Id $presentMonProcess.Id -Force
        $notes += 'PresentMon was still running after the timed window. The script stopped that PresentMon process only.'
    }
}

$phoneCsv = Join-Path $OutDir 'photon-camera.csv'
if (-not (Test-Path -LiteralPath $phoneCsv)) {
    $phoneWriter = New-Object IO.StreamWriter($phoneCsv, $false, (New-Object Text.UTF8Encoding $false))
    try { Write-CsvLine $phoneWriter ($PhoneHeader -split ',') } finally { $phoneWriter.Dispose() }
    $notes += 'photon-camera.csv has a header only. Fill trial, camera_fps, and frames_from_marker_to_panel from a phone slow-motion count. The script does not watch video.'
}

$manifest = [ordered] @{
    schema = 'veyra-host-collect/1'
    app = $App
    exe_name = [IO.Path]::GetFileName($ExeFull)
    exe_path = $ExeFull
    pid = $targetPid
    seconds_requested = $Seconds
    display = @{
        width = $DisplayWidth
        height = $DisplayHeight
        refresh_hz = $DisplayHz
        detected = $false
    }
    presentmon_started = [bool] $presentMonPath
    presentmon_command = @($presentMonCommand)
    nvidia_smi_query = @(
        'nvidia-smi',
        '--query-gpu=utilization.gpu,utilization.memory,clocks.sm,clocks.mem,memory.used,memory.total,power.draw,temperature.gpu',
        '--format=csv,noheader,nounits'
    )
    gpu_name = $gpuName
    changed_driver_settings = $false
    notes = @($notes)
}
$manifestPath = Join-Path $OutDir 'collect-manifest.json'
$manifestJson = $manifest | ConvertTo-Json -Depth 6
$manifestWriter = New-Object IO.StreamWriter($manifestPath, $false, (New-Object Text.UTF8Encoding $false))
try { $manifestWriter.Write($manifestJson) } finally { $manifestWriter.Dispose() }
Write-Output $OutDir

if ($Compare) {
    $originalDir = Join-Path $WorkFull 'original'
    $forkDir = Join-Path $WorkFull 'fork'
    if (-not (Test-Path -LiteralPath $originalDir) -or -not (Test-Path -LiteralPath $forkDir)) {
        throw 'Compare needs both original and fork folders in the work dir'
    }
    $harness = Join-Path $RepoRoot 'tools\measurement_harness\harness.py'
    $py = @($Python.Split(' ', [StringSplitOptions]::RemoveEmptyEntries))
    if ($py.Length -lt 1) { throw 'Python launcher is empty' }
    $arguments = @()
    if ($py.Length -gt 1) { $arguments = @($py[1..($py.Length - 1)]) }
    $arguments += @(
        $harness, 'compare-hosts',
        '--work-dir', $WorkFull,
        '--original', $originalDir,
        '--fork', $forkDir,
        '--display-width', "$DisplayWidth",
        '--display-height', "$DisplayHeight",
        '--display-hz', "$DisplayHz"
    )
    if ($ForkLatency) { $arguments += @('--fork-latency', $ForkLatency) }
    & $py[0] @arguments
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
}
