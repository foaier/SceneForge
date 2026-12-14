"""Smoke-test the staged SceneForge GUI with its packaged Windows QPA plugin."""

from __future__ import annotations

import argparse
import ctypes
from ctypes import wintypes
from datetime import datetime, timezone
import hashlib
import json
import os
from pathlib import Path
import subprocess
import time


def sha256(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as source:
        for block in iter(lambda: source.read(1024 * 1024), b""):
            digest.update(block)
    return digest.hexdigest()


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--bundle", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--seconds", type=float, default=12)
    args = parser.parse_args()
    bundle, output = args.bundle.resolve(), args.output.resolve()
    output.mkdir(parents=True, exist_ok=False)
    manifest: dict[str, object] = {
        "status": "failed",
        "createdAt": datetime.now(timezone.utc).isoformat(),
        "scope": "staged Windows GUI startup on the development host; not a clean-machine test",
        "cleanMachinePassed": False,
        "releaseLicenseApproved": False,
    }
    log_path = output / "startup.log"
    process: subprocess.Popen[bytes] | None = None

    try:
        if os.name != "nt":
            raise ValueError("This GUI startup smoke test requires Windows")
        executable = bundle / "SceneForge.exe"
        qpa_plugin = bundle / "platforms/qwindows.dll"
        qmldir = bundle / "qml/SceneForge/qmldir"
        main_qml = bundle / "qml/SceneForge/qml/Main.qml"
        for path in (executable, qpa_plugin, qmldir, main_qml):
            if not path.is_file():
                raise ValueError("Missing staged startup input: " + str(path))

        scratch = output / "profile"
        for name in ("user", "roaming", "local", "temp"):
            (scratch / name).mkdir(parents=True, exist_ok=True)
        system = Path(os.environ["SystemRoot"]) / "System32"
        environment = {key: os.environ[key] for key in ("SystemRoot", "WINDIR") if key in os.environ}
        environment.update({
            "PATH": os.pathsep.join((str(bundle), str(bundle / "media-processing"),
                                     str(system), str(system.parent))),
            "USERPROFILE": str(scratch / "user"),
            "APPDATA": str(scratch / "roaming"),
            "LOCALAPPDATA": str(scratch / "local"),
            "TEMP": str(scratch / "temp"),
            "TMP": str(scratch / "temp"),
            "QT_PLUGIN_PATH": str(bundle),
            "QT_QPA_PLATFORM_PLUGIN_PATH": str(bundle / "platforms"),
            "QT_QPA_PLATFORM": "windows",
            "QT_FORCE_STDERR_LOGGING": "1",
            "QT_DEBUG_PLUGINS": "1",
        })

        user32 = ctypes.WinDLL("user32", use_last_error=True)
        callback_type = ctypes.WINFUNCTYPE(wintypes.BOOL, wintypes.HWND, wintypes.LPARAM)
        enum_windows = user32.EnumWindows
        enum_windows.argtypes = [callback_type, wintypes.LPARAM]
        get_owner = user32.GetWindowThreadProcessId
        get_owner.argtypes = [wintypes.HWND, ctypes.POINTER(wintypes.DWORD)]
        show_window = user32.ShowWindow
        show_window.argtypes = [wintypes.HWND, ctypes.c_int]
        post_message = user32.PostMessageW
        post_message.argtypes = [wintypes.HWND, wintypes.UINT, wintypes.WPARAM, wintypes.LPARAM]

        def owned_windows(pid: int) -> list[int]:
            found: list[int] = []

            @callback_type
            def collect(hwnd: int, _unused: int) -> bool:
                owner = wintypes.DWORD()
                get_owner(hwnd, ctypes.byref(owner))
                if owner.value == pid:
                    found.append(hwnd)
                return True

            enum_windows(collect, 0)
            return found

        started = time.monotonic()
        windows_seen: set[int] = set()
        with log_path.open("wb") as log:
            process = subprocess.Popen(
                [str(executable)],
                cwd=bundle,
                env=environment,
                stdout=log,
                stderr=subprocess.STDOUT,
                creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0),
            )
            deadline = started + args.seconds
            while time.monotonic() < deadline:
                exit_code = process.poll()
                if exit_code is not None:
                    raise ValueError(f"SceneForge exited before smoke interval: {exit_code} "
                                     f"(0x{exit_code & 0xffffffff:08X})")
                for hwnd in owned_windows(process.pid):
                    windows_seen.add(hwnd)
                    show_window(hwnd, 0)  # Keep the user's desktop clear during the smoke.
                time.sleep(0.05)

            windows = owned_windows(process.pid)
            manifest["topLevelWindowsSeen"] = len(windows_seen)
            if not windows_seen:
                raise ValueError("SceneForge remained alive but did not create a top-level window")
            for hwnd in windows:
                post_message(hwnd, 0x0010, 0, 0)  # WM_CLOSE after the successful smoke interval.
            try:
                process.wait(timeout=5)
            except subprocess.TimeoutExpired:
                process.terminate()
                try:
                    process.wait(timeout=5)
                except subprocess.TimeoutExpired:
                    process.kill()
                    process.wait(timeout=5)

        log_text = log_path.read_text(encoding="utf-8", errors="replace")
        failure_markers = (
            "Unable to load the main application window",
            "QQmlApplicationEngine failed to load component",
            "Could not find the Qt platform plugin",
        )
        if any(marker in log_text for marker in failure_markers):
            raise ValueError("Startup log contains a Qt platform or QML root error")
        qml_runtime_errors = [line.strip() for line in log_text.splitlines()
                              if " TypeError: " in line or " ReferenceError: " in line]
        unique_qml_runtime_errors = sorted(set(qml_runtime_errors))

        manifest.update({
            "status": "passed-local-staged-window-lifetime",
            "mainWindowObserved": True,
            "executableSha256": sha256(executable),
            "qpaPluginSha256": sha256(qpa_plugin),
            "qmlModuleFiles": sum(path.is_file() for path in (bundle / "qml/SceneForge").rglob("*")),
            "qmlModuleSha256": sha256(qmldir),
            "mainQmlSha256": sha256(main_qml),
            "smokeSeconds": args.seconds,
            "closeExitCode": process.returncode if process else None,
            "qmlRuntimeErrorCount": len(qml_runtime_errors),
            "qmlRuntimeErrorUniqueCount": len(unique_qml_runtime_errors),
            "qmlRuntimeErrorExamples": unique_qml_runtime_errors[:30],
            "startupLog": str(log_path),
        })
    except Exception as error:
        manifest["error"] = str(error)
        manifest["startupLog"] = str(log_path)
        if process is not None and process.poll() is None:
            process.kill()
            process.wait()
    finally:
        (output / "manifest.json").write_text(
            json.dumps(manifest, ensure_ascii=False, indent=2), encoding="utf-8")
        print(json.dumps(manifest, ensure_ascii=False))

    return 0 if manifest["status"] == "passed-local-staged-window-lifetime" else 1


if __name__ == "__main__":
    raise SystemExit(main())
