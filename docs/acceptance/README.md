# 第一周验收记录

- Windows 无界面构建用 Clang、CMake 和 Ninja。启用 SQLite 3.54.1 时 41 项通过，关闭 SQLite 时 39 项通过。Qt 6.12.1 与 MSVC 19.44 的 `win-dev` 构建和五组测试通过。 [SQLite 发行来源](https://sqlite.org/download.html)
- `DramaMediaWorker export-smoke` 将两段各 1 秒的合成素材导出为 1080p30 H.264/AAC。脚本逐帧验证红色帧 0–29、蓝色帧 30–59，以及 2.000 秒和 48 kHz 双声道。另测拒绝覆盖、缺失素材、坏素材和临时文件清理。
- 本机用 FFmpeg 7.1 的 `h264_mf` 和开发用 FFmpeg 的 `libx264` 分别通过同一组用例，测试路径包含中文、空格和 `&`。
- `ffmpeg-baseline.mp4` 和同名探测记录来自接线前的独立 FFmpeg 基线。本次工作进程产物和探测记录由脚本写入 `out/media-smoke/` 的唯一目录。
- `DramaMediaWorker export-plan` 通过编辑服务建临时项目，并把提交后的主线快照转成 `RenderPlan`。以同一个素材的三个非零起点窗口导出了 23 帧，逐帧核对颜色并核对 880 Hz → 440 Hz → 880 Hz 的音频顺序。`h264_mf` 和 `libx264` 均通过；中间片段源区间越界时无最终文件。
- `save-project` 保存主线及素材绑定。单独运行 `export-project` 以只读方式打开磁盘库，核对 36 帧画面与三段音频顺序。测试还覆盖缺失库、迁移后重开、库目录搬移、过期修订和事务失败回滚。
- Windows 桌面可选择磁盘项目、分割和删除主线片段并自动保存。重开验证主线和修订一致。两个桌面实例打开同一项目时，旧修订的编辑会被拒绝，原界面状态和磁盘数据保持一致。工作进程在导出前核对界面传入的最新修订。
- 桌面暂停预览与导出共用源帧区间和画面适配。点击时间线或使用首帧、末帧和前后帧按钮可以读取真实画面。拖动时合并连续请求，过期帧丢弃。读取失败时停在当前播放头并显示提示，可重新定位或恢复素材后重试。
- 当前计划入口支持 1–8 段本机素材，项目为 1080p30 SDR 和 48 kHz 双声道，验证素材从零时刻开始。连接片段、间隙、字幕和片段音量变更会在导出时显式拒绝。跨程序重启撤销和 MCP 提交导出作业待接入。

在项目根使用 PowerShell 执行。FFmpeg 和 ffprobe 路径应指向本机的开发工具。

```powershell
cmake --build --preset headless-domain
ctest --preset headless-domain --output-on-failure
& './tests/media/test_export_smoke.ps1' `
    -Worker './out/build/headless-domain/apps/media-worker/DramaMediaWorker.exe' `
    -FFmpeg 'C:/Tools/ffmpeg/bin/ffmpeg.exe' `
    -FFprobe 'C:/Tools/ffmpeg/bin/ffprobe.exe' `
    -OutputDirectory './out/media-smoke'
```

默认测试 Windows Media Foundation 编码器 `h264_mf`。开发者也可传 `-Encoder libx264` 使用支持该编码器的自备构建。项目发布时按实际 FFmpeg 构建重新做许可证和编码器可用性验证。 [FFmpeg 发行与 Windows 构建来源](https://ffmpeg.org/download.html) · [FFmpeg 许可说明](https://ffmpeg.org/legal.html)

将上述命令中的脚本换成 `./tests/media/test_render_plan.ps1` 可复测时间线导出。单独调用时，编码器后每组参数依次为素材、源起始帧和帧数。文件路径使用绝对路径。

```powershell
& './out/build/headless-domain/apps/media-worker/DramaMediaWorker.exe' `
    export-plan 'C:/Tools/ffmpeg/bin/ffmpeg.exe' 'C:/Temp/three-clips.mp4' h264_mf `
    'C:/Temp/two-colors.mkv' 35 7 'C:/Temp/two-colors.mkv' 4 11 'C:/Temp/two-colors.mkv' 29 5
```

磁盘项目复测使用 `headless-sqlite` 的工作进程。将上面的复测脚本改为 `./tests/media/test_saved_project_export.ps1` 即可自动生成素材、保存、重开并核验导出。

```powershell
$worker = './out/build/headless-sqlite/apps/media-worker/DramaMediaWorker.exe'
$projectId = & $worker save-project 'C:/Temp/sample.dramalib' 'C:/Temp/two-colors.mkv' 35 7
& $worker export-project 'C:/Temp/sample.dramalib' $projectId `
    'C:/Tools/ffmpeg/bin/ffmpeg.exe' 'C:/Temp/saved-project.mp4' h264_mf
```

一笔保存事务写入项目、素材绑定、主线、修订和审计记录。旧修订或数据写入失败时保持前一版，可重新读取后重试。库内素材路径相对库目录保存，库外素材保留文件引用。当前还未持久化可回放的撤销补丁。 [SQLite 事务规则](https://sqlite.org/lang_transaction.html)

桌面打开、编辑、重开和修订冲突测试已纳入 `ctest --preset win-dev`。`drama_tests_desktop.exe` 可额外接收素材库绝对路径、项目 UUID、FFmpeg 绝对路径和 MP4 绝对输出路径，验证桌面适配层通过独立工作进程导出。对单段 18 帧的项目附加 `--edit`，会在第 5 帧分割、删除左段并验证剩余 13 帧能导出。

暂停预览复测使用红蓝素材的 `[29,31)` 和 `[0,1)` 两个区间，通过 `drama_tests_desktop.exe --preview <库路径> <项目 UUID> <FFmpeg 路径>` 验证红、蓝、红的帧顺序、快速跳转和时间线末尾。当前预览用独立 FFmpeg 进程抽帧，长素材随机定位的性能待验证。

连续播放复测用 `drama_tests_desktop.exe --play <库路径> <项目 UUID> <FFmpeg 路径>` 和至少 76 帧的 1080p30 主线项目。实测 85 帧，Windows 播放时钟跨过首个剪点、暂停、定位、恢复并停在末帧。以 `ffprobe` 及解码结果核对临时代理的 640×360 / 30 fps、48 kHz AAC，并验证 85 帧颜色顺序和三段音频 440/880/440 Hz。界面使用 Qt Quick 嵌入原生播放窗口。 [Qt WindowContainer](https://doc.qt.io/qt-6.8/qml-qtquick-windowcontainer.html) · [Windows MFPlay](https://learn.microsoft.com/en-us/windows/win32/medfound/getting-started-with-mfplay)

单文件导入口先扫描视频帧和音轨，再以一个 SQLite 事务保存素材引用、主线片段和新修订。缺音轨、过期修订或写入失败时保留原主线。命令行实测 30 帧样片和无音轨失败路径，存储测试验证中文路径、重开及并发修订保护。桌面复测入口为 `drama_tests_desktop.exe --import <父目录> <FFmpeg> <30 帧素材> <无音轨素材> <输出 MP4>`。此轮环境缺少 Qt/MSVC，未运行该桌面用例。
