"""有界测量 Windows 输出的垂直同步等待；成功只表示测量完成，不代表显示通过。"""

import argparse
import json
import os
from pathlib import Path
import subprocess
import tempfile


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--qt-bin", type=Path, required=True)
    parser.add_argument("--build", type=Path,
                        default=Path(__file__).resolve().parents[2] / "build/media-engine-avformat-probe")
    args = parser.parse_args()
    build = args.build.resolve()
    run = Path(tempfile.mkdtemp(prefix="dxgi-waits-", dir=build))
    environment = os.environ.copy()
    environment["PATH"] = str(args.qt_bin.resolve()) + os.pathsep + environment.get("PATH", "")
    command = [str(build / "SceneForgeDxgiProbe.exe"), str(run / "result.json")]
    report = {"status": "running", "command": command, "timeoutSeconds": 20}
    receipt = run / "runner.json"

    def save():
        receipt.write_text(json.dumps(report, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")

    save()
    try:
        # 系统等待本身没有取消接口；仅终止本次独立测量进程，不触碰应用或显示设置。
        completed = subprocess.run(command, env=environment, cwd=build, capture_output=True, timeout=20)
        (run / "stdout.log").write_bytes(completed.stdout)
        (run / "stderr.log").write_bytes(completed.stderr)
        report["exitCode"] = completed.returncode
        completed.check_returncode()
        result = json.loads((run / "result.json").read_text(encoding="utf-8"))
        if result.get("status") != "measured" or not result.get("adapters"):
            raise ValueError("DXGI measurement is incomplete")
        for adapter in result["adapters"]:
            for output in adapter["outputs"]:
                if len(output.get("samples", [])) != 32 or sum(output[key] for key in
                        ("wouldNotifyQt", "failedWaits", "tooFastWaits")) != 32:
                    raise ValueError("Output measurement did not record all wait outcomes")
        report["status"] = "measured"
    except subprocess.TimeoutExpired as error:
        (run / "stdout.log").write_bytes(error.stdout or b"")
        (run / "stderr.log").write_bytes(error.stderr or b"")
        report.update(status="timed_out", error="Independent measurement exceeded 20 seconds")
    except Exception as error:
        report.update(status="failed", error=str(error))
    save()
    print(json.dumps({"status": report["status"], "artifactDirectory": str(run)}, ensure_ascii=False))
    if report["status"] != "measured":
        raise SystemExit(1)


if __name__ == "__main__":
    main()
