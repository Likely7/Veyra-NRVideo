<#
.SYNOPSIS
    Copy your settings and saved presets from an official (installed) Veyra
    into this fork's portable folder, so both behave the same.

.DESCRIPTION
    Veyra keeps everything you set in one profile folder:

        <Veyra folder>\runtime_local\user-data-2.0.0\

    This script copies these files from the original's profile folder into the
    fork's profile folder (<fork>\runtime_local\user-data-2.0.0):

        presets.v1*              your saved presets (and their format sidecars)
        qml-preferences.v1.json  app settings (capture source, display, window...)
        chain-session.v1*        the effect chain and options currently applied
        capture-preferences.v1*  capture card, resolution, frame rate, format
        color-looks.v1*, last-applied.v1*, ui-session.v1*, ui-preferences.v1*,
        user-presets.v1*, nr-presets.v1*  (older stores, copied when present)

    and the original's runtime_local\luts folder (colour LUT files) when the
    fork does not have those files yet.

    Safety:
      * The original is only read, never changed or deleted.
      * Every fork file that would be replaced is first copied to
        <fork parent>\settings-backup\<date-time>\ (outside the portable folder,
        so a rebuild does not remove it).
      * It refuses to run while any Veyra is open (a running Veyra rewrites its
        settings when it closes and would undo the import).
      * Settings the fork does not support (audio, recording, other frame
        generation backends...) are tolerated: the fork switches unavailable
        effects off when it loads them.

    Does nothing at runtime: this is a one-off file copy.

.PARAMETER OriginalVeyraDir
    Folder of the official Veyra install (the one with veyra_qml_ui.exe, or its
    parent). Default: the installer's folder under %LOCALAPPDATA%\Programs.

.PARAMETER OriginalDataDir
    Point straight at the original's user-data-2.0.0 folder (skips the search).

.PARAMETER ForkDir
    The fork's portable folder. Default: out\Veyra-portable in this repo.

.PARAMETER PresetsOnly
    Copy only the saved presets (presets.v1*, colour looks), not app settings,
    the current chain or the capture source.

.PARAMETER DryRun
    Show what would be copied and change nothing.
