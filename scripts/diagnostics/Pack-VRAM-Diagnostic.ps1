param([string]$EvidenceDirectory='')
$ErrorActionPreference='Stop'
foreach($module in @('Microsoft.PowerShell.Utility','Microsoft.PowerShell.Management','Microsoft.PowerShell.Archive')) {
    Import-Module (Join-Path $PSHOME ('Modules/'+$module+'/'+$module+'.psd1')) -Force
}
if(@(Get-Process -Name 'veyra-vram-diagnostic' -ErrorAction SilentlyContinue).Count){throw 'Please exit the memory diagnostic player normally before packaging existing records.'}
if(-not $EvidenceDirectory){
    $latest=Get-ChildItem -LiteralPath (Join-Path $PSScriptRoot 'logs') -Directory -Filter 'vram-diagnostic-*' |
        Sort-Object CreationTimeUtc -Descending | Select-Object -First 1
    if(-not $latest){throw 'Diagnostic logging directory not found.'}
    $EvidenceDirectory=$latest.FullName
}
$root=[IO.Path]::GetFullPath($EvidenceDirectory)
if(-not(Test-Path -LiteralPath (Join-Path $root 'machine.json') -PathType Leaf)){throw 'This directory is not a diagnostic logging directory.'}
& (Join-Path $PSScriptRoot 'Summarize-VRAM-Diagnostic.ps1') -EvidenceDirectory $root
$allow=@('machine.json','process-memory.jsonl','modules.jsonl','markers.jsonl','dxgi-memory.csv','resource-events.csv','tracked-live-resources.csv','windows.csv','engine.log','console.log','stderr.log','receipt.json','summary.txt','summary.json','summary-failed.txt')
$files=@($allow | ForEach-Object {Join-Path $root $_} | Where-Object {Test-Path -LiteralPath $_ -PathType Leaf})
$zip=$root+'-repacked-'+(Get-Date -Format 'yyyyMMdd-HHmmss-fff')+'.zip'
Compress-Archive -LiteralPath $files -DestinationPath $zip -CompressionLevel Optimal
Write-Host ('Just send back this file:'+$zip)
