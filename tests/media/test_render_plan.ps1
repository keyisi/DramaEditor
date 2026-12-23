[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$Worker,
    [Parameter(Mandatory)][string]$FFmpeg,
    [Parameter(Mandatory)][string]$FFprobe,
    [Parameter(Mandatory)][string]$OutputDirectory,
    [ValidateSet('h264_mf', 'libx264')][string]$Encoder = 'h264_mf'
)

$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
$Worker = (Resolve-Path -LiteralPath $Worker).ProviderPath
$FFmpeg = (Resolve-Path -LiteralPath $FFmpeg).ProviderPath
$FFprobe = (Resolve-Path -LiteralPath $FFprobe).ProviderPath

function Assert-Condition([bool]$Condition, [string]$Message) {
    if (-not $Condition) {
        throw $Message
    }
}

$root = [IO.Path]::GetFullPath($OutputDirectory)
$run = Join-Path $root ('drama-export-plan-' + [guid]::NewGuid().ToString('N'))
[void][IO.Directory]::CreateDirectory($run)
$source = Join-Path $run 'two-colors.mkv'
$output = Join-Path $run 'three-clips.mp4'
$probePath = Join-Path $run 'three-clips.ffprobe.json'
$rgbPath = Join-Path $run 'three-clips.rgb'
$pcmPath = Join-Path $run 'three-clips.pcm'

& $FFmpeg -hide_banner -loglevel error -nostdin -n `
    -f lavfi -i 'color=c=red:size=640x360:rate=30:duration=1' `
    -f lavfi -i 'color=c=blue:size=640x360:rate=30:duration=1' `
    -f lavfi -i 'sine=frequency=440:sample_rate=48000:duration=1' `
    -f lavfi -i 'sine=frequency=880:sample_rate=48000:duration=1' `
    -filter_complex '[0:v][2:a][1:v][3:a]concat=n=2:v=1:a=1[v][a]' `
    -map '[v]' -map '[a]' -c:v ffv1 -pix_fmt yuv420p -r 30 -vsync 1 `
    -c:a pcm_s16le -ac 2 -ar 48000 $source
Assert-Condition ($LASTEXITCODE -eq 0) "Fixture generation failed (exit code $LASTEXITCODE)."

# Source frames 0–29 are red and 30–59 are blue. The last clip crosses the cut.
& $Worker export-plan $FFmpeg $output $Encoder $source 35 7 $source 4 11 $source 29 5
Assert-Condition ($LASTEXITCODE -eq 0) "Export failed (exit code $LASTEXITCODE)."
Assert-Condition ([IO.File]::Exists($output)) 'Successful worker exit produced no MP4.'

$probeJson = & $FFprobe -v error -count_frames -show_streams -show_format -of json $output
Assert-Condition ($LASTEXITCODE -eq 0) "Probe failed (exit code $LASTEXITCODE)."
$probeJson | Set-Content -LiteralPath $probePath -Encoding utf8
$probe = ($probeJson -join [Environment]::NewLine) | ConvertFrom-Json
$video = @($probe.streams | Where-Object { $_.codec_type -eq 'video' })
$audio = @($probe.streams | Where-Object { $_.codec_type -eq 'audio' })
$expectedColors = ('B' * 7) + ('R' * 12) + ('B' * 4)
Assert-Condition ($video.Count -eq 1 -and $video[0].avg_frame_rate -eq '30/1' -and
    [int]$video[0].nb_read_frames -eq $expectedColors.Length) 'Expected 23 decoded video frames at 30 fps.'
Assert-Condition ($audio.Count -eq 1 -and [int]$audio[0].sample_rate -eq 48000 -and
    $audio[0].channels -eq 2) 'Expected a single audio stream at 48 kHz stereo.'

& $FFmpeg -hide_banner -loglevel error -nostdin -n -i $output -map 0:v:0 `
    -vf 'scale=2:2:flags=area' -an -vsync 0 -pix_fmt rgb24 -f rawvideo $rgbPath
