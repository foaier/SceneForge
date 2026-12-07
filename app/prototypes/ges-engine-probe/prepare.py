"""固定 GStreamer/GES 1.28.0 官方 SDK，仅在构建目录暂存；可显式使用官方便携模式。"""

import argparse
from concurrent.futures import ThreadPoolExecutor, as_completed
import hashlib
import json
from pathlib import Path
import subprocess
import shutil
import urllib.request


ARCHIVE = "gstreamer-1.0-mingw-x86_64-1.28.0.exe"
SHA256 = "4b09980d3bdc2855704e2521a1b7fe81a3a3505955f8e859f684c61a58101cef"
URL = "https://gstreamer.freedesktop.org/data/pkg/windows/1.28.0/mingw/" + ARCHIVE
CERBERO = "e23db83e5a27f1c552e2e664d62435aa2a019f74"
ARCHIVE_BYTES = 936298351


def digest(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def expected_files(prefix):
    return [prefix / name for name in ("bin/gst-inspect-1.0.exe", "bin/libges-1.0-0.dll",
            "include/gstreamer-1.0/ges/ges.h", "lib/libges-1.0.dll.a",
            "libexec/gstreamer-1.0/gst-plugin-scanner.exe")]


def verify_portable(dependencies, prefix):
    # 已展开目录只做只读核对，保留最初的失败收据，不再次执行或覆盖 SDK。
    receipt = json.loads((dependencies / "ges-portable-receipt.json").read_text(encoding="utf-8"))
    command = receipt.get("command", [])
    if (receipt.get("sha256") != SHA256 or receipt.get("exitCode") != 0
            or Path(receipt.get("prefix", "")).resolve() != prefix.resolve()
            or not all(flag in command for flag in ("/CURRENTUSER", "/PORTABLE=1", "/TASKS=", f"/DIR={prefix}"))):
        raise ValueError("Existing SDK has no matching portable extraction receipt")
    log_path = dependencies / "ges-portable-evidence/portable-extract.log"
    log = log_path.read_text(encoding="utf-8-sig")
    if "Portable mode detected" not in log or "Installation process succeeded." not in log:
        raise ValueError("Portable extraction log does not confirm successful portable mode")
    destinations = [line.split("Dest filename: ", 1)[1] for line in log.splitlines() if "Dest filename: " in line]
    if not destinations or any(not Path(path).resolve().is_relative_to(prefix.resolve()) for path in destinations):
        raise ValueError("Extraction log contains a destination outside the isolated prefix")
    files = {str(path.relative_to(prefix)): digest(path) for path in expected_files(prefix)}
    verification = {"archiveSha256": SHA256, "prefix": str(prefix), "expectedFiles": files,
                    "logSha256": digest(log_path), "loggedFilesWithinPrefix": len(destinations), "verified": True}
    destination = dependencies / "ges-portable-verification.json"
    if destination.exists() and json.loads(destination.read_text(encoding="utf-8")) != verification:
        raise ValueError("Verified SDK entry points or extraction evidence changed")
    destination.write_text(json.dumps(verification, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    print("verified existing portable SDK entry points and isolated extraction destinations", flush=True)


def download(dependencies, archive):
    # 官方服务器支持 Range；分片各写独立文件，合并后仍必须通过固定的整包摘要。
    parts = dependencies / "ges-1.28.0-download-parts"
    parts.mkdir(exist_ok=True)
    chunk = 8 * 1024 * 1024
    ranges = [(offset, min(offset + chunk, ARCHIVE_BYTES) - 1) for offset in range(0, ARCHIVE_BYTES, chunk)]

    def fetch(bounds):
        first, last = bounds
        final = parts / f"{first}-{last}.bin"
        if final.exists():
            if final.stat().st_size != last - first + 1:
                raise ValueError("Stored SDK range has an unexpected size")
            return final
        request = urllib.request.Request(URL + f"?range={first}-{last}", headers={"Range": f"bytes={first}-{last}"})
        partial = final.with_suffix(".partial")
        with urllib.request.urlopen(request, timeout=40) as response, partial.open("wb") as output:
            if response.status != 206 or response.headers.get("Content-Range") != f"bytes {first}-{last}/{ARCHIVE_BYTES}":
                raise ValueError("Official SDK server returned a different range")
            shutil.copyfileobj(response, output, length=1024 * 1024)
        if partial.stat().st_size != last - first + 1:
            raise ValueError("Official SDK range was truncated")
        partial.rename(final)
        return final

    with ThreadPoolExecutor(max_workers=6) as executor:
        completed = 0
        for future in as_completed([executor.submit(fetch, bounds) for bounds in ranges]):
            future.result()
            completed += 1
            if completed % 6 == 0 or completed == len(ranges):
                print(f"verified SDK download range length {completed}/{len(ranges)}", flush=True)
    assembled = dependencies / (ARCHIVE + ".assembled")
    with assembled.open("wb") as output:
        for first, last in ranges:
            with (parts / f"{first}-{last}.bin").open("rb") as source:
                shutil.copyfileobj(source, output, length=1024 * 1024)
    if digest(assembled) != SHA256:
        raise ValueError("Official SDK archive digest mismatch; no execution performed")
    assembled.rename(archive)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    action = parser.add_mutually_exclusive_group()
    action.add_argument("--extract-portable", action="store_true")
    action.add_argument("--verify-portable", action="store_true")
    args = parser.parse_args()
    build = Path(__file__).resolve().parents[2] / "build"
    dependencies = build / "media-deps"
    dependencies.mkdir(parents=True, exist_ok=True)
    archive = dependencies / ARCHIVE
    if not archive.exists():
        download(dependencies, archive)
    if digest(archive) != SHA256:
        raise ValueError("Existing SDK archive changed; refusing to execute or replace it")
    print("verified official GStreamer/GES 1.28.0 MinGW x86_64 archive", flush=True)
    prefix = dependencies / "gstreamer-1.28.0-mingw-portable"
    if args.verify_portable:
        verify_portable(dependencies, prefix)
        return
    evidence = dependencies / "ges-portable-evidence"
    evidence.mkdir(exist_ok=True)
    source_records = {}
    for relative in ("data/inno/base.iss", "cerbero/packages/windows/inno_setup.py"):
        source_url = f"https://raw.githubusercontent.com/GStreamer/cerbero/{CERBERO}/{relative}"
        destination = evidence / Path(relative).name
        with urllib.request.urlopen(source_url, timeout=30) as response:
            content = response.read()
        if destination.exists() and destination.read_bytes() != content:
            raise ValueError("Stored portable-mode source evidence changed")
        destination.write_bytes(content)
        source_records[relative] = {"url": source_url, "sha256": hashlib.sha256(content).hexdigest()}
    receipt = {"url": URL, "sha256": SHA256, "cerberoCommit": CERBERO,
               "portableSourceEvidence": source_records, "prefix": str(prefix), "extracted": False}
    if args.extract_portable:
        if prefix.exists():
            raise ValueError("Portable destination already exists; inspect previous evidence before continuing")
        command = [str(archive), "/VERYSILENT", "/SUPPRESSMSGBOXES", "/NORESTART", "/SP-",
                   "/CURRENTUSER", "/PORTABLE=1", "/TASKS=", "/TYPE=full",
                   f"/DIR={prefix}", f"/LOG={evidence / 'portable-extract.log'}"]
        # 官方便携模式关闭管理组件、注册表/环境变量任务与卸载注册；不执行系统安装。
        completed = subprocess.run(command, cwd=dependencies, creationflags=subprocess.CREATE_NO_WINDOW,
                                   timeout=600, check=False)
        files_present = all(path.is_file() for path in expected_files(prefix))
        receipt.update({"command": command, "exitCode": completed.returncode,
                        "expectedFilesPresent": files_present,
                        "extracted": completed.returncode == 0 and files_present})
        (dependencies / "ges-portable-receipt.json").write_text(
            json.dumps(receipt, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
        if not receipt["extracted"]:
            raise RuntimeError(f"Portable extraction unverified: exit={completed.returncode}, files={files_present}")
        print("portable SDK extracted into the isolated build directory", flush=True)
        verify_portable(dependencies, prefix)
    else:
        (dependencies / "ges-download-receipt.json").write_text(
            json.dumps(receipt, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")


if __name__ == "__main__":
    main()
