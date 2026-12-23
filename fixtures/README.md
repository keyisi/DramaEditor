# fixtures — 合成素材

所有验收素材必须是**脚本可重建**的合成数据，绝不使用客户素材（规格 §11 首周合成素材、§12）。

## 约定

- 生成物落在 `fixtures/generated/`，该目录不进版本库；进库的是**生成脚本**与 `manifest.json`（含 SHA-256 和预期帧数）。
- 每个素材都要有一条可复制的命令，评审者能独立重建并比对哈希。
- 产品默认素材（若有）与开发夹具分开交付，不要混用。

## 需要的样本

| 名称 | 用途 | 关键属性 |
|---|---|---|
| `frame_numbers.mp4` | 逐帧剪点验证、帧号可读 | 1920×1080、30 fps、每帧左上角画帧号、10 s |
| `frame_numbers_2997.mp4` | 非整数帧率边界 | 1920×1080、30000/1001、10 s |
| `pulse.wav` | A/V 同步、采样边界 | 48 kHz 双声道、每秒短脉冲、10 s |
| `marker_per_second.mp4` | 逐秒标志、seek 定位 | 每秒一次整屏闪白 |
| `vfr_sample.mp4` | VFR 定位 | 混合帧间隔，**需人工确认生成方式可信** |
| `long_2997.mp4` | 29.97 长片舍入 | 30 min、29.97、尾部 A/V 偏差 ≤ 1 帧 |

## 生成

```bash
python tools/gen_fixtures.py --out fixtures/generated
```

脚本需要 `ffmpeg` / `ffprobe` 在 PATH 中。当前 `vfr_sample.mp4` 与 `long_2997.mp4` 标记为 `manual`：前者要求先确认 VFR 生成不引入平均帧率假设，后者耗时较长，放在验收前单独跑。

## 已知限制

`gen_fixtures.py` 只依赖 ffmpeg 的标准滤镜（`drawtext` 需要带 libfreetype 的构建）。若本机 ffmpeg 缺 `drawtext`，脚本会退化为纯色 + 帧号烧录关闭，并在 manifest 中记录 `textOverlay: false`，此时该素材不能用于逐帧剪点验收。
