"""生成四个独立的 1080p H.264 原件及 360p 代理；仅写本原型的构建目录。"""

import argparse
import hashlib
import json
from pathlib import Path
import subprocess


def digest(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--ffmpeg", type=Path, required=True)
    args = parser.parse_args()
    root = Path(__file__).resolve().parents[2] / "build/media-engine-avformat-probe/fixtures"
    root.mkdir(parents=True, exist_ok=True)
    manifest_file = root / "quad-manifest.json"
    manifest = json.loads(manifest_file.read_text(encoding="utf-8")) if manifest_file.exists() else {}
    for track in range(4):
        original = root / f"quad-original-{track}.mp4"
        for proxy in (False, True):
            name = f"quad-{'proxy' if proxy else 'original'}-{track}.mp4"
            path = root / name
            if path.exists():
                if digest(path) != manifest.get(name, {}).get("sha256"):
                    raise ValueError(f"Existing fixture is unknown or changed: {name}")
                continue
            command = [str(args.ffmpeg), "-nostdin", "-n", "-v", "error"]
            if proxy:
                command += ["-i", str(original), "-vf", "scale=640:360:flags=neighbor"]
            else:
                expression = f"32+160*mod(floor((N+{128 * track})/pow(2,floor(X/192))),2)"
                command += ["-f", "lavfi", "-i", "nullsrc=size=1920x1080:rate=60000/1001,"
                            f"geq=lum='{expression}':cb=128:cr=128"]
            command += ["-frames:v", "90", "-an", "-c:v", "libopenh264", "-b:v", "4000k",
                        "-g", "30", "-threads", "1", "-pix_fmt", "yuv420p", "-color_range", "tv",
                        "-colorspace", "bt709", "-color_primaries", "bt709", "-color_trc", "bt709", str(path)]
            subprocess.run(command, check=True, timeout=120)
            manifest[name] = {"sha256": digest(path), "frames": 90, "rate": "60000/1001",
                              "size": "640x360" if proxy else "1920x1080", "track": track,
                              "source": original.name if proxy else "generated",
                              "originalSha256": digest(original), "command": command}
            manifest_file.write_text(json.dumps(manifest, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
            print(f"created {name}", flush=True)
    print("verified four originals and four frame-aligned proxies", flush=True)


if __name__ == "__main__":
    main()
