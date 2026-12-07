# Shared by build-veyra-easy.ps1: pick the official Veyra `runtime` (or
# `runtime_local`) folder when an install has more than one version.
# Does nothing at runtime: this is only used while copying files into the
# portable build.

Set-StrictMode -Version Latest

# versions\<major.minor[.build[.revision]]>-<hash>  (or the same with /)
function Get-VeyraVersionFromPath([string]$Path) {
    if (-not $Path) { return $null }
    if ($Path -match '(?i)[\\/]versions[\\/](\d+(?:\.\d+){1,3})(?=[-\\/]|$)') {
        try { return [version]$Matches[1] } catch { return $null }
    }
    return $null
}

# Highest versions\<semver>, then newest LastWriteTime, then shortest path.
function Select-PreferredRuntimeDir {
    param(
        [Parameter(Mandatory)]
        $Candidates
    )
    $list = @($Candidates | Where-Object { $_ })
    if ($list.Count -eq 0) { return $null }
    $ranked = @(
        $list | Sort-Object `
            @{ Expression = {
                $v = Get-VeyraVersionFromPath $_.FullName
                if ($null -ne $v) { $v } else { [version]'0.0.0' }
            }; Descending = $true },
            @{ Expression = { $_.LastWriteTime }; Descending = $true },
            @{ Expression = { $_.FullName.Length } }
    )
    return $ranked[0]
}

# Search the install folder the same way build-veyra-easy.ps1 does: direct
# hits in $SearchRoots, then Get-ChildItem -Recurse -Depth 2 under $Orig.
# For runtime_local, prefer a folder that is not under versions\ (the shared
# install-root copy) so GPU files and settings stay at the layout Veyra uses.
function Find-OriginalRuntimeDir {
    param(
        [Parameter(Mandatory)][string]$Orig,
        [Parameter(Mandatory)][string]$Name,
        [string[]]$SearchRoots
    )
    if (-not $SearchRoots -or $SearchRoots.Count -eq 0) { $SearchRoots = @($Orig) }
    $found = New-Object System.Collections.Generic.List[System.IO.DirectoryInfo]
    foreach ($r in $SearchRoots) {
        if (-not $r) { continue }
        $direct = Join-Path $r $Name
        if (Test-Path -LiteralPath $direct -PathType Container) {
            $found.Add((Get-Item -LiteralPath $direct))
        }
    }
    if (Test-Path -LiteralPath $Orig -PathType Container) {
        foreach ($d in @(Get-ChildItem -LiteralPath $Orig -Directory -Recurse -Depth 2 -Filter $Name -ErrorAction SilentlyContinue)) {
            $found.Add($d)
        }
    }
    $cands = @($found | Group-Object { $_.FullName } | ForEach-Object { $_.Group[0] })
    if ($cands.Count -eq 0) { return $null }
    if ($Name -ne 'runtime') {
        $unversioned = @($cands | Where-Object { $null -eq (Get-VeyraVersionFromPath $_.FullName) } | Sort-Object { $_.FullName.Length })
        if ($unversioned.Count -gt 0) { return $unversioned[0].FullName }
    }
    return (Select-PreferredRuntimeDir -Candidates $cands).FullName
}
