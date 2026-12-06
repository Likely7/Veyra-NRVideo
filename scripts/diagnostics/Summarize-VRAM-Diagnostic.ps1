param([Parameter(Mandatory)][string]$EvidenceDirectory)
$ErrorActionPreference='Stop'
Import-Module (Join-Path $PSHOME 'Modules/Microsoft.PowerShell.Utility/Microsoft.PowerShell.Utility.psd1') -Force
$encoding=New-Object System.Text.UTF8Encoding($false)
$root=[IO.Path]::GetFullPath($EvidenceDirectory)
$summary=@{units='MiB = 1048576 bytes';allocationOwner='unconfirmed';notes=@(
    'DXGI and WDDM are separate process accounting sources. They do not equal physical board residency.',
    'Tracked resources cover selected graph/NR textures and graph uploads only; not Qt/decoder/SDK internal allocations.',
    'User markers annotate phases; use engine logs to verify actual changes. Whole-session endpoints mix stages and are not a steady-state leak rate.')}
$lines=New-Object 'System.Collections.Generic.List[string]'
$lines.Add('Veyra memory diagnostic summary (the root cause has not been confirmed, and driver leakage cannot be determined solely based on this)')
function Add-Range($Rows,$TimeColumn,$ValueColumn,$Label){
    if($Rows.Count -lt 2){$lines.Add($Label+': Insufficient valid samples');return $null}
    $first=$Rows[0];$last=$Rows[-1];$seconds=([double]$last.$TimeColumn-[double]$first.$TimeColumn)/1000
    if($seconds -le 0){$lines.Add($Label+': Insufficient time span');return $null}
    $begin=[double]$first.$ValueColumn/1MB;$end=[double]$last.$ValueColumn/1MB
    $peak=($Rows | ForEach-Object {[double]$_.$ValueColumn/1MB} | Measure-Object -Maximum).Maximum
    $result=@{samples=$Rows.Count;seconds=$seconds;firstMiB=$begin;lastMiB=$end;peakMiB=$peak;netMiB=$end-$begin;endpointMiBPerMinute=($end-$begin)*60/$seconds}
    $lines.Add(('{0}: {1:N1} → {2:N1} MiB, peak {3:N1}, net change {4:N1}; {5:N1} seconds / {6} samples' -f $Label,$begin,$end,$peak,($end-$begin),$seconds,$Rows.Count))
    return $result
}
$dxgiFile=Join-Path $root 'dxgi-memory.csv'
if(Test-Path -LiteralPath $dxgiFile){
    $rows=@(Import-Csv -LiteralPath $dxgiFile)
    $summary.dxgi=@()
    foreach($group in @($rows | Group-Object luid,generation,segment)){
        $valid=@($group.Group | Where-Object {$_.queryHr -eq '0' -and $_.usageBytes -ne ''})
        $range=Add-Range $valid 'tickMs' 'usageBytes' ('DXGI '+$group.Name)
        $summary.dxgi+=@{identity=$group.Name;failedSamples=@($group.Group | Where-Object {$_.queryHr -ne '0'}).Count;range=$range}
    }
    if($rows.Count){
        $last=$rows[-1];$summary.trackedAtLastSample=@{created=$last.trackedCreated;destroyed=$last.trackedDestroyed;live=$last.trackedLive;bytesEstimate=$last.trackedBytesEstimate;attachFailures=$last.attachFailures;unknownSizes=$last.unknownSizes}
        $lines.Add(('Last overwritten resource: created {0}, destroyed {1}, alive {2}, estimated allocated size {3:N1} MiB (not total video memory)' -f $last.trackedCreated,$last.trackedDestroyed,$last.trackedLive,([double]$last.trackedBytesEstimate/1MB)))
    }
}else{$lines.Add('DXGI: No file; either no video has been opened or device creation failed.')}
$processFile=Join-Path $root 'process-memory.jsonl'
if(Test-Path -LiteralPath $processFile){
    $samples=@(Get-Content -LiteralPath $processFile -Encoding UTF8 | ForEach-Object {$_ | ConvertFrom-Json} | Where-Object {$_.type -eq 'sample'})
    $wddm=@($samples | Where-Object {$_.gpuAvailable} | ForEach-Object {
        [pscustomobject]@{elapsedMs=$_.elapsedMs;dedicated=($_.gpu | Measure-Object DedicatedUsage -Sum).Sum;shared=($_.gpu | Measure-Object SharedUsage -Sum).Sum;phase=$_.phase}
    })
    $summary.wddmDedicated=Add-Range $wddm 'elapsedMs' 'dedicated' 'WDDM Dedicated (total of all instances)'
    $summary.wddmShared=Add-Range $wddm 'elapsedMs' 'shared' 'WDDM Shared (all instances combined)'
    $summary.gpuUnavailableSamples=@($samples | Where-Object {-not $_.gpuAvailable}).Count
    $summary.markedPhases=@()
    # Each contiguous phase is kept separate; repeated phase names are never merged.
    $phaseRows=@();$phaseName=$null;$ordinal=0
    foreach($row in $wddm+@([pscustomobject]@{phase='__end__'})){
        if($row.phase -ne $phaseName -and $phaseRows.Count){
            $ordinal++;$range=Add-Range $phaseRows 'elapsedMs' 'dedicated' ('mark segment '+$ordinal+' '+$phaseName)
            $summary.markedPhases+=@{ordinal=$ordinal;phase=$phaseName;wddmDedicated=$range};$phaseRows=@()
        }
        $phaseName=$row.phase;if($row.phase -ne '__end__'){$phaseRows+=,$row}
    }
}
$lines.Add('When continuous growth occurs: keep the same PID, record recycling after turning off NR / stopping playback; no need to wait until the video memory is exhausted.')
$lines.Add('Just return the evidence ZIP; the raw JSONL/CSV and engine logs are more important than the summary.')
[IO.File]::WriteAllText((Join-Path $root 'summary.txt'),($lines -join [Environment]::NewLine),$encoding)
[IO.File]::WriteAllText((Join-Path $root 'summary.json'),($summary | ConvertTo-Json -Depth 14),$encoding)
