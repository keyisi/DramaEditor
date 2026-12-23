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

function New-Fixture([string]$Color, [int]$Frequency, [string]$Destination) {
    & $FFmpeg -hide_banner -loglevel error -nostdin -n `
        -f lavfi -i "color=c=$($Color):size=640x360:rate=30:duration=1" `
        -f lavfi -i "sine=frequency=$($Frequency):sample_rate=48000:duration=1" `
        -map 0:v:0 -map 1:a:0 -c:v ffv1 -pix_fmt yuv420p `
        -c:a pcm_s16le -ac 2 -ar 48000 $Destination
    Assert-Condition ($LASTEXITCODE -eq 0) "Could not generate $Color fixture (exit code $LASTEXITCODE)."
}

$root = [IO.Path]::GetFullPath($OutputDirectory)
$run = Join-Path $root ('drama-export-project-' + [guid]::NewGuid().ToString('N'))
[void][IO.Directory]::CreateDirectory($run)
$library = Join-Path $run 'sample.dramalib'
$red = Join-Path $run 'red.mkv'
$blue = Join-Path $run 'blue.mkv'
$output = Join-Path $run 'saved-project.mp4'
$probePath = Join-Path $run 'saved-project.ffprobe.json'
$rgbPath = Join-Path $run 'saved-project.rgb'
$pcmPath = Join-Path $run 'saved-project.pcm'

New-Fixture 'red' 440 $red
New-Fixture 'blue' 880 $blue

$saveOutput = @(& $Worker save-project $library $blue 3 8 $red 5 20 $blue 15 8)
Assert-Condition ($LASTEXITCODE -eq 0) "Project save failed (exit code $LASTEXITCODE)."
$projectId = ([string]$saveOutput[0]).Trim()
$uuid = [guid]::Empty
Assert-Condition ($saveOutput.Count -eq 1 -and [guid]::TryParseExact($projectId, 'D', [ref]$uuid) -and
    $uuid -ne [guid]::Empty) 'Expected save-project to print one nonempty UUID on stdout.'
$database = Join-Path $library 'library.sqlite3'
$manifestPath = Join-Path $library 'manifest.json'
Assert-Condition ([IO.File]::Exists($database) -and [IO.File]::Exists($manifestPath)) `
    'Saved library is missing its SQLite file or manifest.'
$dbBytes = [IO.File]::ReadAllBytes($database)
Assert-Condition ($dbBytes.Length -ge 16 -and
    [Text.Encoding]::ASCII.GetString($dbBytes, 0, 15) -eq 'SQLite format 3' -and $dbBytes[15] -eq 0) `
    'The saved database does not have a SQLite 3 header.'
$manifest = Get-Content -LiteralPath $manifestPath -Raw | ConvertFrom-Json
$libraryUuid = [guid]::Empty
Assert-Condition ($manifest.formatId -eq 'dramalib' -and $manifest.formatMajor -eq 1 -and
    [guid]::TryParseExact($manifest.libraryId, 'D', [ref]$libraryUuid) -and $libraryUuid -ne [guid]::Empty) `
    'Expected the library format and UUID in the manifest.'

# The save process has exited. The export process receives the library and its project UUID.
& $Worker export-project $library $projectId $FFmpeg $output $Encoder
Assert-Condition ($LASTEXITCODE -eq 0) "Saved project export failed (exit code $LASTEXITCODE)."
Assert-Condition ([IO.File]::Exists($output)) 'Successful worker exit produced no MP4.'

$probeJson = & $FFprobe -v error -count_frames -show_streams -show_format -of json $output
Assert-Condition ($LASTEXITCODE -eq 0) "Probe failed (exit code $LASTEXITCODE)."
$probeJson | Set-Content -LiteralPath $probePath -Encoding utf8
$probe = ($probeJson -join [Environment]::NewLine) | ConvertFrom-Json
$video = @($probe.streams | Where-Object { $_.codec_type -eq 'video' })
$audio = @($probe.streams | Where-Object { $_.codec_type -eq 'audio' })

$expectedColors = ('B' * 8) + ('R' * 20) + ('B' * 8)
Assert-Condition ($probe.streams.Count -eq 2 -and $video.Count -eq 1 -and
    $video[0].codec_name -eq 'h264' -and $video[0].width -eq 1920 -and $video[0].height -eq 1080 -and
    $video[0].avg_frame_rate -eq '30/1' -and [int]$video[0].nb_read_frames -eq $expectedColors.Length) `
    'Expected 36 decoded H.264 frames at 1920x1080 and 30 fps.'
Assert-Condition ($audio.Count -eq 1 -and $audio[0].codec_name -eq 'aac' -and
    [int]$audio[0].sample_rate -eq 48000 -and $audio[0].channels -eq 2) 'Expected AAC audio at 48 kHz stereo.'
$duration = [double]::Parse($probe.format.duration, [Globalization.CultureInfo]::InvariantCulture)
Assert-Condition ([Math]::Abs($duration - 1.2) -le 0.001) "Expected duration 1.200 s, observed $duration."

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
$secondTone = Get-ToneHz 14400 4800
$lastTone = Get-ToneHz 48000 4800
Assert-Condition ([Math]::Abs($firstTone - 880) -le 25 -and
    [Math]::Abs($secondTone - 440) -le 25 -and [Math]::Abs($lastTone - 880) -le 25) `
    "Expected reordered audio 880/440/880 Hz, observed $firstTone/$secondTone/$lastTone Hz."

$missingLibrary = Join-Path $run 'missing.dramalib'
$rejectedOutput = Join-Path $run 'missing-library.mp4'
$rejectedLog = Join-Path $run 'missing-library.log'
& $Worker export-project $missingLibrary $projectId $FFmpeg $rejectedOutput $Encoder *> $rejectedLog
Assert-Condition ($LASTEXITCODE -ne 0) "Export from a missing library succeeded. See $rejectedLog."
Assert-Condition (-not (Test-Path -LiteralPath $missingLibrary)) 'Export created the missing library.'
Assert-Condition (-not (Test-Path -LiteralPath $rejectedOutput)) 'Export from a missing library published an MP4.'

Write-Output "PASS $Encoder | saved and reopened $projectId | 36 frames at 30 fps | 1920x1080 | $expectedColors"
Write-Output 'PASS saved-project audio reordered: 880/440/880 Hz'
Write-Output 'PASS missing library rejected without creating a library or MP4'
Write-Output "Evidence: $probePath"