Assert-Condition ($LASTEXITCODE -eq 0) "RGB decode failed (exit code $LASTEXITCODE)."
$pixels = [IO.File]::ReadAllBytes($rgbPath)
$bytesPerFrame = 2 * 2 * 3
Assert-Condition ($pixels.Length -eq $expectedColors.Length * $bytesPerFrame) 'Incomplete RGB sample output.'
for ($frame = 0; $frame -lt $expectedColors.Length; $frame++) {
    $start = $frame * $bytesPerFrame
    $end = $start + $bytesPerFrame
    $expected = $expectedColors[$frame]
    for ($offset = $start; $offset -lt $end; $offset += 3) {
        $r = $pixels[$offset]
        $g = $pixels[$offset + 1]
        $b = $pixels[$offset + 2]
        $isRed = $r -ge 200 -and $g -le 40 -and $b -le 40
        $isBlue = $b -ge 200 -and $g -le 40 -and $r -le 40
        Assert-Condition (($expected -eq 'R' -and $isRed) -or ($expected -eq 'B' -and $isBlue)) `
            "Output frame $frame expected $expected, observed RGB ($r, $g, $b)."
    }
}

& $FFmpeg -hide_banner -loglevel error -nostdin -n -i $output -map 0:a:0 `
    -ac 1 -ar 48000 -c:a pcm_s16le -f s16le $pcmPath
Assert-Condition ($LASTEXITCODE -eq 0) "Audio decode failed (exit code $LASTEXITCODE)."
$pcm = [IO.File]::ReadAllBytes($pcmPath)
function Get-ToneHz([int]$FirstSample, [int]$SampleCount) {
    Assert-Condition ($pcm.Length -ge 2 * ($FirstSample + $SampleCount)) 'Audio ended before the measurement window.'
    $previous = [BitConverter]::ToInt16($pcm, 2 * $FirstSample)
    $crossings = 0
    for ($sample = $FirstSample + 1; $sample -lt $FirstSample + $SampleCount; $sample++) {
        $next = [BitConverter]::ToInt16($pcm, 2 * $sample)
        if ($previous -le 0 -and $next -gt 0) { $crossings++ }
        $previous = $next
    }
    return $crossings * 48000 / $SampleCount
}

$firstTone = Get-ToneHz 1600 4800
$secondTone = Get-ToneHz 12800 4800
$lastTone = Get-ToneHz 32000 3200
Assert-Condition ([Math]::Abs($firstTone - 880) -le 25 -and
    [Math]::Abs($secondTone - 440) -le 25 -and [Math]::Abs($lastTone - 880) -le 25) `
    "Expected reordered audio 880/440/880 Hz, observed $firstTone/$secondTone/$lastTone Hz."

$rejectedOutput = Join-Path $run 'out-of-range.mp4'
$rejectedLog = Join-Path $run 'out-of-range.log'
# Source [58, 63) exceeds the 60-frame fixture, with another valid clip after it.
& $Worker export-plan $FFmpeg $rejectedOutput $Encoder $source 35 7 $source 58 5 $source 4 11 *> $rejectedLog
Assert-Condition ($LASTEXITCODE -ne 0) "An out-of-range middle clip was accepted. See $rejectedLog."
Assert-Condition (-not [IO.File]::Exists($rejectedOutput)) 'The failed render published a final MP4.'
Assert-Condition (@(Get-ChildItem -LiteralPath $run -Force -Directory -Filter '.drama-export-*').Count -eq 0) `
    'A plan export left a temporary output directory.'

Write-Output "PASS $Encoder | 23 frames at 30 fps | $expectedColors"
Write-Output 'PASS audio reordered: 880/440/880 Hz'
Write-Output 'PASS out-of-range middle clip rejected without publishing'
Write-Output "Evidence: $probePath"
