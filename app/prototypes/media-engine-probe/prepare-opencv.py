"""构建固定 OpenCV 4.12.0 跟踪依赖，仅放入 app/build 下的独立原型目录。"""

import argparse
import hashlib
import json
import os
from pathlib import Path
import subprocess
import tarfile
import urllib.request


SOURCES = (
    ("opencv", "49486f61fb25722cbcf586b7f4320921d46fb38e",
     "8f00b42869ab2836be36090f6631ae4c38ba59171e22a69a8e0f92f8ef1771d4"),
    ("opencv_contrib", "d943e1d61c8bc556a13783e1546ee7c1a9e0b1cf",
     "79b55fa0d0edc6b2766f20cc97baf9dcee5f974870d5afeb1f8e3c623623b59b"),
)


def source(cache, item):
    repo, commit, digest = item
    name = f"{repo}-{commit}"
    archive = cache / (name + ".tar.gz")
    url = f"https://codeload.github.com/opencv/{repo}/tar.gz/{commit}"
    if not archive.exists():
        temporary = archive.with_suffix(".part")
        request = urllib.request.Request(url, headers={"User-Agent": "SceneForge-Effect-Probe"})
        for attempt in range(3):
            temporary.unlink(missing_ok=True)
            try:
                with urllib.request.urlopen(request, timeout=180) as response, temporary.open("xb") as output:
                    size = 0
                    while data := response.read(1024 * 1024):
                        size += len(data)
                        if size > 160 * 1024 * 1024:
                            raise ValueError("Unexpected source size")
                        output.write(data)
            except Exception:
                temporary.unlink(missing_ok=True)
                if attempt == 2:
                    raise
                continue
            if hashlib.sha256(temporary.read_bytes()).hexdigest() == digest:
                break
            temporary.unlink(missing_ok=True)
            if attempt == 2:
                raise ValueError("Downloaded source digest mismatch")
        temporary.rename(archive)
    if hashlib.sha256(archive.read_bytes()).hexdigest() != digest:
        raise ValueError("Cached source digest mismatch")
    root = cache / name
    with tarfile.open(archive) as bundle:
        members = bundle.getmembers()
        if any(not member.name.startswith(name + "/") and member.name != name for member in members):
            raise ValueError("Unexpected source root")
        if not root.exists():
            bundle.extractall(cache, filter="data")
        for member in members:
            if member.isfile():
                path = cache / member.name
                if path.is_symlink() or path.read_bytes() != bundle.extractfile(member).read():
                    raise ValueError(f"Changed extracted source: {member.name}")
    return root, {"url": url, "commit": commit, "sha256": digest, "root": str(root)}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler-bin", type=Path, required=True)
    parser.add_argument("--ninja", type=Path, required=True)
    parser.add_argument("--cmake", type=Path, required=True)
    args = parser.parse_args()
    build = Path(__file__).resolve().parents[2] / "build"
    cache = build / "media-deps"
    cache.mkdir(parents=True, exist_ok=True)
    prepared = [source(cache, item) for item in SOURCES]
    opencv, contrib = [row[0] for row in prepared]
    target = build / "media-opencv"
    stage = target / "stage"
    compiler = args.compiler_bin.resolve()
    environment = os.environ.copy()
    environment["PATH"] = str(compiler) + os.pathsep + environment.get("PATH", "")
    commands = []

    def run(*command):
        values = [str(value) for value in command]
        commands.append(values)
        print(subprocess.list2cmdline(values), flush=True)
        subprocess.run(values, env=environment, check=True)

    run(args.cmake, "-S", opencv, "-B", target, "-G", "Ninja",
        f"-DCMAKE_C_COMPILER={compiler / 'gcc.exe'}", f"-DCMAKE_CXX_COMPILER={compiler / 'g++.exe'}",
        f"-DCMAKE_MAKE_PROGRAM={args.ninja.resolve()}", "-DCMAKE_BUILD_TYPE=Release",
        f"-DCMAKE_INSTALL_PREFIX={stage}", f"-DOPENCV_EXTRA_MODULES_PATH={contrib / 'modules'}",
        "-DBUILD_LIST=core,imgproc,video,tracking", "-DBUILD_SHARED_LIBS=ON",
        "-DBUILD_TESTS=OFF", "-DBUILD_PERF_TESTS=OFF", "-DBUILD_EXAMPLES=OFF",
        "-DBUILD_opencv_apps=OFF", "-DBUILD_opencv_python2=OFF", "-DBUILD_opencv_python3=OFF",
        "-DBUILD_JAVA=OFF", "-DWITH_IPP=OFF", "-DWITH_OPENCL=OFF", "-DWITH_ITT=OFF",
        "-DBUILD_opencv_gapi=OFF", "-DWITH_PROTOBUF=OFF", "-DWITH_LAPACK=OFF",
        "-DWITH_JPEG=OFF", "-DWITH_PNG=OFF", "-DWITH_TIFF=OFF", "-DWITH_WEBP=OFF",
        "-DWITH_OPENJPEG=OFF", "-DWITH_OPENEXR=OFF", "-DWITH_AVIF=OFF", "-DWITH_JASPER=OFF",
        "-DWITH_FFMPEG=OFF", "-DWITH_GSTREAMER=OFF", "-DWITH_MSMF=OFF", "-DWITH_DSHOW=OFF",
        "-DWITH_CUDA=OFF", "-DOPENCV_ENABLE_NONFREE=OFF", "-DCPU_BASELINE=SSE2", "-DCPU_DISPATCH=")
    run(args.cmake, "--build", target, "--parallel", "4")
    run(args.cmake, "--install", target)
    (target / "sceneforge-build-receipt.json").write_text(json.dumps({"sources": [row[1] for row in prepared],
        "commands": commands, "stage": str(stage)}, indent=2) + "\n", encoding="utf-8")


if __name__ == "__main__":
    main()
