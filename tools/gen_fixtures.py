#!/usr/bin/env python3
"""Generate the synthetic fixtures listed in fixtures/README.md.

Every output is reproducible: the exact command line is recorded in the
manifest next to the SHA-256, so a reviewer can rebuild and compare without
trusting this machine.

Usage:
    python tools/gen_fixtures.py --out fixtures/generated
    python tools/gen_fixtures.py --out fixtures/generated --only frame_numbers
"""

from __future__ import annotations

import argparse
import hashlib
import json
import shutil
import subprocess
import sys
from dataclasses import dataclass, field
from pathlib import Path


@dataclass
class Fixture:
    name: str
    filename: str
    frames: int
    duration_s: float
    fps: str
    args: list[str] = field(default_factory=list)
    text_overlay: bool = True
    manual: str | None = None


FIXTURES: list[Fixture] = [
    Fixture(
        name="frame_numbers",
        filename="frame_numbers.mp4",
        frames=300,
        duration_s=10.0,
        fps="30",
    ),
    Fixture(
        name="frame_numbers_2997",
        filename="frame_numbers_2997.mp4",
        frames=300,
        duration_s=10.01,
        fps="30000/1001",
    ),
    Fixture(
        name="pulse",
        filename="pulse.wav",
        frames=0,
        duration_s=10.0,
        fps="",
    ),
    Fixture(
        name="marker_per_second",
        filename="marker_per_second.mp4",
        frames=250,
        duration_s=10.0,
        fps="25",
    ),
    Fixture(
        name="vfr_sample",
        filename="vfr_sample.mp4",
        frames=0,
        duration_s=10.0,
        fps="vfr",
        manual=(
            "VFR 必须由真实的不等帧间隔生成（例如逐段 concat 不同 fps 后重封装为 "
            "-c copy），不得用平均帧率倒算。生成后需用 ffprobe 逐帧核对 PTS 间隔，"
            "确认不是 CFR 伪装。"
        ),
    ),
    Fixture(
        name="long_2997",
        filename="long_2997.mp4",
        frames=53946,
        duration_s=1800.0,
        fps="30000/1001",
        text_overlay=False,
        manual="30 分钟素材，验收前单独运行；用于尾部 A/V 偏差 ≤ 1 帧的检查。",
    ),
]


def have(tool: str) -> bool:
    return shutil.which(tool) is not None


def supports_drawtext() -> bool:
    try:
        out = subprocess.run(
            ["ffmpeg", "-hide_banner", "-filters"],
            capture_output=True,
            text=True,
            check=False,
        )
    except OSError:
        return False
    return " drawtext " in out.stdout


def build_command(fixture: Fixture, output: Path, with_text: bool) -> list[str]:
    if fixture.name == "pulse":
        # 1 kHz burst of 40 ms at the start of every second, stereo 48 kHz.
        return [
            "ffmpeg", "-y", "-hide_banner",
            "-f", "lavfi",
            "-i",
            "aevalsrc=if(lt(mod(t\\,1)\\,0.04)\\,0.6*sin(2*PI*1000*t)\\,0)"
            ":s=48000:d=%.2f" % fixture.duration_s,
            "-ac", "2",
            str(output / fixture.filename),
        ]

    size = "1920x1080"
    color = "0x101418"
    base = [
        "ffmpeg", "-y", "-hide_banner",
        "-f", "lavfi",
        "-i", f"color=c={color}:s={size}:r={fixture.fps}:d={fixture.duration_s:.3f}",
        "-f", "lavfi",
        "-i", f"sine=frequency=440:sample_rate=48000:duration={fixture.duration_s:.3f}",
    ]
    if with_text:
        # %{n} is the decoded frame index: the fixture is self-verifying.
        base += [
            "-vf",
            "drawtext=text='%{n}':fontcolor=white:fontsize=120:x=40:y=40",
        ]
    base += [
        "-c:v", "libx264", "-preset", "veryfast", "-crf", "20",
        "-pix_fmt", "yuv420p",
        "-c:a", "aac", "-b:a", "128k",
        "-shortest",
        str(output / fixture.filename),
    ]
    return base


def sha256_of(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as handle:
        for chunk in iter(lambda: handle.read(1 << 20), b""):
            digest.update(chunk)
    return digest.hexdigest()


def probe_frame_count(path: Path) -> int | None:
    if not have("ffprobe"):
        return None
    result = subprocess.run(
        [
            "ffprobe", "-v", "error", "-select_streams", "v:0",
            "-count_frames", "-show_entries", "stream=nb_read_frames",
            "-of", "default=nw=1:nk=1", str(path),
        ],
        capture_output=True,
        text=True,
        check=False,
    )
    try:
        return int(result.stdout.strip())
    except ValueError:
        return None


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--out", default="fixtures/generated")
    parser.add_argument("--only", default=None)
    parser.add_argument("--include-manual", action="store_true")
    options = parser.parse_args()

    if not have("ffmpeg"):
        print("ffmpeg not found in PATH", file=sys.stderr)
        return 2

    output = Path(options.out)
    output.mkdir(parents=True, exist_ok=True)
    with_text = supports_drawtext()
    if not with_text:
        print("warning: this ffmpeg has no drawtext; frame numbers will be absent",
              file=sys.stderr)

    manifest_path = output / "manifest.json"
    manifest: dict[str, object] = {
        "generatedBy": "tools/gen_fixtures.py",
        "ffmpegDrawtext": with_text,
        "items": [],
    }
    if manifest_path.exists():
        try:
            manifest = json.loads(manifest_path.read_text(encoding="utf-8"))
            manifest["ffmpegDrawtext"] = with_text
        except json.JSONDecodeError:
            pass

    items = list(manifest.get("items", []))
    failures = 0

    for fixture in FIXTURES:
        if options.only and fixture.name != options.only:
            continue
        if fixture.manual and not options.include_manual:
            print(f"skip  {fixture.name}: manual — {fixture.manual}")
            continue

        command = build_command(fixture, output, with_text and fixture.text_overlay)
        print("run   " + " ".join(command))
        completed = subprocess.run(command, check=False)
        target = output / fixture.filename
        if completed.returncode != 0 or not target.exists():
            print(f"FAIL  {fixture.name}", file=sys.stderr)
            failures += 1
            continue

        entry = {
            "name": fixture.name,
            "file": fixture.filename,
            "fps": fixture.fps,
            "expectedFrames": fixture.frames,
            "probedFrames": probe_frame_count(target) if fixture.fps else None,
            "durationSeconds": fixture.duration_s,
            "textOverlay": bool(with_text and fixture.text_overlay),
            "sha256": sha256_of(target),
            "command": command,
        }
        items = [i for i in items if i.get("name") != fixture.name]
        items.append(entry)

    manifest["items"] = items
    manifest_path.write_text(
        json.dumps(manifest, ensure_ascii=False, indent=2) + "\n", encoding="utf-8"
    )
    print(f"\nmanifest: {manifest_path}")
    return 0 if failures == 0 else 1


if __name__ == "__main__":
    raise SystemExit(main())
