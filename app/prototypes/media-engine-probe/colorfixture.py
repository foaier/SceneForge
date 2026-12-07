"""生成原创彩色十位测试素材；所有像素由独立整数公式定义。"""

import hashlib
import json
from pathlib import Path
import struct
import subprocess


WIDTH, HEIGHT, SOURCE_FRAMES = 640, 360, 18
FRAME_BYTES = WIDTH * HEIGHT * 3
COLOR_TAGS = {
    "sdr": {"color_space": "bt709", "color_transfer": "bt709", "color_primaries": "bt709"},
    "pq": {"color_space": "bt2020nc", "color_transfer": "smpte2084", "color_primaries": "bt2020"},
    "hlg": {"color_space": "bt2020nc", "color_transfer": "arib-std-b67", "color_primaries": "bt2020"},
}


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def source_frame(source, position):
    # 色块含非零低两位、不同 U/V、上下变化和逐帧身份，灰阶或八位降级无法蒙混通过。
    planes = []
    for plane, (width, height) in enumerate(((WIDTH, HEIGHT), (WIDTH // 2, HEIGHT // 2),
                                            (WIDTH // 2, HEIGHT // 2))):
        rows = []
        for y in range(4):
            values = []
            for x in range(8):
                if plane == 0:
                    value = 64 + (x * 89 + y * 31 + source * 47 + position * 5) % 877
                elif plane == 1:
                    value = 64 + (x * 113 + y * 79 + source * 137 + position * 7) % 897
                else:
                    value = 64 + (x * 67 + y * 127 + source * 179 + position * 11) % 897
                values.append(struct.pack("<H", value) * (width // 8))
            rows.append(b"".join(values) * (height // 4))
        planes.append(b"".join(rows))
    return b"".join(planes)


def run_command(command, *, input_data=None):
    result = subprocess.run([str(value) for value in command], input=input_data,
                            capture_output=True, check=False, timeout=25)
    if result.returncode != 0:
        raise RuntimeError(f"Command exited {result.returncode}: {command}\n"
                           + result.stderr.decode("utf-8", errors="replace"))
    return result.stdout


def metadata(ffmpeg, path):
    return json.loads(run_command([ffmpeg.with_name("ffprobe.exe"), "-v", "error", "-show_entries",
        "stream=codec_type,codec_name,width,height,pix_fmt,color_space,color_transfer,color_primaries,"
        "color_range,avg_frame_rate:frame=width,height,pix_fmt,color_space,color_transfer,color_primaries,"
        "color_range,best_effort_timestamp_time,interlaced_frame", "-of", "json", path]))


def decode(ffmpeg, path):
    return run_command([ffmpeg, "-nostdin", "-v", "error", "-xerror", "-i", path, "-map", "0:v:0",
                        "-fps_mode", "passthrough", "-f", "rawvideo", "-pix_fmt", "yuv420p10le", "pipe:1"])


def make_source(ffmpeg, root, name, source):
    tags = COLOR_TAGS[name]
    path = root / f"input-{source}.mkv"
    pixels = b"".join(source_frame(source, frame) for frame in range(SOURCE_FRAMES))
    command = [str(ffmpeg), "-nostdin", "-n", "-v", "error", "-f", "rawvideo", "-pix_fmt", "yuv420p10le",
        "-s", f"{WIDTH}x{HEIGHT}", "-r", "25", "-i", "pipe:0", "-frames:v", str(SOURCE_FRAMES), "-an",
        "-vf", "setparams=range=limited:color_primaries=" + tags["color_primaries"]
        + ":color_trc=" + tags["color_transfer"] + ":colorspace=" + tags["color_space"],
        "-c:v", "ffv1", "-level", "3", "-threads", "1", "-color_range", "tv",
        "-colorspace", tags["color_space"], "-color_primaries", tags["color_primaries"],
        "-color_trc", tags["color_transfer"], str(path)]
    run_command(command, input_data=pixels)
    return {"file": str(path), "sha256": digest(path), "rawSha256": hashlib.sha256(pixels).hexdigest(),
            "command": command}