#>
[CmdletBinding()]
param(
    [string]$OriginalVeyraDir,
    [string]$OriginalDataDir,
    [string]$ForkDir,
    [switch]$PresetsOnly,
    [switch]$DryRun
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

$RepoRoot = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'))
if (-not $ForkDir) { $ForkDir = Join-Path (Join-Path $RepoRoot 'out') 'Veyra-portable' }
$DataName = 'user-data-2.0.0'   # the name the fork's main.cpp hard-codes

function Say([string]$Text, [ConsoleColor]$Color = 'Gray') { Write-Host $Text -ForegroundColor $Color }

# ---- Veyra must be closed ---------------------------------------------------
$running = @(Get-Process -Name 'veyra_qml_ui' -ErrorAction SilentlyContinue)
if ($running.Count -gt 0) {
    throw 'Veyra is running. Close the original Veyra and the fork (also check the system tray and Task Manager), then run this again.'
}

# ---- Fork side --------------------------------------------------------------
if (-not (Test-Path -LiteralPath (Join-Path $ForkDir 'veyra_qml_ui.exe'))) {
    throw "The fork is not built at '$ForkDir' (no veyra_qml_ui.exe there). Build it first with .\Build-Veyra.cmd, or pass -ForkDir."
}
$ForkDir = (Resolve-Path -LiteralPath $ForkDir).Path
$destDir = Join-Path (Join-Path $ForkDir 'runtime_local') $DataName

# ---- Original side ----------------------------------------------------------
$keyFiles = @('qml-preferences.v1.json', 'presets.v1*', 'chain-session.v1*')
function Test-DataDir([string]$Dir) {
    foreach ($k in $keyFiles) { if (Get-ChildItem -LiteralPath $Dir -Filter $k -File -ErrorAction SilentlyContinue) { return $true } }
    return $false
}

$srcDir = $null
if ($OriginalDataDir) {
    if (-not (Test-Path -LiteralPath $OriginalDataDir -PathType Container)) { throw "OriginalDataDir '$OriginalDataDir' does not exist." }
    $srcDir = (Resolve-Path -LiteralPath $OriginalDataDir).Path
} else {
    if (-not $OriginalVeyraDir) {
        $guesses = @()
        if ($env:LOCALAPPDATA) { $guesses += (Join-Path $env:LOCALAPPDATA 'Programs\Veyra (NVIDIA)'); $guesses += @(Get-ChildItem -LiteralPath (Join-Path $env:LOCALAPPDATA 'Programs') -Directory -Filter 'Veyra*' -ErrorAction SilentlyContinue | ForEach-Object FullName) }
        if ($env:ProgramFiles) { $guesses += @(Get-ChildItem -LiteralPath $env:ProgramFiles -Directory -Filter 'Veyra*' -ErrorAction SilentlyContinue | ForEach-Object FullName) }
        $OriginalVeyraDir = $guesses | Where-Object { $_ -and (Test-Path -LiteralPath $_ -PathType Container) } | Select-Object -First 1
        if (-not $OriginalVeyraDir) { throw "Could not find the original Veyra. Run again with -OriginalVeyraDir 'C:\path\to\Veyra'." }
        Say "Original Veyra folder (auto-detected): $OriginalVeyraDir"
    }
    $orig = $OriginalVeyraDir
    if (Test-Path -LiteralPath $orig -PathType Leaf) { $orig = Split-Path -Parent $orig }
    if (-not (Test-Path -LiteralPath $orig -PathType Container)) { throw "OriginalVeyraDir '$OriginalVeyraDir' does not exist." }
    $orig = (Resolve-Path -LiteralPath $orig).Path

    # Installed layouts keep runtime_local beside the version folder, so look in
    # the folder, its parents and a few levels below.
    $roots = @($orig)
    $p = Split-Path -Parent $orig; if ($p) { $roots += $p; $pp = Split-Path -Parent $p; if ($pp -and $pp.Length -gt 3) { $roots += $pp } }
    $found = New-Object System.Collections.Generic.List[object]
    foreach ($r in $roots) {
        foreach ($d in @(Get-ChildItem -LiteralPath (Join-Path $r 'runtime_local') -Directory -Filter 'user-data-*' -ErrorAction SilentlyContinue)) { $found.Add($d) }
    }
    foreach ($d in @(Get-ChildItem -LiteralPath $orig -Directory -Recurse -Depth 4 -Filter 'user-data-*' -ErrorAction SilentlyContinue)) { $found.Add($d) }
    $cands = @($found | Sort-Object FullName -Unique | Where-Object { Test-DataDir $_.FullName })
    if ($cands.Count -eq 0) {
        throw "No Veyra settings found under '$orig' (looked for runtime_local\user-data-*). Start the original Veyra once, change a setting, close it, and try again - or pass -OriginalDataDir."
    }
    # Prefer the 2.0.0 profile, then the most recently used one.
    $srcDir = ($cands | Sort-Object @{ Expression = { if ($_.Name -eq $DataName) { 0 } else { 1 } } }, @{ Expression = { $_.LastWriteTime }; Descending = $true } | Select-Object -First 1).FullName
    if ($cands.Count -gt 1) { Say "Several profile folders found; using $srcDir (others: $((($cands | ForEach-Object FullName) | Where-Object { $_ -ne $srcDir }) -join '; '))" Yellow }
}
if ((Split-Path -Leaf $srcDir) -ne $DataName) {
    Say "Note: the original's profile folder is named '$(Split-Path -Leaf $srcDir)', not '$DataName'. It may come from a newer Veyra; anything the fork cannot read is ignored and left on disk." Yellow
}
if ([IO.Path]::GetFullPath($srcDir).TrimEnd('\', '/') -ieq [IO.Path]::GetFullPath($destDir).TrimEnd('\', '/')) { throw 'The original and the fork use the same settings folder; nothing to copy.' }

# ---- What to copy -----------------------------------------------------------
$patterns = @('presets.v1*', 'color-looks.v1*', 'user-presets.v1*', 'nr-presets.v1*')
if (-not $PresetsOnly) {
    $patterns += @('qml-preferences.v1.json', 'chain-session.v1*', 'capture-preferences.v1*', 'last-applied.v1*', 'ui-session.v1*', 'ui-preferences.v1*')
}
$files = @()
foreach ($pat in $patterns) {
    $files += @(Get-ChildItem -LiteralPath $srcDir -Filter $pat -File -ErrorAction SilentlyContinue |
        Where-Object { $_.Extension -notin '.migrating', '.tmp', '.lock', '.importing' })
}
$files = @($files | Sort-Object FullName -Unique)
if ($files.Count -eq 0) { throw "Nothing to copy from '$srcDir'." }

$origRuntimeLocal = Split-Path -Parent $srcDir
$lutSrc = Join-Path $origRuntimeLocal 'luts'
$lutDst = Join-Path (Join-Path $ForkDir 'runtime_local') 'luts'

Say ''
Say "From : $srcDir"
Say "To   : $destDir"
Say "Mode : $(if ($PresetsOnly) { 'saved presets only' } else { 'presets + app settings + current chain + capture source' })$(if ($DryRun) { '  (DRY RUN - nothing is changed)' })"
foreach ($f in $files) { Say ("  {0,-34} {1,8:N0} bytes" -f $f.Name, $f.Length) }
if (Test-Path -LiteralPath $lutSrc -PathType Container) { Say '  luts\ (colour LUT files; only missing ones are added)' }
if ($DryRun) { Say ''; Say 'Dry run finished. Run again without -DryRun to copy.' Green; return }

# ---- Back up, then copy -----------------------------------------------------
$stamp = Get-Date -Format 'yyyyMMdd-HHmmss'
$backupDir = Join-Path (Join-Path (Split-Path -Parent $ForkDir) 'settings-backup') $stamp
New-Item -ItemType Directory -Force -Path $destDir | Out-Null
$backedUp = 0
foreach ($f in $files) {
    $target = Join-Path $destDir $f.Name
    if (Test-Path -LiteralPath $target -PathType Leaf) {
        New-Item -ItemType Directory -Force -Path $backupDir | Out-Null
        Copy-Item -LiteralPath $target -Destination (Join-Path $backupDir $f.Name) -Force
        $backedUp++
    }
}
# A leftover sidecar from an older fork library would take priority over the
# imported presets.v1 file when Veyra loads (it picks the newest-format sidecar),
# so any presets.v1* the fork has that the original lacks are set aside, not deleted.
if ($files | Where-Object { $_.Name -like 'presets.v1*' }) {
    $keep = @($files | Where-Object { $_.Name -like 'presets.v1*' } | ForEach-Object Name)
    foreach ($stale in @(Get-ChildItem -LiteralPath $destDir -Filter 'presets.v1*' -File -ErrorAction SilentlyContinue | Where-Object { $keep -notcontains $_.Name })) {
        New-Item -ItemType Directory -Force -Path $backupDir | Out-Null
        Move-Item -LiteralPath $stale.FullName -Destination (Join-Path $backupDir $stale.Name) -Force
        $backedUp++
    }
}
foreach ($f in $files) {
    $target = Join-Path $destDir $f.Name
    $tmp = "$target.importing"
    Copy-Item -LiteralPath $f.FullName -Destination $tmp -Force
    Move-Item -LiteralPath $tmp -Destination $target -Force
}
$lutsAdded = 0
if (Test-Path -LiteralPath $lutSrc -PathType Container) {
    New-Item -ItemType Directory -Force -Path $lutDst | Out-Null
    foreach ($l in @(Get-ChildItem -LiteralPath $lutSrc -File -Recurse -ErrorAction SilentlyContinue)) {
        $rel = $l.FullName.Substring($lutSrc.Length).TrimStart('\', '/')
        $t = Join-Path $lutDst $rel
        if (-not (Test-Path -LiteralPath $t)) {
            New-Item -ItemType Directory -Force -Path (Split-Path -Parent $t) | Out-Null
            Copy-Item -LiteralPath $l.FullName -Destination $t; $lutsAdded++
        }
    }
}

Say ''
Say "Copied $($files.Count) settings file(s)$(if ($lutsAdded) { " and $lutsAdded colour LUT file(s)" })." Green
if ($backedUp -gt 0) { Say "The fork's previous files ($backedUp) were saved to: $backupDir" Green }
Say 'Start veyra_qml_ui.exe from the fork folder; your presets and settings should match the original.' Green
