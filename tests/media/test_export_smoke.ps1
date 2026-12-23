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

function Assert-ExitSuccess([string]$Step, [int]$ExitCode) {
    Assert-Condition ($ExitCode -eq 0) "$Step failed (exit code $ExitCode)."
}

$root = [IO.Path]::GetFullPath($OutputDirectory)
$run = Join-Path $root ("drama-export-" + [guid]::NewGuid().ToString('N'))
[void][IO.Directory]::CreateDirectory($run)
$red = Join-Path $run 'red.mkv'
$blue = Join-Path $run 'blue.mkv'
$output = Join-Path $run 'smoke.mp4'
$probePath = Join-Path $run 'smoke.ffprobe.json'
$rgbPath = Join-Path $run 'smoke.rgb'

function New-Fixture([string]$Color, [int]$Frequency, [string]$Destination) {
    & $FFmpeg -hide_banner -loglevel error -nostdin -n `
        -f lavfi -i "color=c=$($Color):size=640x360:rate=30:duration=1" `
        -f lavfi -i "sine=frequency=$($Frequency):sample_rate=48000:duration=1" `
        -map 0:v:0 -map 1:a:0 -c:v ffv1 -pix_fmt yuv420p `
        -c:a pcm_s16le -ac 2 -ar 48000 $Destination
    Assert-ExitSuccess "Generate $Color fixture" $LASTEXITCODE
}

New-Fixture 'red' 440 $red
New-Fixture 'blue' 660 $blue

& $Worker export-smoke $FFmpeg $red $blue $output $Encoder
Assert-ExitSuccess 'Export smoke video' $LASTEXITCODE
Assert-Condition ([IO.File]::Exists($output)) 'Successful worker exit produced no MP4.'

$probeJson = & $FFprobe -v error -count_frames -show_streams -show_format -of json $output
Assert-ExitSuccess 'Probe rendered MP4' $LASTEXITCODE
$probeJson | Set-Content -LiteralPath $probePath -Encoding utf8
$probe = ($probeJson -join [Environment]::NewLine) | ConvertFrom-Json
$video = @($probe.streams | Where-Object { $_.codec_type -eq 'video' })
$audio = @($probe.streams | Where-Object { $_.codec_type -eq 'audio' })
Assert-Condition ($probe.streams.Count -eq 2 -and $video.Count -eq 1 -and $audio.Count -eq 1) `
    'Expected exactly one video stream and one audio stream.'
Assert-Condition ($video[0].codec_name -eq 'h264' -and $video[0].width -eq 1920 -and $video[0].height -eq 1080) `
    'Expected H.264 video at 1920x1080.'
Assert-Condition ($video[0].avg_frame_rate -eq '30/1' -and [int]$video[0].nb_read_frames -eq 60) `
    'Expected 30 fps with exactly 60 decoded video frames.'
$duration = [double]::Parse($probe.format.duration, [Globalization.CultureInfo]::InvariantCulture)
Assert-Condition ([Math]::Abs($duration - 2.0) -le 0.001) "Expected 2.000 seconds, observed $duration."
Assert-Condition ($audio[0].codec_name -eq 'aac' -and [int]$audio[0].sample_rate -eq 48000 -and $audio[0].channels -eq 2) `
    'Expected AAC audio at 48000 Hz stereo.'

& $FFmpeg -hide_banner -loglevel error -nostdin -n -i $output -map 0:v:0 `
    -vf 'scale=2:2:flags=area' -an -vsync 0 -pix_fmt rgb24 -f rawvideo $rgbPath
Assert-ExitSuccess 'Decode RGB samples' $LASTEXITCODE
$pixels = [IO.File]::ReadAllBytes($rgbPath)
$bytesPerFrame = 2 * 2 * 3
Assert-Condition ($pixels.Length -eq 60 * $bytesPerFrame) 'Expected RGB samples from all 60 decoded frames.'
for ($frame = 0; $frame -lt 60; $frame++) {
    $start = $frame * $bytesPerFrame
    $end = $start + $bytesPerFrame
    for ($offset = $start; $offset -lt $end; $offset += 3) {
        $r = $pixels[$offset]
        $g = $pixels[$offset + 1]
        $b = $pixels[$offset + 2]
        if ($frame -lt 30) {
            Assert-Condition ($r -ge 200 -and $g -le 40 -and $b -le 40) "Frame $frame must be red."
        } else {
            Assert-Condition ($b -ge 200 -and $g -le 40 -and $r -le 40) "Frame $frame must be blue."
        }
    }
}

$hash = (Get-FileHash -LiteralPath $output -Algorithm SHA256).Hash
$overwriteLog = Join-Path $run 'overwrite.log'
& $Worker export-smoke $FFmpeg $blue $red $output $Encoder *> $overwriteLog
Assert-Condition ($LASTEXITCODE -ne 0) "Existing destination was accepted. See $overwriteLog."
Assert-Condition ([IO.File]::Exists($output)) 'Existing destination disappeared.'
Assert-Condition ((Get-FileHash -LiteralPath $output -Algorithm SHA256).Hash -eq $hash) `
    'Existing destination changed after a rejected overwrite.'

function Assert-RejectedSource([string]$Name, [string]$Source) {
    $destination = Join-Path $run "$Name.mp4"
    $log = Join-Path $run "$Name.log"
    & $Worker export-smoke $FFmpeg $red $Source $destination $Encoder *> $log
    Assert-Condition ($LASTEXITCODE -ne 0) "$Name source was accepted. See $log."
    Assert-Condition (-not [IO.File]::Exists($destination)) "$Name source left a final MP4."
}

Assert-RejectedSource 'missing-source' (Join-Path $run 'missing.mkv')
$invalid = Join-Path $run 'invalid.mkv'
[IO.File]::WriteAllText($invalid, 'This fixture is deliberately not media.')
Assert-RejectedSource 'invalid-source' $invalid
Assert-Condition (@(Get-ChildItem -LiteralPath $run -Force -Directory -Filter '.drama-export-*').Count -eq 0) `
    'A worker export left a temporary output directory.'

Write-Output "PASS $Encoder | 1920x1080 | 60 frames at 30 fps | 2.000 s | H.264/AAC 48 kHz stereo | red-to-blue at frame 30"
Write-Output 'PASS overwrite, missing source and invalid source'
Write-Output "Evidence: $probePath"
