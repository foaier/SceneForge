"""制作原创 10 位灰阶 FFV1 样例，分别标明 SDR/PQ/HLG/未知传递特性。"""

import argparse
import hashlib
import json
from pathlib import Path
import struct
import subprocess


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--ffmpeg", type=Path, required=True)
    args = parser.parse_args()
    root = Path(__file__).resolve().parents[2] / "build/media-engine-avformat-probe/fixtures"
    root.mkdir(parents=True, exist_ok=True)
    manifest_path = root / "color-manifest.json"
    manifest = json.loads(manifest_path.read_text(encoding="utf-8")) if manifest_path.exists() else {}
    levels = [64, 128, 256, 384, 512, 640, 768, 940]
    row = b"".join(struct.pack("<H", levels[x // 80]) for x in range(640))
    pixels = row * 360 + struct.pack("<H", 512) * (640 * 360 // 2)
    for name, transfer, matrix, primaries in [("sdr", "bt709", "bt709", "bt709"),
                                             ("pq", "smpte2084", "bt2020nc", "bt2020"),
                                             ("hlg", "arib-std-b67", "bt2020nc", "bt2020"),
                                             ("unknown", "unknown", "unknown", "unknown")]:
        filename = f"color-tagged-{name}-10bit.mkv"
        destination = root / filename
        if destination.exists():
            if hashlib.sha256(destination.read_bytes()).hexdigest() != manifest.get(filename, {}).get("sha256"):
                raise ValueError(f"Unknown or modified color fixture: {filename}")
            continue
        command = [str(args.ffmpeg), "-nostdin", "-n", "-v", "error", "-f", "rawvideo", "-pix_fmt", "yuv420p10le",
                   "-s", "640x360", "-r", "25", "-i", "pipe:0", "-frames:v", "1", "-an",
                   "-vf", f"setparams=range=limited:color_primaries={primaries}:color_trc={transfer}:colorspace={matrix}",
                   "-c:v", "ffv1",
                   "-level", "3", "-threads", "1", "-color_range", "tv", "-colorspace", matrix,
                   "-color_primaries", primaries, "-color_trc", transfer, str(destination)]
        subprocess.run(command, input=pixels, check=True, timeout=30)
        # 编码器参数不保证最终容器保留标签；以实际流及解码帧复核，不能只相信生成命令。
        probe_command = [str(args.ffmpeg.with_name("ffprobe.exe")), "-v", "error", "-show_entries",
                         "stream=pix_fmt,color_space,color_transfer,color_primaries,color_range:"
                         "frame=pix_fmt,color_space,color_transfer,color_primaries,color_range", "-of", "json", str(destination)]
        probed = json.loads(subprocess.run(probe_command, check=True, capture_output=True, text=True).stdout)
        for metadata in probed["streams"] + probed["frames"]:
            expected_transfer = None if transfer == "unknown" else transfer
            if metadata.get("color_transfer") != expected_transfer:
                raise ValueError(f"Encoded transfer label did not survive: {name} -> {metadata}")
        manifest[filename] = {"sha256": hashlib.sha256(destination.read_bytes()).hexdigest(),
                              "rawSha256": hashlib.sha256(pixels).hexdigest(), "yCodes": levels,
                              "uCode": 512, "vCode": 512, "transfer": transfer, "matrix": matrix,
                              "primaries": primaries, "range": "limited", "command": command,
                              "probeCommand": probe_command, "probed": probed}
        manifest_path.write_text(json.dumps(manifest, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    print("verified four original 10-bit/color-metadata fixtures")


if __name__ == "__main__":
    main()
