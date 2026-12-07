"""在忽略的构建目录准备固定版本的 MLT core/avformat/plus 原型，不安装系统组件。"""

import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import subprocess
import tarfile
import urllib.request


SOURCES = (
    ("mlt", "mlt-v7.42.0.tar.gz", "mltframework-mlt-11e84ec",
     "https://api.github.com/repos/mltframework/mlt/tarball/v7.42.0",
     "3dd028c1da092685a405e74113d4f8b1ef26e80ae9582153f23621c80a1c8cf3",
     "11e84ecf42e1a7bc885953afa58ba35d228a76ad"),
    ("dlfcn", "dlfcn-v1.4.2.tar.gz", "dlfcn-win32-dlfcn-win32-3b52e65",
     "https://api.github.com/repos/dlfcn-win32/dlfcn-win32/tarball/v1.4.2",
     "9e5087310074740f040238453b9cbdd6b43763c71c76492936095d23839a4bf3",
     "3b52e651f385df00045dd8966407fd9de57fc94b"),
)

# 固定源码的 core 不调用 pkg-config，Windows 的 FindFFmpeg 也直接检查头文件及库。
# plus 明确使用上游内置的 libebur128，关闭可选 FFTW3，不探测系统 libebur128。
# 不提供伪造的 pkg-config，也不修改媒体处理实现。
PKG_PATCH = """# SceneForge: isolated Windows core/avformat/plus experiment, not a production build.
get_cmake_property(_probe_variables VARIABLES)
foreach(_probe_variable IN LISTS _probe_variables)
  if(_probe_variable MATCHES "^MOD_" AND ${_probe_variable})
    if(NOT WIN32 OR NOT _probe_variable MATCHES "^MOD_(AVFORMAT|PLUS)$")
      message(FATAL_ERROR "Probe cannot enable ${_probe_variable}")
    endif()
  endif()
endforeach()
message(STATUS "SceneForge Windows probe: use direct FFmpeg discovery and bundled libebur128")"""


