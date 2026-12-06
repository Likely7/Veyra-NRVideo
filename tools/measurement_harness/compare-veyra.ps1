# SPDX-License-Identifier: GPL-3.0-only
# One command for "original Veyra vs this fork" on this PC.
#
# The same comparison is built into the app: Settings > Compare with original.
# This script is the command-line route. It runs collect-compare.ps1 twice
# (original, then fork) on the same session folder and then writes the full
# harness report, host-compare.md, and opens it.
#
#   powershell -NoProfile -ExecutionPolicy Bypass -File tools\measurement_harness\compare-veyra.ps1 `
#     -OriginalExe 'C:\Program Files\Veyra\veyra_qml_ui.exe' -ForkExe 'D:\VeyraFork\veyra_qml_ui.exe'
#
# Defaults: 60 s per side, results in Documents\Veyra Compare\<date>_<time>,
# PresentMon from PATH (optional), py -3 for the report. Before each side the
# script opens that Veyra (unless -NoLaunch) and waits for Enter, so the input,
# picture settings and window can be set up the same way on both. It never
# closes Veyra and does not change driver, clock, power or capture settings.

[CmdletBinding()]
param(
    [Parameter(Mandatory = $true)]
    [string] $OriginalExe,

    [Parameter(Mandatory = $true)]
    [string] $ForkExe,

    [int] $Seconds = 60,
    [string] $WorkDir = '',
    [string] $PresentMon = '',
    [int] $StartDelay = 5,
    [switch] $NoLaunch,
    [switch] $NoOpen,
    [string] $Python = 'py -3'
)

Set-StrictMode -Version 2.0
$ErrorActionPreference = 'Stop'

$collector = Join-Path $PSScriptRoot 'collect-compare.ps1'
if (-not (Test-Path -LiteralPath $collector)) { throw "collect-compare.ps1 was not found next to this script" }
foreach ($exe in @($OriginalExe, $ForkExe)) {
    if (-not (Test-Path -LiteralPath $exe -PathType Leaf)) { throw "exe was not found: $exe" }
}
if ([IO.Path]::GetFullPath($OriginalExe) -ieq [IO.Path]::GetFullPath($ForkExe)) {
    throw 'OriginalExe and ForkExe are the same file. Point them at two different installs.'
}
if ($Seconds -lt 5 -or $Seconds -gt 1800) { throw 'Seconds must be from 5 to 1800' }
if ($StartDelay -lt 0 -or $StartDelay -gt 60) { throw 'StartDelay must be from 0 to 60' }
if (-not $WorkDir) {
    $documents = [Environment]::GetFolderPath('MyDocuments')
    if (-not $documents) { throw 'No Documents folder; pass -WorkDir' }
    $WorkDir = Join-Path (Join-Path $documents 'Veyra Compare') (Get-Date -Format 'yyyy-MM-dd_HH-mm-ss')
}

function Invoke-Side([string] $App, [string] $Exe, [bool] $RunCompare) {
    $label = if ($App -eq 'original') { 'ORIGINAL Veyra' } else { 'this FORK' }
    Write-Host ''
    Write-Host "=== $label ($Exe)" -ForegroundColor Cyan
    $name = [IO.Path]::GetFileNameWithoutExtension($Exe)
    $running = @(Get-CimInstance Win32_Process -Filter "Name = '$name.exe'" |
        Where-Object { $_.ExecutablePath -and ([IO.Path]::GetFullPath($_.ExecutablePath) -ieq [IO.Path]::GetFullPath($Exe)) })
    if (-not $NoLaunch -and $running.Count -eq 0) {
        Start-Process -FilePath $Exe -WorkingDirectory (Split-Path -Parent $Exe) | Out-Null
        Write-Host 'Opened it. It is not closed by this script.'
    }
    Write-Host 'Open the same input with the same picture settings and let the picture run.'
    Write-Host 'Only one app can open the capture card: stop the capture in the other Veyra first.'
    $null = Read-Host "Press Enter to measure $label for $Seconds s ($StartDelay s to bring its window to the front)"
    if ($StartDelay -gt 0) { Start-Sleep -Seconds $StartDelay }
    $arguments = @{
        App = $App; ExePath = $Exe; WorkDir = $WorkDir; Seconds = $Seconds; Python = $Python
    }
    if ($PresentMon) { $arguments.PresentMon = $PresentMon }
    if ($RunCompare) { $arguments.Compare = $true }
    & $collector @arguments
}

Invoke-Side 'original' $OriginalExe $false
Write-Host ''
Write-Host 'Close the original Veyra now: GPU numbers are for the whole graphics card.' -ForegroundColor Yellow
$null = Read-Host 'Press Enter when it is closed'
Invoke-Side 'fork' $ForkExe $true

$report = Join-Path $WorkDir 'host-compare.md'
Write-Host ''
Write-Host "Report: $report" -ForegroundColor Green
if (-not $NoOpen -and (Test-Path -LiteralPath $report)) { Invoke-Item -LiteralPath $report }
