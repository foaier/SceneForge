"""Run a staged SceneForge Windows GUI startup/shutdown smoke and audit QML errors."""

import argparse
import ctypes
import hashlib
import json
import os
from pathlib import Path
import queue
import subprocess
import sys
import threading
import time
from datetime import datetime, timezone


def sha256(path):
    digest = hashlib.sha256()
    with path.open("rb") as source:
        for block in iter(lambda: source.read(1024 * 1024), b""):
            digest.update(block)
    return digest.hexdigest()


def post_close_to_process_windows(process_id):
    user32 = ctypes.WinDLL("user32", use_last_error=True)
    callback_type = ctypes.WINFUNCTYPE(ctypes.c_bool, ctypes.c_void_p, ctypes.c_void_p)
    user32.EnumWindows.argtypes = [callback_type, ctypes.c_void_p]
    user32.GetWindowThreadProcessId.argtypes = [ctypes.c_void_p, ctypes.POINTER(ctypes.c_ulong)]
    user32.IsWindowVisible.argtypes = [ctypes.c_void_p]
    user32.PostMessageW.argtypes = [ctypes.c_void_p, ctypes.c_uint, ctypes.c_void_p, ctypes.c_void_p]
    windows = []

    def visit(hwnd, _):
        owner = ctypes.c_ulong()
        user32.GetWindowThreadProcessId(hwnd, ctypes.byref(owner))
        if owner.value == process_id:
            windows.append({"visible": bool(user32.IsWindowVisible(hwnd))})
            user32.PostMessageW(hwnd, 0x0010, None, None)  # WM_CLOSE
        return True

    user32.EnumWindows(callback_type(visit), None)
    return windows


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--executable", required=True, type=Path)
    parser.add_argument("--working-directory", required=True, type=Path)
    parser.add_argument("--output", required=True, type=Path)
    parser.add_argument("--warmup-seconds", type=float, default=5.0)
    parser.add_argument("--shutdown-timeout-seconds", type=float, default=10.0)
    args = parser.parse_args()

    if os.name != "nt":
        parser.error("This smoke uses the Windows QPA platform and Win32 WM_CLOSE.")
    executable = args.executable.resolve()
    working_directory = args.working_directory.resolve()
    output = args.output.resolve()
    if not executable.is_file() or not working_directory.is_dir():
        parser.error("The executable and working directory must exist.")
    if args.warmup_seconds <= 0 or args.shutdown_timeout_seconds <= 0:
        parser.error("Warm-up and shutdown timeout values must be positive.")
    if output.exists():
        parser.error("Output directory already exists; choose a new evidence directory.")
    output.mkdir(parents=True)

    environment = os.environ.copy()
    environment.update({
        "QT_QPA_PLATFORM": "windows",
        "QT_FORCE_STDERR_LOGGING": "1",
        "QML_DISABLE_DISK_CACHE": "1",
        "APPDATA": str(output / "appdata"),
        "LOCALAPPDATA": str(output / "localappdata"),
    })
    Path(environment["APPDATA"]).mkdir()
    Path(environment["LOCALAPPDATA"]).mkdir()

    startup_info = subprocess.STARTUPINFO()
    startup_info.dwFlags |= subprocess.STARTF_USESHOWWINDOW
    startup_info.wShowWindow = 0  # SW_HIDE
    started = time.perf_counter()
    process = subprocess.Popen(
        [str(executable)], cwd=working_directory, env=environment,
        stdout=subprocess.PIPE, stderr=subprocess.PIPE, bufsize=0,
        startupinfo=startup_info,
    )
    events = queue.Queue()

    def drain(channel, stream):
        for raw_line in iter(stream.readline, b""):
            events.put((time.perf_counter() - started, channel,
                        raw_line.decode("utf-8", "replace").rstrip()))
        events.put((time.perf_counter() - started, channel, None))

    readers = [threading.Thread(target=drain, args=(name, stream), daemon=True)
               for name, stream in (("stdout", process.stdout), ("stderr", process.stderr))]
    for reader in readers:
        reader.start()

    captured = []
    warmup_errors = []
    close_windows = []
    close_requested = False
    exited_before_close = False
    close_at = started + args.warmup_seconds
    shutdown_deadline = close_at + args.shutdown_timeout_seconds
    while time.perf_counter() < shutdown_deadline:
        if not close_requested and time.perf_counter() >= close_at:
            while not events.empty():
                event = events.get_nowait()
                captured.append(event)
                if event[1] == "stderr" and event[2] and "TypeError:" in event[2]:
                    warmup_errors.append(event)
            exited_before_close = process.poll() is not None
            if not exited_before_close:
                close_windows = post_close_to_process_windows(process.pid)
            close_requested = True
        try:
            event = events.get(timeout=0.04)
            captured.append(event)
            if not close_requested and event[1] == "stderr" and event[2] and "TypeError:" in event[2]:
                warmup_errors.append(event)
        except queue.Empty:
            pass
        if close_requested and process.poll() is not None and events.empty():
            break

    graceful_shutdown = process.poll() is not None
    if not graceful_shutdown:
        process.terminate()
        try:
            process.wait(timeout=3)
        except subprocess.TimeoutExpired:
            process.kill()
            process.wait()
    for reader in readers:
        reader.join(timeout=2)
    while not events.empty():
        captured.append(events.get_nowait())
    captured.sort(key=lambda event: event[0])

    type_errors = [event for event in captured
                   if event[1] == "stderr" and event[2] and "TypeError:" in event[2]]
    native_style_warnings = [event for event in captured
                             if event[1] == "stderr" and event[2]
                             and "current style does not support customization" in event[2]]
    log_path = output / "startup.log"
    with log_path.open("w", encoding="utf-8", newline="\n") as log:
        for elapsed, channel, line in captured:
            if line is not None:
                log.write(f"{elapsed * 1000:.1f}ms [{channel}] {line}\n")

    report = {
        "status": "passed-local-staged-window-lifetime" if not exited_before_close
                  and bool(close_windows) and graceful_shutdown
                  and process.returncode == 0 and not type_errors else "failed",
        "createdAt": datetime.now(timezone.utc).isoformat(),
        "scope": "staged Windows GUI startup and graceful shutdown on the development host; not a clean-machine test",
        "cleanMachinePassed": False,
        "releaseLicenseApproved": False,
        "executable": str(executable),
        "executableSha256": sha256(executable),
        "qpaPlatform": "windows",
        "warmupSeconds": args.warmup_seconds,
        "topLevelWindowsSeen": len(close_windows),
        "visibleTopLevelWindowsSeen": sum(window["visible"] for window in close_windows),
        "closeRequested": close_requested,
        "remainedAliveDuringWarmup": not exited_before_close,
        "gracefulShutdown": graceful_shutdown,
        "processExitCode": process.returncode,
        "qmlRuntimeErrorCount": len(type_errors),
        "qmlRuntimeErrorUniqueCount": len(set(event[2] for event in type_errors)),
        "qmlRuntimeErrorCountBeforeClose": len(warmup_errors),
        "nativeStyleWarningCount": len(native_style_warnings),
        "startupLog": str(log_path),
    }
    manifest = output / "manifest.json"
    manifest.write_text(json.dumps(report, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    print(json.dumps(report, ensure_ascii=False, indent=2))
    return 0 if report["status"] == "passed-local-staged-window-lifetime" else 1


if __name__ == "__main__":
    sys.exit(main())
