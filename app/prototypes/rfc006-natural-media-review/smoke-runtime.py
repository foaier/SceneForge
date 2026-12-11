"""Decode an existing review output with the staged runtime on this host."""

import argparse
from datetime import datetime, timezone
import hashlib
import json
import os
from pathlib import Path
import struct
import subprocess
import time


def sha256(path):
    value = hashlib.sha256()
    with path.open("rb") as source:
        for block in iter(lambda: source.read(1024 * 1024), b""):
            value.update(block)
    return value.hexdigest()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("bundle", "input", "output"):
        parser.add_argument("--" + name, type=Path, required=True)
    args = parser.parse_args()
    bundle, source, output = (p.resolve() for p in (args.bundle, args.input, args.output))
    output.mkdir(parents=True, exist_ok=False)
    report = {"status": "failed", "createdAt": datetime.now(timezone.utc).isoformat(),
              "scope": "staged probe, frame extraction and full FFmpeg decode on the development host",
              "cleanMachinePassed": False, "releaseLicenseApproved": False, "runs": []}
    system = Path(os.environ["SystemRoot"]) / "System32"
    base_env = {k: os.environ[k] for k in ("SystemRoot", "WINDIR", "TEMP", "TMP") if k in os.environ}

    def run(binary, arguments, name):
        environment = dict(base_env)
        environment["PATH"] = os.pathsep.join((str(binary.parent), str(system), str(system.parent)))
        started = time.monotonic()
        result = subprocess.run([str(binary)] + arguments, env=environment, cwd=output,
                                capture_output=True, timeout=180)
        (output / (name + ".stdout.txt")).write_bytes(result.stdout)
        (output / (name + ".stderr.txt")).write_bytes(result.stderr)
        report["runs"].append({"name": name, "binary": str(binary), "sha256": sha256(binary),
                               "arguments": arguments, "exitCode": result.returncode,
                               "seconds": round(time.monotonic() - started, 3)})
        if result.returncode:
            raise ValueError(name + " failed; see stdout/stderr")
        return result.stdout

    def request(name, value):
        path = output / (name + ".json")
        path.write_text(json.dumps(value), encoding="utf-8")
        return str(path)

    try:
        before = sha256(source)
        report["source"] = {"path": str(source), "sha256": before, "bytes": source.stat().st_size}
        value = {"formatVersion": 1, "path": str(source), "sha256": before,
                 "fileSize": source.stat().st_size, "streamIndex": 0,
                 "timeoutMilliseconds": 120000, "trimAudioPadding": False}
        worker = bundle / "media-probe/SceneForgeMediaProbeWorker.exe"
        path = request("probe-request", value)
        inventory = json.loads(run(worker, ["--inspect-streams", path], "inventory"))
        if inventory.get("ok") is not True:
            raise ValueError("Inventory returned failure")
        probe = json.loads(run(worker, [path], "probe"))
        if probe.get("ok") is not True:
            raise ValueError("Probe returned failure")
        frame_value = dict(value, expectedProbe=probe["probe"], maximumBytes=512 * 1024 * 1024, frameIndex=0)
        frame = json.loads(run(worker, ["--extract-frame", request("frame-request", frame_value)], "frame"))
        if frame.get("ok") is not True:
            raise ValueError("Frame extraction returned failure")
        png = output / "frame.png"
        with png.open("rb") as image:
            header = image.read(24)
        if header[:8] != b"\x89PNG\r\n\x1a\n":
            raise ValueError("Output is not PNG")
        width, height = struct.unpack(">II", header[16:24])
        if (width, height) != (frame["frame"]["width"], frame["frame"]["height"]) or min(width, height) <= 0:
            raise ValueError("Decoded PNG dimensions differ from receipt")
        if sha256(png) != frame["frame"]["sha256"]:
            raise ValueError("Decoded PNG hash differs from receipt")
        run(bundle / "media-processing/ffmpeg.exe",
            ["-v", "error", "-xerror", "-i", str(source), "-map", "0:v:0", "-map", "0:a:0", "-f", "null", "-"],
            "full-decode")
        report["sourceUnchanged"] = sha256(source) == before
        if not report["sourceUnchanged"]:
            raise ValueError("Source changed")
        report["frame"] = {"width": width, "height": height, "sha256": sha256(png)}
        report["status"] = "passed-local-staged-decode"
    except Exception as error:
        report["error"] = str(error)
    finally:
        (output / "manifest.json").write_text(json.dumps(report, ensure_ascii=False, indent=2), encoding="utf-8")
        print(json.dumps({k: report.get(k) for k in ("status", "error", "sourceUnchanged", "frame")}, ensure_ascii=False))
    return 0 if report["status"] == "passed-local-staged-decode" else 1


if __name__ == "__main__":
    raise SystemExit(main())