def source(cache, item):
    name, archive_name, root_name, url, digest, commit = item
    archive = cache / archive_name
    if not archive.exists():
        request = urllib.request.Request(url, headers={"User-Agent": "SceneForge-Media-Probe"})
        with urllib.request.urlopen(request, timeout=30) as response:
            data = response.read(32 * 1024 * 1024 + 1)
        if len(data) > 32 * 1024 * 1024 or hashlib.sha256(data).hexdigest() != digest:
            raise ValueError(f"{name}: archive size/hash mismatch")
        archive.write_bytes(data)
    if hashlib.sha256(archive.read_bytes()).hexdigest() != digest:
        raise ValueError(f"{name}: cached archive hash mismatch")
    root = cache / root_name
    with tarfile.open(archive) as bundle:
        members = bundle.getmembers()
        if any(not m.name.startswith(root_name + "/") and m.name != root_name for m in members):
            raise ValueError(f"{name}: unexpected archive root")
        if not root.exists():
            bundle.extractall(cache, filter="data")
        original_cmake = bundle.extractfile(root_name + "/CMakeLists.txt").read().decode("utf-8")
        for member in members:
            if not member.isfile() or member.name == root_name + "/CMakeLists.txt":
                continue
            extracted = cache / member.name
            if extracted.is_symlink() or extracted.read_bytes() != bundle.extractfile(member).read():
                raise ValueError(f"{name}: extracted source changed: {member.name}")
    # 重复运行只接受原版或此处明确记录的补丁，避免无声覆盖手工修改。
    patched_cmake = original_cmake
    if name == "mlt":
        needle = "find_package(PkgConfig REQUIRED)"
        if original_cmake.count(needle) != 1:
            raise ValueError("MLT: patch context changed")
        patched_cmake = original_cmake.replace(needle, PKG_PATCH)
        optional = "  pkg_check_modules(libebur128 IMPORTED_TARGET libebur128)"
        if original_cmake.count(optional) != 1:
            raise ValueError("MLT: optional libebur128 discovery context changed")
        patched_cmake = patched_cmake.replace(optional,
            '  message(STATUS "SceneForge probe: use the bundled libebur128 source")')
    cmake_file = root / "CMakeLists.txt"
    if cmake_file.read_text(encoding="utf-8") not in (original_cmake, patched_cmake):
        raise ValueError(f"{name}: unexpected CMake modification; inspect it before continuing")
    if patched_cmake != original_cmake:
        cmake_file.write_text(patched_cmake, encoding="utf-8", newline="\n")
    receipt = {"url": url, "sha256": digest, "commit": commit, "sourceRoot": str(root),
               "cmakePatched": patched_cmake != original_cmake,
               "cmakeSha256": hashlib.sha256(patched_cmake.encode()).hexdigest()}
    (cache / (name + "-probe-receipt.json")).write_text(
        json.dumps(receipt, indent=2) + "\n", encoding="utf-8")
    return root


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler-bin", type=Path, required=True)
    parser.add_argument("--ninja", type=Path, required=True)
    parser.add_argument("--cmake", default="cmake")
    parser.add_argument("--ffmpeg-prefix", type=Path, help="可选的已校验 FFmpeg 头文件和动态库目录")
    parser.add_argument("--plus", action="store_true", help="增加上游 plus 模块以验证非弃用 affine 合成器")
    args = parser.parse_args()
    build = Path(__file__).resolve().parents[2] / "build"
    cache = build / "media-deps"
    cache.mkdir(parents=True, exist_ok=True)
    mlt, dlfcn = [source(cache, item) for item in SOURCES]
    toolchain = args.compiler_bin.resolve()
    environment = os.environ.copy()
    environment["PATH"] = str(toolchain) + os.pathsep + environment.get("PATH", "")
    common = ["-G", "Ninja", f"-DCMAKE_C_COMPILER={toolchain / 'gcc.exe'}",
              f"-DCMAKE_CXX_COMPILER={toolchain / 'g++.exe'}",
              f"-DCMAKE_MAKE_PROGRAM={args.ninja.resolve()}", "-DCMAKE_BUILD_TYPE=Release"]

    def run(*command):
        print(subprocess.list2cmdline([str(v) for v in command]), flush=True)
        subprocess.run([str(v) for v in command], env=environment, check=True)

    dl_build = build / "media-dlfcn"
    dl_stage = dl_build / "stage"
    run(args.cmake, "-S", dlfcn, "-B", dl_build, *common,
        "-DCMAKE_POLICY_VERSION_MINIMUM=3.5", "-DBUILD_SHARED_LIBS=OFF", "-DBUILD_TESTS=ON")
    run(args.cmake, "--build", dl_build, "--parallel", "4")
    ctest = Path(args.cmake).with_name("ctest.exe") if Path(args.cmake).is_absolute() else "ctest"
    run(ctest, "--test-dir", dl_build, "--output-on-failure")
    run(args.cmake, "--install", dl_build, "--prefix", dl_stage)
    modules = re.findall(r"option\((MOD_\w+)", (mlt / "CMakeLists.txt").read_text(encoding="utf-8"))
    iconv = toolchain.parent / "x86_64-w64-mingw32"
    if args.plus and not args.ffmpeg_prefix:
        parser.error("--plus requires --ffmpeg-prefix for the actual-file comparison")
    mlt_build = build / ("media-mlt-plus" if args.plus else "media-mlt-avformat" if args.ffmpeg_prefix else "media-mlt-core")
    prefixes = str(dl_stage)
    avformat_options = []
    targets = ["mlt", "mlt++", "mltcore"]
    if args.ffmpeg_prefix:
        prefixes += ";" + str(args.ffmpeg_prefix.resolve())
        avformat_options = ["-DMOD_AVFORMAT=ON", "-DUSE_AVDEVICE=OFF"]
        targets.append("mltavformat")
    if args.plus:
        avformat_options += ["-DMOD_PLUS=ON", "-DCMAKE_DISABLE_FIND_PACKAGE_FFTW3=ON"]
        targets.append("mltplus")
    run(args.cmake, "-S", mlt, "-B", mlt_build, *common,
        *[f"-D{module}=OFF" for module in modules], *avformat_options, "-DGPL=OFF", "-DGPL3=OFF",
        "-DBUILD_TESTING=OFF", "-DBUILD_DOCS=OFF", "-DCLANG_FORMAT=OFF",
        "-DCMAKE_DISABLE_FIND_PACKAGE_SDL2=ON", "-DCMAKE_DISABLE_FIND_PACKAGE_SWIG=ON",
        f"-DCMAKE_PREFIX_PATH={prefixes}", f"-DIconv_INCLUDE_DIR={iconv / 'include'}",
        f"-DIconv_LIBRARY={iconv / 'lib/libiconv.a'}")
    run(args.cmake, "--build", mlt_build, "--target", *targets, "--parallel", "4")
    print(f"MLT prototype built at {mlt_build}; no SceneForge product dependency added.", flush=True)


if __name__ == "__main__":
    main()
