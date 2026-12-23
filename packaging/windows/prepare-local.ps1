[CmdletBinding()]
param(
    [Parameter(Mandatory = $true)]
    [string] $BuildDir,

    [string] $QtRoot = $env:EDITOR_QT_PREFIX,

    [Parameter(Mandatory = $true)]
    [string] $MinGWBin,

    [Parameter(Mandatory = $true)]
    [string] $FFmpeg,

    [Parameter(Mandatory = $true)]
    [string] $FFprobe,

    [Parameter(Mandatory = $true)]
    [string] $TargetDir
)

$ErrorActionPreference = 'Stop'

function Resolve-RequiredFile {
    param([string] $Path, [string] $Label)
    if (-not [System.IO.Path]::IsPathRooted($Path)) {
        throw "$Label must be an absolute path: $Path"
    }
    if (-not (Test-Path -LiteralPath $Path -PathType Leaf)) {
        throw "$Label was not found: $Path"
    }
    return (Resolve-Path -LiteralPath $Path).Path
}

function Resolve-RequiredDirectory {
    param([string] $Path, [string] $Label)
    if (-not [System.IO.Path]::IsPathRooted($Path)) {
        throw "$Label must be an absolute path: $Path"
    }
    if (-not (Test-Path -LiteralPath $Path -PathType Container)) {
        throw "$Label was not found: $Path"
    }
    return (Resolve-Path -LiteralPath $Path).Path
}

$buildRoot = Resolve-RequiredDirectory $BuildDir 'BuildDir'
$qtRootResolved = Resolve-RequiredDirectory $QtRoot 'QtRoot'
$mingwBinResolved = Resolve-RequiredDirectory $MinGWBin 'MinGWBin'
$ffmpegResolved = Resolve-RequiredFile $FFmpeg 'FFmpeg'
$ffprobeResolved = Resolve-RequiredFile $FFprobe 'FFprobe'

if (-not [System.IO.Path]::IsPathRooted($TargetDir)) {
    throw "TargetDir must be an absolute path: $TargetDir"
}
$targetFull = [System.IO.Path]::GetFullPath($TargetDir)
if (Test-Path -LiteralPath $targetFull) {
    throw "TargetDir must not already exist: $targetFull"
}

$editorExe = Join-Path $buildRoot 'bin/DramaEditor.exe'
$workerExe = Join-Path $buildRoot 'bin/DramaMediaWorker.exe'
$assetsDir = Join-Path $buildRoot 'bin/assets'
$coastDir = Join-Path $assetsDir 'coast'
if (-not (Test-Path -LiteralPath $editorExe -PathType Leaf)) { throw "Missing executable: $editorExe" }
if (-not (Test-Path -LiteralPath $workerExe -PathType Leaf)) { throw "Missing executable: $workerExe" }
if (-not (Test-Path -LiteralPath $coastDir -PathType Container)) { throw "Missing assets/coast: $coastDir" }

