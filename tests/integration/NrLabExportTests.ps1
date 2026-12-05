param(
    [Parameter(Mandatory=$true)][string]$BuildDirectory,
    [Parameter(Mandatory=$true)][string]$ReferenceVersionDirectory,
    [Parameter(Mandatory=$true)][string]$OutputDirectory
)
$ErrorActionPreference = 'Stop'

$build = (Resolve-Path -LiteralPath $BuildDirectory).Path
$reference = (Resolve-Path -LiteralPath $ReferenceVersionDirectory).Path
$output = [IO.Path]::GetFullPath($OutputDirectory)
$cases = @(
    @{ name='stock-1'; mode='nr-lab-stock' },
    @{ name='stock-2'; mode='nr-lab-stock' },
    @{ name='weights'; mode='nr-lab-weights' },
    @{ name='graded'; mode='nr-lab-graded' },
    @{ name='grade-before'; mode='nr-lab-grade-before' })
foreach ($case in $cases) {
    if (Test-Path -LiteralPath (Join-Path $output "$($case.name).mp4")) {
        throw "Choose a new output directory. An export already exists for $($case.name)."
    }
}

$stage = Join-Path $output 'stage'
$stageExperimental = Join-Path $stage 'runtime/experimental'
$stageNr = Join-Path $stageExperimental 'nr-ampere'
$stageConfig = Join-Path $stage 'runtime/config'
$stageShaders = Join-Path $stage 'shaders'
$stageRuntimeLocal = Join-Path $stage 'runtime_local'
$stageTemp = Join-Path $output 'tmp'
New-Item -ItemType Directory -Force -Path $stageNr,$stageConfig,$stageShaders,$stageRuntimeLocal,$stageTemp | Out-Null
$env:TEMP = $stageTemp
$env:TMP = $stageTemp

$executable = Join-Path $stage 'veyra_export_workflow_tests.exe'
Copy-Item -LiteralPath (Join-Path $build 'veyra_export_workflow_tests.exe') -Destination $executable
Get-ChildItem -LiteralPath (Join-Path $build 'shaders') -File | Copy-Item -Destination $stageShaders
Get-ChildItem -LiteralPath $reference -Filter '*.dll' -File |
    Where-Object { $_.Name -match '^(avcodec-|avfilter-|avformat-|avutil-|dav1d\.dll$|dolby_vision\.dll$|swresample-|swscale-|D3Dcompiler_47\.dll$|msvcp140\.dll$|vcruntime140)' } |
    Copy-Item -Destination $stage
$referenceExperimental = Join-Path $reference 'runtime/experimental'
Copy-Item -LiteralPath (Join-Path $referenceExperimental 'nr-ampere/nvngx_dlssnr.dll') -Destination $stageNr
Copy-Item -LiteralPath (Join-Path $reference 'runtime/config/ngx-local.json') -Destination $stageConfig
Get-ChildItem -LiteralPath $referenceExperimental -Filter 'nvngx_*.dll' -File | Copy-Item -Destination $stageExperimental

$inputPath = Join-Path $output 'vfr-input.mkv'
if (!(Test-Path -LiteralPath $inputPath)) {
    $fixtureArgs = @('-hide_banner','-v','error','-f','lavfi','-i','testsrc2=size=1280x720:rate=30:duration=0.4',
        '-vf','setpts=if(lt(N\,6)\,N\,6+2*(N-6))','-fps_mode','passthrough','-c:v','libx264','-bf','0',
        '-pix_fmt','yuv420p','-colorspace','bt709','-color_primaries','bt709','-color_trc','bt709','-color_range','tv',$inputPath)
    & ffmpeg @fixtureArgs
    if ($LASTEXITCODE) { throw 'VFR fixture generation failed' }
}

function ProbeVideo([string]$path) {
    $probeArgs = @('-v','error','-select_streams','v:0','-show_frames','-show_streams',
        '-show_entries','frame=best_effort_timestamp_time:stream=width,height','-of','json',$path)
    $json = & ffprobe @probeArgs
    if ($LASTEXITCODE) { throw "ffprobe failed for $path" }
    return ($json -join [Environment]::NewLine | ConvertFrom-Json)
}

function ReadFrameChecksums([string]$path, [string]$checksumPath) {
    & ffmpeg -v error -xerror -i $path -map 0:v:0 -pix_fmt yuv420p -fps_mode passthrough -f framemd5 $checksumPath
    if ($LASTEXITCODE) { throw "Video decode failed for $path" }
    return @(Get-Content -LiteralPath $checksumPath |
        Where-Object { $_ -notlike '#*' } |
        ForEach-Object { ($_ -split ',')[-1].Trim() })
}

