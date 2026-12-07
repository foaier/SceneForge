"""生成原创 FFV1/H.264/PCM 样例；FFmpeg 命令行只用于测试资料，不是产品时间线。"""

import argparse
import hashlib
import json
import math
from pathlib import Path
import struct
import subprocess
import wave


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--ffmpeg", type=Path, required=True)
    args = parser.parse_args()
    root = Path(__file__).resolve().parents[2] / "build/media-engine-avformat-probe/fixtures"
    root.mkdir(parents=True, exist_ok=True)
    manifest_file = root / "manifest.json"
    manifest = json.loads(manifest_file.read_text(encoding="utf-8")) if manifest_file.exists() else {}
    version = subprocess.run([str(args.ffmpeg), "-version"], check=True, capture_output=True, text=True).stdout
    (root / "ffmpeg-version.txt").write_text(version, encoding="utf-8")
    def existing(name):
        path = root / name
        if not path.exists():
            return False
        if hashlib.sha256(path.read_bytes()).hexdigest() != manifest.get(name, {}).get("sha256"):
            raise ValueError(f"Existing fixture has unknown origin or changed: {name}")
        return True

    def record(name, information):
        manifest[name] = {"sha256": hashlib.sha256((root / name).read_bytes()).hexdigest(), **information}
        manifest_file.write_text(json.dumps(manifest, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")

    for index in range(4):
        name = f"素材 {index}.mkv"
        path = root / name
        if existing(name):
            continue
        level = 32 + index * 32
        command = [str(args.ffmpeg), "-nostdin", "-n", "-v", "error", "-f", "lavfi",
                   "-i", f"nullsrc=size=640x360:rate=25,geq=lum='{level}+N':cb=128:cr=128",
                   "-frames:v", "75", "-an", "-c:v", "ffv1", "-level", "3", "-threads", "1",
                   "-pix_fmt", "yuv420p", "-color_range", "tv", "-colorspace", "bt709",
                   "-color_primaries", "bt709", "-color_trc", "bt709", str(path)]
        subprocess.run(command, check=True)
        record(name, {"frames": 75,
                          "rate": "25/1", "size": "640x360", "format": "FFV1/yuv420p/Matroska",
                          "expectedLuma": f"{level}+source_frame", "command": command})
        # 每项完成立即登记，后续失败可保留已完成的原创样例。
    for index in range(4):
        name = f"素材 {index}.mp4"
        if existing(name):
            continue
        command = [str(args.ffmpeg), "-nostdin", "-n", "-v", "error", "-i", str(root / f"素材 {index}.mkv"),
                   "-an", "-c:v", "libopenh264", "-b:v", "2000k", "-g", "25", "-threads", "1",
                   "-pix_fmt", "yuv420p", str(root / name)]
        subprocess.run(command, check=True)
        record(name, {"frames": 75, "rate": "25/1", "format": "H.264/MP4", "command": command})
    for name, frequency, level in [("dialogue.wav", 440, -12), ("music.wav", 660, -18)]:
        if existing(name):
            continue
        with wave.open(str(root / name), "wb") as output:
            output.setparams((2, 2, 48000, 48000, "NONE", "not compressed"))
            samples = [round(32768 * 10 ** (level / 20) * math.sin(2 * math.pi * frequency * i / 48000))
                       for i in range(48000)]
            output.writeframes(b"".join(struct.pack("<hh", value, value) for value in samples))
        record(name, {"frames": 48000, "rate": 48000, "channels": 2, "format": "s16le/RIFF WAV",
                      "frequency": frequency, "levelDb": level})
    for index in range(4):
        name = f"h264-{index}.reference"
        if existing(name):
            continue
        # 有损编码后的实际像素作为参考，不把压缩量化差异误报成镜头定位错误。
        command = [str(args.ffmpeg), "-nostdin", "-v", "error", "-i", str(root / f"素材 {index}.mp4"),
                   "-frames:v", "75", "-an", "-pix_fmt", "yuv420p", "-f", "rawvideo", "pipe:1"]
        decoded = subprocess.run(command, check=True, capture_output=True).stdout
        frame_bytes = 640 * 360 * 3 // 2
        if len(decoded) != frame_bytes * 75:
            raise ValueError("Independent H.264 reference length mismatch")
        lines = []
        for frame in range(75):
            start = frame * frame_bytes
            y = decoded[start + 180 * 640 + 320]
            u = decoded[start + 640 * 360 + 90 * 320 + 160]
            v = decoded[start + 640 * 360 * 5 // 4 + 90 * 320 + 160]
            lines.append(f"{y} {u} {v}\n")
        (root / name).write_text("".join(lines), encoding="ascii", newline="\n")
        record(name, {"frames": 75, "source": f"素材 {index}.mp4", "command": command})
    for name in ("dialogue", "music"):
        long_name = f"{name}-460s.wav"
        if existing(long_name):
            continue
        with wave.open(str(root / f"{name}.wav"), "rb") as source:
            one_second = source.readframes(48000)
        with wave.open(str(root / long_name), "wb") as output:
            output.setparams((2, 2, 48000, 48000 * 460, "NONE", "not compressed"))
            for _ in range(460):
                output.writeframesraw(one_second)
        record(long_name, {"frames": 48000 * 460, "rate": 48000, "channels": 2,
                           "format": "s16le/RIFF WAV", "source": f"{name}.wav", "repeatSeconds": 460})
    for suffix in ("mkv", "mp4"):
        for index in range(4):
            name = f"rgba-accurate-{suffix}-{index}.reference"
            if existing(name):
                continue
            # 与固定 MLT common.c 的同尺寸 YUV→RGB 参数一致，保留原先默认参数的失败参考。
            command = [str(args.ffmpeg), "-nostdin", "-v", "error", "-i", str(root / f"素材 {index}.{suffix}"),
                       "-frames:v", "75", "-an", "-sws_flags", "neighbor+accurate_rnd+full_chroma_int",
                       "-pix_fmt", "rgba", "-f", "rawvideo", "pipe:1"]
            decoded = subprocess.run(command, check=True, capture_output=True).stdout
            frame_bytes = 640 * 360 * 4
            if len(decoded) != frame_bytes * 75:
                raise ValueError("Independent RGBA reference length mismatch")
            lines = []
            for frame in range(75):
                start = frame * frame_bytes + (180 * 640 + 320) * 4
                lines.append(" ".join(str(value) for value in decoded[start:start+4]) + "\n")
            (root / name).write_text("".join(lines), encoding="ascii", newline="\n")
            record(name, {"frames": 75, "source": f"素材 {index}.{suffix}", "command": command})
    for numerator in (24000, 30000, 60000):
        for index in range(2):
            name = f"clock-markers-{numerator}-{index}.mkv"
            if existing(name):
                continue
            # 八个灰阶区域编码源身份与帧号，避免相邻帧只差一级灰度被转换舍入掩盖。
            marker = f"32+160*mod(floor((N+{index}*128)/pow(2,floor(X/80))),2)"
            command = [str(args.ffmpeg), "-nostdin", "-n", "-v", "error", "-f", "lavfi",
                       "-i", f"nullsrc=size=640x360:rate={numerator}/1001,geq=lum='{marker}':cb=128:cr=128",
                       "-frames:v", "90", "-an", "-c:v", "ffv1", "-level", "3", "-threads", "1",
                       "-pix_fmt", "yuv420p", "-color_range", "tv", "-colorspace", "bt709",
                       "-color_primaries", "bt709", "-color_trc", "bt709", str(root / name)]
            subprocess.run(command, check=True)
            record(name, {"frames": 90, "rate": f"{numerator}/1001", "size": "640x360",
                          "format": "FFV1/yuv420p/Matroska", "expectedLuma": marker,
                          "command": command})
    print("Original video, PCM and independent decoding references verified; no user media accessed.")


if __name__ == "__main__":
    main()