$windeployqt = Join-Path $qtRootResolved 'bin/windeployqt.exe'
if (-not (Test-Path -LiteralPath $windeployqt -PathType Leaf)) { throw "Missing deployment tool: $windeployqt" }
$qmlDir = [System.IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../../apps/editor/qml'))
if (-not (Test-Path -LiteralPath $qmlDir -PathType Container)) { throw "Missing QML source directory: $qmlDir" }

$pathBefore = $env:Path
try {
    $env:Path = "$mingwBinResolved;$qtRootResolved/bin;$qtRootResolved;$pathBefore"
    New-Item -ItemType Directory -Path $targetFull | Out-Null

    Copy-Item -LiteralPath $editorExe -Destination (Join-Path $targetFull 'DramaEditor.exe')
    Copy-Item -LiteralPath $workerExe -Destination (Join-Path $targetFull 'DramaMediaWorker.exe')
    Copy-Item -LiteralPath $assetsDir -Destination (Join-Path $targetFull 'assets') -Recurse
    Copy-Item -LiteralPath $ffmpegResolved -Destination (Join-Path $targetFull 'ffmpeg.exe')
    Copy-Item -LiteralPath $ffprobeResolved -Destination (Join-Path $targetFull 'ffprobe.exe')

    foreach ($runtimeFile in @('libgcc_s_seh-1.dll', 'libstdc++-6.dll', 'libwinpthread-1.dll', 'opengl32sw.dll')) {
        $runtimeSource = $null
        foreach ($candidateRoot in @($mingwBinResolved, (Join-Path $qtRootResolved 'bin'), $qtRootResolved)) {
            $candidate = Join-Path $candidateRoot $runtimeFile
            if (Test-Path -LiteralPath $candidate -PathType Leaf) {
                $runtimeSource = $candidate
                break
            }
        }
        if ($null -eq $runtimeSource) { throw "Missing runtime file: $runtimeFile" }
        Copy-Item -LiteralPath $runtimeSource -Destination (Join-Path $targetFull $runtimeFile)
    }

    & $windeployqt --release --no-compiler-runtime --no-opengl-sw --no-translations --qmldir $qmlDir --dir $targetFull (Join-Path $targetFull 'DramaEditor.exe')
    if ($LASTEXITCODE -ne 0) { throw "windeployqt failed with exit code $LASTEXITCODE" }

    $translationsDir = Join-Path $targetFull 'translations'
    New-Item -ItemType Directory -Path $translationsDir -Force | Out-Null
    foreach ($translation in @('qtbase_zh_CN.qm', 'qtdeclarative_zh_CN.qm', 'qtmultimedia_zh_CN.qm')) {
        $source = Join-Path (Join-Path $qtRootResolved 'translations') $translation
        if (-not (Test-Path -LiteralPath $source -PathType Leaf)) { throw "Missing translation file: $source" }
        Copy-Item -LiteralPath $source -Destination (Join-Path $translationsDir $translation)
    }

    $platformsDir = Join-Path $targetFull 'platforms'
    New-Item -ItemType Directory -Path $platformsDir -Force | Out-Null
    $qoffscreen = Join-Path (Join-Path (Join-Path $qtRootResolved 'plugins') 'platforms') 'qoffscreen.dll'
    if (-not (Test-Path -LiteralPath $qoffscreen -PathType Leaf)) { throw "Missing platform plugin: $qoffscreen" }
    Copy-Item -LiteralPath $qoffscreen -Destination (Join-Path $platformsDir 'qoffscreen.dll')

    $qtConf = @('[Paths]', 'Prefix=.', 'Plugins=.', 'QmlImports=qml', 'Translations=translations') -join "`n"
    [System.IO.File]::WriteAllText((Join-Path $targetFull 'qt.conf'), $qtConf + "`n", [System.Text.Encoding]::ASCII)

    $requiredFiles = @(
        'DramaEditor.exe', 'DramaMediaWorker.exe', 'Qt6Core.dll', 'Qt6Gui.dll', 'Qt6Qml.dll',
        'Qt6Quick.dll', 'Qt6Multimedia.dll', 'platforms/qwindows.dll', 'platforms/qoffscreen.dll',
        'qml/QtQuick/Controls/qmldir', 'translations/qtbase_zh_CN.qm', 'translations/qtdeclarative_zh_CN.qm',
        'translations/qtmultimedia_zh_CN.qm', 'ffmpeg.exe', 'ffprobe.exe'
    ) + @('libgcc_s_seh-1.dll', 'libstdc++-6.dll', 'libwinpthread-1.dll', 'opengl32sw.dll')
    foreach ($relativeFile in $requiredFiles) {
        $requiredPath = Join-Path $targetFull $relativeFile
        if (-not (Test-Path -LiteralPath $requiredPath -PathType Leaf)) { throw "Deployment is incomplete; missing: $requiredPath" }
    }
}
finally {
    $env:Path = $pathBefore
}
