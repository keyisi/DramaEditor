# ADR 0003 · 媒体后端：暂缓选定，先锁定接口

- 状态：本机 FFmpeg 主线 `RenderPlan` 导出验证已实现，正式媒体后端待决
- 关联：规格 §6、§10、§13

## 现状

本仓库**没有**选定 FFmpeg 最小链路还是 MLT。`libs/media` 只提供：

- `IRenderBackend`：`frameAt` / `mix` / `exportTo` / `probeDurationFrames`
- `RenderPlan`：预览与导出共享的不可变计划（裁剪、分层、缩放、混音规则）
- `StubRenderBackend`：确定性占位帧 + 静音混音；`exportTo` 明确返回 `NOT_IMPLEMENTED`

`apps/media-worker` 的 `export-plan` 通过编辑服务提交片段并取得修订快照，`export-project` 从 SQLite 只读事务取得已保存快照。两者使用 `buildPrimaryExportPlan` 与 `export-smoke` 共用的 FFmpeg 导出链路，输出 1080p30 H.264/AAC。项目 JSON 作业、GUI 与 MCP 接入待做。

计划验证的范围为起点对齐零、方形像素的 SDR 音画素材、30 fps 主线和 48 kHz 采样。片段的 `[源起点, 源终点)` 用整数帧表达，音频通过 `frameToSample` 计算边界。逐个预检视频窗口，输出后核对总帧数。渲染期间源文件以共享只读方式打开，无法锁定即失败。该验证路径每段额外解码一次，用于确认超出素材末尾的片段会失败，正式实现再通过探测索引减少开销。

连续播放试用路径复用同一渲染计划，先生成 640×360 的本机临时代理，再由 Windows SDK 自带的 MFPlay 驱动音视频和播放头。首次播放等待代理生成，切换项目或写入新修订会使缓存失效。失败时不发布代理，可重新打开项目或修正媒体后重试。MFPlay 是 Windows 原型适配器，长期后端和跨平台播放器仍需验证。 [微软 MFPlay 平台说明](https://learn.microsoft.com/en-us/windows/win32/medfound/getting-started-with-mfplay)

命令把输出先写到目标卷内的独立临时目录，FFmpeg 正常退出且产物非空后再发布。目标存在时拒绝覆盖，包括编码期间出现的目标。编码或发布失败时清理本次临时产物，排除失败因素后可用相同参数重试。开发用 `libx264` 依赖由开发者自行提供并遵守其许可证，发行包采用的编码器与 FFmpeg 构建仍须单独验证。

## 为什么现在不选

规格 §6 要求先验证：干净机加载、VFR 定位、叠层、跨流音频、许可证。在拿到证据前选定后端，会把未验证的假设固化进 `RenderPlan` 字段。

## 决策门槛（必须先满足其中一条）

采用 MLT 需要同时满足：LGPL-2.1 逐模块审计通过、VFR 定位与叠层样片通过、Windows 打包可行、两天内可产出最小证据。
否则走 FFmpeg 最小链路，限制为：CPU 软解、单层视频合成、确定性混音、只支持已验证的输入子集。

## 影响面

- 选型只允许改 `libs/media` 与 `apps/media-worker`；`libs/domain` 与 `app_services` 不应因此改动。
- 无论选哪个，`RenderPlan` 是唯一的合成输入，预览与导出必须消费同一份实例（规格 §5）。
- 色彩：P0 只承诺 8-bit SDR / Rec.709，遇到 HDR 或未知色彩空间必须在导入阶段明确报错。
