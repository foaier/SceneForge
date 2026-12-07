"""将已通过数值验证的帧送入真实 Qt Quick 窗口，核验实际绘制色块。"""

import argparse
import json
import os
from pathlib import Path
import subprocess
import tempfile

from colordisplayfixtures import digest


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--source", type=Path, required=True, help="已通过 mixed 色彩检查的唯一证据目录")
    parser.add_argument("--build", type=Path, required=True)
    parser.add_argument("--qt-bin", type=Path, required=True)
    parser.add_argument("--mlt-build", type=Path, required=True)
    parser.add_argument("--scale", choices=("1", "1.5"), required=True)
    args = parser.parse_args()
    root = Path(tempfile.mkdtemp(prefix="color-window-" + args.scale + "-", dir=args.build.resolve()))
    result = {"status": "failed", "source": str(args.source.resolve()), "scale": args.scale, "directory": str(root)}
    source = json.loads((args.source / "result.json").read_text(encoding="utf-8"))
    if source.get("status") != "passed" or source.get("kind") != "mixed" or not source.get("sourcesUnchanged"):
        raise ValueError("Window validation requires passed mixed display evidence")
    expected = {}
    for kind in ("sdr", "pq", "hlg", "sequence", "blend"):
        name = kind + "-sequential.rgba64"
        path = args.source / name
        value = source.get("outputDigests", {}).get(name)
        if not value or path.is_symlink() or not path.is_file() or digest(path) != value:
            raise ValueError("Verified display output has changed: " + name)
        expected[name] = value
    environment = os.environ.copy()
    for key in ("QT_QUICK_BACKEND", "QSG_RENDER_LOOP", "QSG_RHI_BACKEND", "QSG_RHI_PREFER_SOFTWARE_RENDERER",
                "QT_D3D_NO_VBLANK_THREAD", "QT_D3D_NO_FLIP", "QSG_NO_VSYNC", "QT_D3D_MAX_FRAME_LATENCY"):
        environment.pop(key, None)
    environment.update({"QT_QPA_PLATFORM": "windows", "QT_SCALE_FACTOR": args.scale, "QSG_INFO": "1",
                        "QT_FORCE_STDERR_LOGGING": "1", "QSG_RHI_DISABLE_DISK_CACHE": "1"})
    environment["PATH"] = os.pathsep.join((str(args.qt_bin.resolve()), str((args.mlt_build / "out").resolve()),
                                           environment.get("PATH", "")))
    command = [str((args.build / "SceneForgeColorDisplayScreen.exe").resolve()), str(args.source.resolve()), str(root)]
    result["command"] = command
    result["inputDigests"] = expected
    try:
        with (root / "window.log").open("wb") as log:
            process = subprocess.run(command, env=environment, stdout=log, stderr=subprocess.STDOUT, timeout=55)
        result["exitCode"] = process.returncode
        if process.returncode != 0:
            raise ValueError("Color window failed; see window.log")
        window = json.loads((root / "result.json").read_text(encoding="utf-8"))
        if window.get("status") != "passed" or len(window.get("captures", [])) != 60:
            raise ValueError("Incomplete window evidence")
        if any(capture["scale"] != float(args.scale) for capture in window["captures"]):
            raise ValueError("Effective device pixel ratio differs from requested scale")
        result["status"] = "passed"
        result["frames"] = 60
        result["screenshots"] = 15
        result["maxError8Bit"] = max(capture["maxError8Bit"] for capture in window["captures"])
    except Exception as error:
        result["error"] = str(error)
    finally:
        result["inputsUnchanged"] = all(digest(args.source / name) == value for name, value in expected.items())
        if not result["inputsUnchanged"]:
            result.update(status="failed", error="Input display pixels changed during window test")
        (root / "verification.json").write_text(json.dumps(result, indent=2) + "\n", encoding="utf-8")
        print(json.dumps(result, indent=2), flush=True)
    return 0 if result["status"] == "passed" else 1


if __name__ == "__main__":
    raise SystemExit(main())
