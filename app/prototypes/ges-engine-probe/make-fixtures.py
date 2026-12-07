"""生成八条高对比灰阶编码的原创素材，以实际帧身份区分定位与色彩差异。"""

import argparse
import hashlib
import json
from pathlib import Path
import subprocess


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--ffmpeg", type=Path, required=True)
    args = parser.parse_args()
    root = Path(__file__).resolve().parents[2] / "build/media-engine-avformat-probe/fixtures"
    root.mkdir(parents=True, exist_ok=True)
    record_path = root / "seek-markers-manifest.json"
    records = json.loads(record_path.read_text(encoding="utf-8")) if record_path.exists() else {}
    for source in range(2):
        for suffix in ("mkv", "mp4"):
            name = f"定位标记 {source}.{suffix}"
            output = root / name
            if output.exists():
                if hashlib.sha256(output.read_bytes()).hexdigest() != records.get(name, {}).get("sha256"):
                    raise ValueError(f"Existing fixture has changed or is unregistered: {name}")
                continue
            marker = f"32+160*mod(floor((N+{source}*128)/pow(2,floor(X/80))),2)"
            command = [str(args.ffmpeg), "-nostdin", "-n", "-v", "error"]
            if suffix == "mkv":
                command += ["-f", "lavfi", "-i",
                            f"nullsrc=size=640x360:rate=25,geq=lum='{marker}':cb=128:cr=128",
                            "-frames:v", "75", "-an", "-c:v", "ffv1", "-level", "3"]
            else:
                command += ["-i", str(root / f"定位标记 {source}.mkv"), "-an", "-c:v", "libopenh264",
                            "-b:v", "2000k", "-g", "25"]
            command += ["-threads", "1", "-pix_fmt", "yuv420p", "-color_range", "tv", "-colorspace", "bt709",
                        "-color_primaries", "bt709", "-color_trc", "bt709", str(output)]
            subprocess.run(command, check=True, timeout=30)
            # 每帧先由独立 FFmpeg 解码核对位标记；不把编码命令当成真实文件正确的证据。
            decode = [str(args.ffmpeg), "-nostdin", "-v", "error", "-i", str(output),
                      "-an", "-pix_fmt", "yuv420p", "-f", "rawvideo", "pipe:1"]
            pixels = subprocess.run(decode, check=True, capture_output=True, timeout=30).stdout
            frame_bytes = 640 * 360 * 3 // 2
            if len(pixels) != 75 * frame_bytes:
                raise ValueError("Independent marker decoding changed the frame count")
            for frame in range(75):
                for bit in range(8):
                    value = pixels[frame * frame_bytes + 180 * 640 + bit * 80 + 40]
                    expected = 32 + 160 * (((source * 128 + frame) >> bit) & 1)
                    if abs(value - expected) > 2:
                        raise ValueError(f"Encoded marker identity changed: {name}, frame={frame}, bit={bit}")
            records[name] = {"sha256": hashlib.sha256(output.read_bytes()).hexdigest(), "source": source,
                             "frames": 75, "rate": "25/1", "marker": marker, "command": command,
                             "independentDecodeCommand": decode, "independentFramesVerified": 75}
            record_path.write_text(json.dumps(records, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    primary_records = json.loads((root / "manifest.json").read_text(encoding="utf-8"))
    for source in range(2):
        for suffix in ("mkv", "mp4"):
            source_name = f"素材 {source}.{suffix}"
            source_path = root / source_name
            source_digest = hashlib.sha256(source_path.read_bytes()).hexdigest()
            if source_digest != primary_records[source_name]["sha256"]:
                raise ValueError("Shared source changed before independent YUV decoding")
            name = f"decoder-yuv-{suffix}-{source}.reference"
            output = root / name
            if output.exists():
                known = records.get(name, {})
                if (hashlib.sha256(output.read_bytes()).hexdigest() != known.get("sha256")
                        or source_digest != known.get("sourceSha256")):
                    raise ValueError("Stored raw reference or its source changed")
                continue
            command = [str(args.ffmpeg), "-nostdin", "-v", "error", "-i", str(source_path),
                       "-an", "-pix_fmt", "yuv420p", "-f", "rawvideo", "pipe:1"]
            pixels = subprocess.run(command, check=True, capture_output=True, timeout=30).stdout
            frame_bytes = 640 * 360 * 3 // 2
            if len(pixels) != 75 * frame_bytes:
                raise ValueError("Independent shared-source decoding changed the frame count")
            offsets = [180 * 640 + 320, 640 * 360 + 90 * 320 + 160, 640 * 360 * 5 // 4 + 90 * 320 + 160]
            output.write_text("".join(" ".join(str(pixels[frame * frame_bytes + offset]) for offset in offsets)
                                      + "\n" for frame in range(75)), encoding="ascii", newline="\n")
            records[name] = {"sha256": hashlib.sha256(output.read_bytes()).hexdigest(),
                             "source": source_name, "sourceSha256": source_digest, "command": command}
            record_path.write_text(json.dumps(records, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    print("verified four original marker files, independent frame identities and shared-source YUV references")


if __name__ == "__main__":
    main()
