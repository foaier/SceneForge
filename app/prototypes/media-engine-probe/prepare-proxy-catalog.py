"""独立解码四路标记样例，登记可重开的原件/代理身份；不把任意同帧率文件当成代理。"""

import argparse
import hashlib
import json
import os
from pathlib import Path
import subprocess
import tempfile
import uuid


NAMESPACE = uuid.UUID("563d1f02-cfdd-4c08-9b7b-311cf8c61e50")
if not __debug__:
    raise RuntimeError("Proxy verification must run with Python assertions enabled")


def identity(value):
    return str(uuid.uuid5(NAMESPACE, value))


def digest(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def canonical(value):
    return json.dumps(value, sort_keys=True, ensure_ascii=False, separators=(",", ":")).encode("utf-8")


def inspect(ffmpeg, path, track, size):
    before = digest(path)
    probe = subprocess.run([str(ffmpeg.with_name("ffprobe.exe")), "-v", "error", "-show_streams", "-show_frames",
                            "-of", "json", str(path)], capture_output=True, check=True, timeout=30)
    value = json.loads(probe.stdout)
    streams, frames = value.get("streams", []), value.get("frames", [])
    assert len(streams) == 1 and len(frames) == 90, "expected one video stream and 90 actual frames"
    stream = streams[0]
    expected = {"codec_type": "video", "width": size[0], "height": size[1], "pix_fmt": "yuv420p",
                "time_base": "1/60000", "r_frame_rate": "60000/1001", "avg_frame_rate": "60000/1001",
                "color_range": "tv", "color_space": "bt709"}
    assert all(stream.get(key) == item for key, item in expected.items()), "unsupported stream/timing/color interpretation"
    pts = [frame.get("best_effort_timestamp") for frame in frames]
    assert pts == [index * 1001 for index in range(90)], "actual frame times are not one-to-one CFR from zero"
    assert all(frame.get("interlaced_frame") == 0 for frame in frames), "unsupported interlaced source"
    command = [str(ffmpeg), "-nostdin", "-v", "error", "-i", str(path), "-an", "-vf",
               "scale=10:1:flags=neighbor,format=gray", "-fps_mode", "passthrough", "-f", "rawvideo", "pipe:1"]
    decoded = subprocess.run(command, capture_output=True, check=True, timeout=30).stdout
    assert len(decoded) == 900, "decoded barcode frame count changed"
    for index in range(90):
        marker = sum((decoded[index * 10 + bit] > 128) << bit for bit in range(10))
        assert marker == index + 128 * track, f"wrong actual source/frame at {index}: marker {marker}"
    assert digest(path) == before, "source changed while deriving proxy correspondence"
    timing = {"frames": 90, "numerator": 60000, "denominator": 1001,
              "sha256": hashlib.sha256(canonical(pts)).hexdigest()}
    color = {"range": stream["color_range"], "matrix": stream["color_space"],
             "primaries": stream.get("color_primaries", "unknown"), "transfer": stream.get("color_transfer", "unknown")}
    file = {"name": path.name, "sha256": before, "bytes": path.stat().st_size, "width": size[0], "height": size[1], "color": color}
    return file, timing


def prepare(ffmpeg, root):
    fixture_manifest = json.loads((root / "quad-manifest.json").read_text(encoding="utf-8"))
    sources, tracks = [], []
    for track in range(4):
        original = root / f"quad-original-{track}.mp4"
        proxy = root / f"quad-proxy-{track}.mp4"
        for path in (original, proxy):
            assert digest(path) == fixture_manifest[path.name]["sha256"], "unknown or changed fixture"
        assert fixture_manifest[proxy.name]["originalSha256"] == digest(original), "proxy parent revision changed"
        original_file, original_time = inspect(ffmpeg, original, track, (1920, 1080))
        proxy_file, proxy_time = inspect(ffmpeg, proxy, track, (640, 360))
        assert proxy_time == original_time, "proxy frame mapping differs from original"
        assert proxy_file["color"] == original_file["color"], "proxy color tags differ; unknown stays unknown"
        source_id = identity(f"quad-source-{track}")
        source_revision = identity(source_id + original_file["sha256"])
        proxy_id = identity(source_id + "360p-recipe-v1")
        sources.append({"id": source_id, "revision": source_revision, "file": original_file, "timing": original_time,
                        "proxy": {"id": proxy_id, "revision": identity(proxy_id + proxy_file["sha256"]),
                                  "sourceId": source_id, "sourceRevision": source_revision,
                                  "timingSha256": original_time["sha256"], "file": proxy_file}})
        tracks.append(source_id)
    payload = {"schema": 1, "id": identity("quad-proxy-catalog-v1"), "mapping": "quad-marker-cfr-1to1-v1",
               "sources": sources, "tracks": tracks}
    payload["revision"] = identity(hashlib.sha256(canonical(payload)).hexdigest())
    return payload


def publish(path, payload):
    if path.exists():
        assert json.loads(path.read_text(encoding="utf-8")) == payload, "existing catalog differs; preserve it for review"
        return
    descriptor, staging = tempfile.mkstemp(prefix=".proxy-catalog-", dir=path.parent)
    staging = Path(staging)
    try:
        with os.fdopen(descriptor, "w", encoding="utf-8", newline="\n") as stream:
            json.dump(payload, stream, ensure_ascii=False, indent=2)
            stream.write("\n")
            stream.flush()
            os.fsync(stream.fileno())
        # 同卷链接发布，不覆盖已有清单；失败仅清理本次创建的暂存文件。
        os.link(staging, path)
    finally:
        staging.unlink()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--ffmpeg", type=Path, required=True)
    parser.add_argument("--fixtures", type=Path, default=Path(__file__).resolve().parents[2] / "build/media-engine-avformat-probe/fixtures")
    args = parser.parse_args()
    root = args.fixtures.resolve()
    payload = prepare(args.ffmpeg.resolve(), root)
    target = root / "quad-proxy-catalog.json"
    publish(target, payload)
    print(json.dumps({"passed": True, "catalog": str(target), "revision": payload["revision"],
                      "sources": len(payload["sources"]), "actualFramesVerified": 720}, ensure_ascii=False))


if __name__ == "__main__":
    main()
