"""用实际错误代理验证关联登记的拒绝路径，并保留本次独立证据目录。"""

import argparse
import importlib.util
import json
from pathlib import Path
import subprocess
import tempfile

if not __debug__:
    raise RuntimeError("Proxy verification must run with Python assertions enabled")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--ffmpeg", type=Path, required=True)
    parser.add_argument("--build", type=Path, required=True)
    args = parser.parse_args()
    spec = importlib.util.spec_from_file_location("proxy_catalog_preparation", Path(__file__).with_name("prepare-proxy-catalog.py"))
    preparation = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(preparation)
    build, ffmpeg = args.build.resolve(), args.ffmpeg.resolve()
    fixtures = build / "fixtures"
    output = Path(tempfile.mkdtemp(prefix="proxy-catalog-evidence-", dir=build))
    report = {"passed": False, "checks": [], "commands": [], "sourceHashes": {}}
    try:
        files = list(fixtures.glob("quad-*.mp4")) + [fixtures / "quad-proxy-catalog.json"]
        before = {path.name: preparation.digest(path) for path in files}
        report["sourceHashes"] = before
        payload = preparation.prepare(ffmpeg, fixtures)
        preparation.publish(output / "reopened-catalog.json", payload)
        preserved = (output / "reopened-catalog.json").read_bytes()
        preparation.publish(output / "reopened-catalog.json", payload)
        assert (output / "reopened-catalog.json").read_bytes() == preserved, "same registration rewrote persisted identity"
        report["checks"].append({"name": "720 actual source/proxy frames and idempotent registration", "passed": True})

        def reject(name, action, expected):
            try:
                action()
            except AssertionError as error:
                assert expected in str(error), f"unexpected rejection for {name}: {error}"
                report["checks"].append({"name": name, "passed": True, "reason": str(error)})
            else:
                raise AssertionError(f"negative control accepted: {name}")

        reject("same geometry/timing but another source", lambda: preparation.inspect(
            ffmpeg, fixtures / "quad-proxy-1.mp4", 0, (640, 360)), "wrong actual source/frame")
        for name, filters, expected in (
            ("shifted-frames", "trim=start_frame=1,setpts=PTS-STARTPTS,tpad=stop_mode=clone:stop=1", "wrong actual source/frame"),
            ("different-rate", "fps=30", "expected one video stream and 90 actual frames"),
            ("time-gap", "setpts='PTS+if(gte(N,45),1001,0)'", "stream/timing/color"),
        ):
            target = output / (name + ".mp4")
            command = [str(ffmpeg), "-nostdin", "-n", "-v", "error", "-i", str(fixtures / "quad-proxy-0.mp4"),
                       "-an", "-vf", filters, "-fps_mode", "passthrough", "-c:v", "libopenh264", "-b:v", "4000k",
                       "-g", "30", "-threads", "1", "-pix_fmt", "yuv420p", "-color_range", "tv", "-colorspace", "bt709", str(target)]
            subprocess.run(command, capture_output=True, check=True, timeout=30)
            report["commands"].append(command)
            reject(name, lambda: preparation.inspect(ffmpeg, target, 0, (640, 360)), expected)
        changed = {**payload, "revision": preparation.identity("not-the-same-registration")}
        reject("preserve existing different registration", lambda: preparation.publish(output / "reopened-catalog.json", changed),
               "existing catalog differs")
        assert (output / "reopened-catalog.json").read_bytes() == preserved
        assert {path.name: preparation.digest(path) for path in files} == before, "source assets or registered catalog changed"
        report["catalogRevision"] = payload["revision"]
        report["passed"] = True
    except Exception as error:
        report["error"] = str(error)
    finally:
        (output / "result.json").write_text(json.dumps(report, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
        print(json.dumps({"passed": report["passed"], "directory": str(output), "checks": report["checks"],
                          "error": report.get("error", "")}, ensure_ascii=False))
    return 0 if report["passed"] else 1


if __name__ == "__main__":
    raise SystemExit(main())
