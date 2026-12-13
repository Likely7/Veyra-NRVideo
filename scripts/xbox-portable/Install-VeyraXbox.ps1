[CmdletBinding()]
param(
    # New folder for the installation. Default: %LOCALAPPDATA%\Programs\Veyra Xbox NVIDIA <version>.
    [string]$Destination,
    # A local copy of the official NVIDIA portable ZIP named in base.json (skips the download).
    [string]$UpstreamZip,
    # Root of an earlier Veyra portable folder. Its presets, settings and LUTs are copied into the new one.
    [string]$CopySettingsFrom,
    [switch]$Launch
)

$ErrorActionPreference = 'Stop'
# The patch version comes from payload.json and the official base package from base.json,
# both written by Build-Package.ps1, so this script never needs a version edit.
$manifest = Get-Content -LiteralPath (Join-Path $PSScriptRoot 'payload.json') -Raw | ConvertFrom-Json
$baseInfo = Get-Content -LiteralPath (Join-Path $PSScriptRoot 'base.json') -Raw | ConvertFrom-Json
$version = [string]$manifest.version
$base = [string]$baseInfo.version
if ($version -notmatch '^\d+\.\d+\.\d+$' -or $base -notmatch '^\d+\.\d+\.\d+$') { throw 'payload.json or base.json has no valid version.' }
if ($baseInfo.sha256 -notmatch '^[0-9A-Fa-f]{64}$') { throw 'base.json has no valid SHA-256.' }
if ($manifest.base -and $manifest.base -ne $base) { throw "The payload was built for official $($manifest.base), base.json names $base." }
if (!$Destination) { $Destination = Join-Path $env:LOCALAPPDATA "Programs/Veyra Xbox NVIDIA $version" }
$destinationPath = [IO.Path]::GetFullPath($Destination)
$parent = [IO.Path]::GetDirectoryName($destinationPath)
if (!$parent -or (Test-Path -LiteralPath $destinationPath)) {
    throw 'Choose a new directory for the side-by-side installation.'
}
$oldProfile = $null
if ($CopySettingsFrom) {
    $oldProfile = Join-Path ([IO.Path]::GetFullPath($CopySettingsFrom)) 'runtime_local'
    if (!(Test-Path -LiteralPath (Join-Path $oldProfile 'user-data-2.0.0') -PathType Container)) {
        throw 'CopySettingsFrom has no runtime_local/user-data-2.0.0 folder.'
    }
}
$null = New-Item -ItemType Directory -Force -Path $parent
$parent = (Resolve-Path -LiteralPath $parent).Path
$destinationPath = Join-Path $parent ([IO.Path]::GetFileName($destinationPath))
$stage = Join-Path $parent ('.veyra-xbox-setup-' + [Guid]::NewGuid().ToString('N'))
# Windows' own tools: a GNU tar earlier on PATH reads "C:" as a remote host.
$curl = Join-Path $env:SystemRoot 'System32/curl.exe'
$tar = Join-Path $env:SystemRoot 'System32/tar.exe'
$payload = Join-Path $PSScriptRoot 'payload'

function Assert-Hash([string]$Path, [string]$Expected) {
    if ((Get-FileHash -LiteralPath $Path -Algorithm SHA256).Hash -ne $Expected.ToUpperInvariant()) {
        throw "SHA-256 mismatch: $([IO.Path]::GetFileName($Path))"
    }
}

function Get-VerifiedAsset([string]$Path, [string]$Url, [string]$Filename, [string]$Hash) {
    if (!$Path) {
        $Path = Join-Path $stage $Filename
        Write-Host "Downloading $Filename"
        & $curl --fail --location --retry 2 --output $Path -- $Url
        if ($LASTEXITCODE -ne 0) { throw "Download failed: $Filename" }
    }
    $Path = (Resolve-Path -LiteralPath $Path).Path
    Assert-Hash $Path $Hash
    return $Path
}

# Only the player, QML/JS files of the player's own module and example presets may be written.
$allowed = '^(app/(veyra_qml_ui\.exe|qml/Veyra/[A-Za-z0-9_-]+\.(qml|js))|presets/[A-Za-z0-9 ._-]+\.vpreset)$'
if (!$manifest.files -or !(@($manifest.files.path) -contains 'app/veyra_qml_ui.exe')) { throw 'The payload has no player.' }
foreach ($entry in $manifest.files) {
    if ($entry.path -notmatch $allowed) { throw "Unexpected payload path: $($entry.path)" }
    Assert-Hash (Join-Path $payload $entry.path) $entry.sha256
}