function CompareVideo([string]$left, [string]$right, [string]$tag) {
    $lines = & ffmpeg -nostats -hide_banner -i $left -i $right -lavfi '[0:v][1:v]psnr' -f null - 2>&1
    $compareExit = $LASTEXITCODE
    $lines | Out-File -LiteralPath (Join-Path $output "comparison-$tag.log") -Encoding utf8
    if ($compareExit) { throw "PSNR comparison failed for $tag" }
    $average = [regex]::Match(($lines -join [Environment]::NewLine), 'average:(inf|[\d.]+)')
    if (!$average.Success) { throw "PSNR result missing for $tag" }
    if ($average.Groups[1].Value -eq 'inf') { return [double]::PositiveInfinity }
    return [double]::Parse($average.Groups[1].Value, [Globalization.CultureInfo]::InvariantCulture)
}

$source = ProbeVideo $inputPath
if ($source.frames.Count -ne 12) { throw 'Fixture must have 12 video frames' }
$sourcePts = @($source.frames | ForEach-Object { [double]$_.best_effort_timestamp_time })
if (($sourcePts[10] - $sourcePts[9]) -lt 1.5 * ($sourcePts[2] - $sourcePts[1])) {
    throw 'Fixture has a constant video cadence'
}
$results = @()
$checksums = @{}
$outputFiles = @{}
foreach ($case in $cases) {
    $movie = Join-Path $output "$($case.name).mp4"
    $outputFiles[$case.name] = $movie
    & $executable $case.mode $inputPath $movie 2>&1 |
        Tee-Object -FilePath (Join-Path $output "$($case.name).console.log")
    if ($LASTEXITCODE) { throw "Export worker test failed for $($case.name)" }
    $encoded = ProbeVideo $movie
    if ($encoded.frames.Count -ne $sourcePts.Count -or $encoded.streams[0].width -ne 1280 -or $encoded.streams[0].height -ne 720) {
        throw "Output dimensions or frame count changed for $($case.name)"
    }
    $maxPtsError = 0.0
    for ($at = 0; $at -lt $sourcePts.Count; $at++) {
        $errorSeconds = [math]::Abs([double]$encoded.frames[$at].best_effort_timestamp_time -
            ($sourcePts[$at] - $sourcePts[0]))
        $maxPtsError = [math]::Max($maxPtsError, $errorSeconds)
    }
    if ($maxPtsError -gt 0.000002) { throw "Presentation timestamps changed for $($case.name)" }
    $checksums[$case.name] = @(ReadFrameChecksums $movie (Join-Path $output "$($case.name).framemd5"))
    if ($checksums[$case.name].Count -ne $sourcePts.Count) {
        throw "Decoded frame count differs for $($case.name)"
    }
    $results += [pscustomobject]@{ case=$case.name; frames=$encoded.frames.Count; width=1280; height=720; maxPtsErrorSeconds=$maxPtsError }
}

$comparisons = @()
foreach ($pair in @(
    @{ left='stock-1'; right='stock-2'; name='repeat' },
    @{ left='stock-1'; right='weights'; name='weights' },
    @{ left='weights'; right='graded'; name='graded' },
    @{ left='graded'; right='grade-before'; name='color-placement' })) {
    $changed = 0
    for ($at = 0; $at -lt $sourcePts.Count; $at++) {
        if ($checksums[$pair.left][$at] -ne $checksums[$pair.right][$at]) { $changed++ }
    }
    $psnr = CompareVideo $outputFiles[$pair.left] $outputFiles[$pair.right] $pair.name
    $comparisons += [pscustomobject]@{ case=$pair.name; differentFrames=$changed; psnrDb=$psnr }
}
foreach ($changed in $comparisons[1..($comparisons.Count - 1)]) {
    if ($changed.differentFrames -eq 0 -or $changed.psnrDb -ge ($comparisons[0].psnrDb - 3.0)) {
        throw "Configured output did not differ materially for $($changed.case)"
    }
}
@{ passed=$true; sourcePts=$sourcePts; exports=$results; comparisons=$comparisons } |
    ConvertTo-Json -Depth 4 | Set-Content -LiteralPath (Join-Path $output 'result.json') -Encoding utf8
Write-Output 'PASS independent Model Lab export, distinct decoded frames, original size and variable presentation timestamps'
