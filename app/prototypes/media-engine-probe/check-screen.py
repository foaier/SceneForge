"""串行检查独立 Qt Quick 窗口；显式记录原型渲染配置、退出码和本次结果，不修改系统设置。"""

import argparse
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile


VARIANTS = {
    "default": {},
    "software": {"QT_QUICK_BACKEND": "software"},
    "warp": {"QSG_RHI_PREFER_SOFTWARE_RENDERER": "1"},
    "opengl": {"QSG_RHI_BACKEND": "opengl"},
    "no-vblank": {"QT_D3D_NO_VBLANK_THREAD": "1"},
    "no-vsync": {"QSG_NO_VSYNC": "1"},
    "no-frame-latency": {"QT_D3D_MAX_FRAME_LATENCY": "0"},
    "timer-updates": {"QT_D3D_NO_VBLANK_THREAD": "1", "QT_D3D_MAX_FRAME_LATENCY": "0"},
    "window-timer": {"SCENEFORGE_PROBE_WINDOW_TIMER": "1"},
    "no-flip": {"QT_D3D_NO_FLIP": "1"},
    "basic-no-vblank": {"QT_D3D_NO_VBLANK_THREAD": "1", "QSG_RENDER_LOOP": "basic"},
}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    build_root = Path(__file__).resolve().parents[2] / "build"
    parser.add_argument("--qt-bin", type=Path, required=True)
    parser.add_argument("--build", type=Path, default=build_root / "media-engine-avformat-probe")
    parser.add_argument("--mlt-build", type=Path, default=build_root / "media-mlt-plus")
    parser.add_argument("--ffmpeg-prefix", type=Path, required=True)
    parser.add_argument("--variant", choices=VARIANTS, default="default")
    parser.add_argument("--rate", type=int, choices=(24000, 30000, 60000), default=60000)
    parser.add_argument("--long", action="store_true", help="检查三十次镜头组合，约一分钟，保留独立结果")
    parser.add_argument("--quad", choices=("original", "proxy"), help="检查四路文件和暂停位置的原件/代理回切")
    parser.add_argument("--trace", action="store_true", help="只对本次进程记录 Qt 窗口更新及渲染循环日志")
    parser.add_argument("--require-all-frames", action="store_true", help="明确要求本次简单样例的全部帧进入绘制回调")
    args = parser.parse_args()
    if args.quad and args.rate != 60000:
        parser.error("four-view fixtures require --rate 60000")
    build = args.build.resolve()
    mlt = args.mlt_build.resolve() / "out"
    environment = os.environ.copy()
    # 配置只影响本次子进程，避免调用终端遗留实验变量改变比较条件。
    for key in ("QT_QUICK_BACKEND", "QSG_RENDER_LOOP", "QSG_RHI_BACKEND", "QSG_RHI_PREFER_SOFTWARE_RENDERER",
                "QT_D3D_NO_VBLANK_THREAD", "QT_D3D_NO_FLIP", "QSG_NO_VSYNC", "QT_LOGGING_TO_CONSOLE", "QT_SCALE_FACTOR",
                "QT_D3D_MAX_FRAME_LATENCY", "QT_LOGGING_RULES", "SCENEFORGE_PROBE_WINDOW_TIMER",
                "SCENEFORGE_PROBE_REQUIRE_ALL_FRAMES"):
        environment.pop(key, None)
    environment.update({
        "PATH": os.pathsep.join((str(mlt), str(args.ffmpeg_prefix.resolve() / "bin"),
                                 str(args.qt_bin.resolve()), environment.get("PATH", ""))),
        "MLT_REPOSITORY": str(mlt / "lib/mlt"), "MLT_DATA": str(mlt / "share/mlt"),
        "MLT_PROFILES_PATH": str(mlt / "share/mlt/profiles"), "QT_QPA_PLATFORM": "windows",
        "QSG_INFO": "1", "QT_FORCE_STDERR_LOGGING": "1", "QSG_RHI_DISABLE_DISK_CACHE": "1",
        **VARIANTS[args.variant],
    })
    if args.trace:
        environment["QT_LOGGING_RULES"] = ("qt.qpa.screen.updates=true;qt.scenegraph.renderloop=true;"
                                           "qt.scenegraph.time.renderloop=true")
    if args.require_all_frames:
        environment["SCENEFORGE_PROBE_REQUIRE_ALL_FRAMES"] = "1"
    label = f"screen-windows-{args.variant}-{f'quad-{args.quad}-' if args.quad else ''}{'long-' if args.long else ''}{args.rate}"
    # 每次使用唯一目录，失败、诊断和复测均保留自己的证据，不覆盖历史成功/失败。
    output = Path(tempfile.mkdtemp(prefix=label + "-", dir=build))
    previous = output / "result.json"
    mode = "--" + (("quad-" if args.quad == "original" else "proxy-") if args.quad else "")
    mode += "long-check" if args.long else "check"
    command = [str(build / "SceneForgeMediaScreenProbe.exe"), mode, str(args.rate), str(output)]
    timed_out = False
    try:
        completed = subprocess.run(command, cwd=build, env=environment, capture_output=True, text=True,
                                   encoding="utf-8", errors="replace", timeout=150 if args.long else 60)
    except subprocess.TimeoutExpired as error:
        timed_out = True
        completed = subprocess.CompletedProcess(command, -1,
            (error.stdout or b"").decode("utf-8", errors="replace"),
            (error.stderr or b"").decode("utf-8", errors="replace"))
    report = json.loads(previous.read_text(encoding="utf-8")) if previous.exists() else {}
    current = bool(report.get("runId"))
    successful = current and completed.returncode == 0 and report.get("passed") is True
    log = json.dumps({"command": command, "variant": args.variant, "overrides": VARIANTS[args.variant],
                      "trace": args.trace, "requireAllFrames": args.require_all_frames, "timedOut": timed_out,
                      "exitCode": completed.returncode, "currentRun": current}, ensure_ascii=False, indent=2)
    log += "\n" + completed.stdout + completed.stderr + json.dumps(report, ensure_ascii=False, indent=2) + "\n"
    output.with_suffix(".log").write_text(log, encoding="utf-8")
    print(json.dumps({"variant": args.variant, "passed": successful, "artifactDirectory": str(output),
                      "timedOut": timed_out, "report": report}, ensure_ascii=False))
    return 0 if successful else 1


if __name__ == "__main__":
    sys.exit(main())
