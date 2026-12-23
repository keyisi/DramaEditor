# Windows 本地验收与发布

## 本地运行目录

`prepare-local.ps1` 将 MinGW Qt 6.8.3 Release 构建整理为本机验收目录，复制应用、媒体工作进程、示例素材、FFmpeg 工具及所需 Qt/MinGW 运行文件。目标目录必须不存在，以免覆盖已有目录。所有路径参数均须为绝对路径。

```powershell
& .\packaging\windows\prepare-local.ps1 `
    -BuildDir 'C:\work\DramaEditor\out\build\studio-win' `
    -QtRoot 'C:\Qt\6.8.3\mingw_64' `
    -MinGWBin 'C:\Qt\Tools\mingw1310_64\bin' `
    -FFmpeg 'C:\tools\ffmpeg\bin\ffmpeg.exe' `
    -FFprobe 'C:\tools\ffmpeg\bin\ffprobe.exe' `
    -TargetDir 'C:\work\DramaEditor\out\local-acceptance'
```

`-QtRoot` 可省略，此时使用 `EDITOR_QT_PREFIX`。脚本仅临时调整当前 PowerShell 进程的 `PATH`，结束后恢复。生成后可从目标目录运行 `DramaEditor.exe`。本机 H.264 导出依赖 FFmpeg 的 `libx264`。

## 发布包与签名安装器

本地验收目录仅用于开发机验证，未经签名。签名安装器尚须依照规格完成依赖审查、干净机验收及签名流程。

计划中的发布暂存目录采用以下布局。

```
out/stage/
  bin/DramaEditor.exe
  bin/DramaMediaWorker.exe
  bin/editor-mcp.exe            # Go 桥，如纳入发布则需一同签名
  bin/<媒体 DLL>
  share/dramaeditor/contracts/
  share/dramaeditor/docs/
```

## 发布构建入口

```powershell
cmake --preset win-release -DCMAKE_PREFIX_PATH="$env:EDITOR_QT_PREFIX"
cmake --build --preset win-release
cmake --install .\out\build\win-release --prefix .\out\stage
& "$env:EDITOR_QT_PREFIX\bin\windeployqt.exe" --qmldir .\apps\editor\qml `
    .\out\stage\bin\DramaEditor.exe
```

正式发布前需验证中文与长路径、标准用户运行、离线启动和卸载后的用户数据，并提供第三方许可证清单。分发前须审查 FFmpeg 的实际构建配置和编解码依赖。