try {
    $null = New-Item -ItemType Directory -Path $stage
    if ($baseInfo.url -notlike 'https://github.com/Likely7/Veyra-NRVideo/releases/download/*') { throw 'base.json must point at an official Veyra release.' }
    $donor = Get-VerifiedAsset $UpstreamZip $baseInfo.url $baseInfo.zip $baseInfo.sha256
    Write-Host "Extracting the verified official Veyra $base NVIDIA package"
    & $tar -xf $donor -C $stage
    if ($LASTEXITCODE -ne 0) { throw 'Upstream package extraction failed.' }
    $app = Join-Path $stage "Veyra-$base-NVIDIA-win64-portable"
    # Layout v2 (official 2.2.4+): the player lives in app\ and the launcher runs it
    # whenever app\package-manifest.json is present, so the patch goes into app\ itself.
    $stableRoot = Join-Path $app 'app'
    if (!(Test-Path -LiteralPath (Join-Path $stableRoot 'package-manifest.json'))) {
        throw 'Unexpected upstream package layout (no app/package-manifest.json).'
    }
    foreach ($entry in $manifest.files) {
        $target = Join-Path $app $entry.path
        $null = New-Item -ItemType Directory -Force -Path ([IO.Path]::GetDirectoryName($target))
        Copy-Item -LiteralPath (Join-Path $payload $entry.path) -Destination $target -Force
        Assert-Hash $target $entry.sha256
    }
    # Keep the package manifest truthful for the patched files: the launcher's cleanup
    # requires the manifest version and the exact player size to match the copy on disk.
    $manifestPath = Join-Path $stableRoot 'package-manifest.json'
    $pkg = Get-Content -LiteralPath $manifestPath -Raw | ConvertFrom-Json
    $pkg.version = $version
    $pkg.candidate = $version
    foreach ($entry in $manifest.files) {
        if ($entry.path -notlike 'app/*') { continue }
        $rel = $entry.path.Substring(4)
        $hit = @($pkg.files | Where-Object { $_.path -eq $rel })
        if ($hit.Count -ne 1) { throw "Package manifest has no single entry for $rel." }
        $hit[0].size = (Get-Item -LiteralPath (Join-Path $stableRoot $rel)).Length
        $hit[0].sha256 = $entry.sha256.ToLowerInvariant()
    }
    $pkg | ConvertTo-Json -Depth 10 | Set-Content -LiteralPath $manifestPath -Encoding utf8
    [IO.File]::WriteAllText((Join-Path $app 'current-version.txt'), "$version`n`n", [Text.Encoding]::ASCII)
    Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'payload.json') -Destination (Join-Path $app 'LOCAL-BUILD.json')
    Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'README.md') -Destination (Join-Path $app 'Xbox-NVIDIA-Guide.md')
    if ($oldProfile) {
        # The profile is shared by every version in a portable folder, so the earlier one carries over as is.
        $newProfile = Join-Path $app 'runtime_local'
        $null = New-Item -ItemType Directory -Force -Path $newProfile
        foreach ($folder in 'user-data-2.0.0', 'luts') {
            $from = Join-Path $oldProfile $folder
            if (Test-Path -LiteralPath $from -PathType Container) {
                Copy-Item -LiteralPath $from -Destination $newProfile -Recurse
            }
        }
        Write-Host 'Copied presets, settings and LUTs from the earlier installation'
    }
    if (Test-Path -LiteralPath $destinationPath) { throw 'The destination appeared during setup.' }
    Move-Item -LiteralPath $app -Destination $destinationPath
    Write-Host "Installed Veyra $version (official $base base). Launch $destinationPath\Veyra.exe"
    Write-Host "Example presets are in $destinationPath\presets (Presets > Import)."
} finally {
    if (Test-Path -LiteralPath $stage) {
        $resolvedStage = (Resolve-Path -LiteralPath $stage).Path
        $isLink = (Get-Item -LiteralPath $resolvedStage -Force).Attributes -band [IO.FileAttributes]::ReparsePoint
        if (!$isLink -and $resolvedStage -eq $stage -and [IO.Path]::GetDirectoryName($resolvedStage) -eq $parent) {
            Remove-Item -LiteralPath $resolvedStage -Recurse -Force
        }
    }
}

if ($Launch) {
    Start-Process -FilePath (Join-Path $destinationPath 'Veyra.exe') -WorkingDirectory $destinationPath
}
