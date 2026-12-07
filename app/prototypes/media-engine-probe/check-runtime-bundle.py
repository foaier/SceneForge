"""在独立目录及隔离 PATH 中核对最小引擎依赖、真实图生命周期和加载位置。"""

import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import tempfile


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("build", "mlt-build", "ffmpeg-prefix", "qt-bin", "toolchain-bin", "color-evidence", "audio-evidence"):
        parser.add_argument("--" + key, type=Path, required=True)
    parser.add_argument("--bounded-workers", action="store_true", help="仅本次子进程限制解码/效果线程，保留默认路径对照")
    args = parser.parse_args()
    root = Path(tempfile.mkdtemp(prefix="runtime-bundle-", dir=args.build.resolve()))
    bundle = root / "独立 引擎"
    bundle.mkdir()
    result = {"status": "failed", "directory": str(root), "files": [], "systemImports": []}
    # 此清单只评估当前核心运行路径；不把测试程序目录当作可发行的完整产品包。
    sources = [args.mlt_build / "out", args.ffmpeg_prefix / "bin", args.qt_bin, args.toolchain_bin]
    source_index = {}
    for folder in sources:
        for path in folder.glob("*.dll"):
            source_index.setdefault(path.name.lower(), path.resolve())
    system = Path(os.environ["SystemRoot"]) / "System32"
    inventory = {}
    copied = {}

    def copy(source, target):
        if source.is_symlink() or not source.is_file():
            raise ValueError("Dependency is missing or linked: " + str(source))
        target.parent.mkdir(parents=True, exist_ok=True)
        value = digest(source)
        if target.exists():
            if digest(target) != value:
                raise ValueError("Ambiguous dependency destination: " + str(target))
            return
        shutil.copyfile(source, target)
        if digest(target) != value:
            raise ValueError("Copied dependency differs: " + str(source))
        copied[str(source.resolve())] = value
        result["files"].append({"source": str(source.resolve()), "target": str(target.relative_to(bundle)),
                                "sha256": value, "bytes": target.stat().st_size})

    def binary(source, target):
        key = str(target).lower()
        if key in inventory:
            return
        copy(source, target)
        imports = subprocess.run([str(args.toolchain_bin / "objdump.exe"), "-p", str(source)],
                                 capture_output=True, text=True, encoding="utf-8", errors="replace", timeout=15, check=True)
        names = re.findall(r"DLL Name:\s*(\S+)", imports.stdout)
        if not names:
            raise ValueError("No import table: " + str(source))
        inventory[key] = {"binary": str(target.relative_to(bundle)), "imports": names}
        for name in names:
            dependency = source_index.get(name.lower())
            if dependency:
                binary(dependency, bundle / dependency.name)
            elif (system / name).is_file() or name.lower().startswith(("api-ms-win-", "ext-ms-win-")):
                result["systemImports"].append(name)
            else:
                raise ValueError("Unresolved runtime dependency: " + name)

    def execute(arguments, name, expected=0):
        with (root / (name + ".log")).open("wb") as log:
            code = subprocess.run([str(value) for value in arguments], cwd=bundle, env=environment,
                                  stdout=log, stderr=subprocess.STDOUT, timeout=55).returncode
        if code != expected:
            raise ValueError(f"{name} exit {code}, expected {expected}; see log")

    try:
        for name in ("SceneForgeRuntimeProbe.exe", "SceneForgeCompressedAudioProbe.exe", "SceneForgeColorDisplayProbe.exe"):
            binary(args.build / name, bundle / name)
        for name in ("core", "avformat", "plus"):
            binary(args.mlt_build / "out/lib/mlt" / ("libmlt" + name + ".dll"), bundle / "modules" / ("libmlt" + name + ".dll"))
            data = args.mlt_build / "out/share/mlt" / name
            for path in data.rglob("*"):
                if path.is_file() and path.name != "CMakeLists.txt":
                    copy(path, bundle / "data" / name / path.relative_to(data))
        profiles = args.mlt_build / "out/share/mlt/profiles"
        if not profiles.is_dir():
            raise ValueError("MLT profiles directory missing")
        for path in profiles.rglob("*"):
            if path.is_file():
                copy(path, bundle / "data/profiles" / path.relative_to(profiles))
        fixture = args.build / "fixtures"
        for pattern in ("*.reference", "素材 *.mp4", "素材 *.mkv", "dialogue.wav", "music.wav"):
            for path in fixture.glob(pattern):
                copy(path, bundle / "fixtures" / path.name)
        # 不继承开发环境的 PATH、插件或 Qt 路径；只保留系统运行及本次临时目录。
        environment = {key: os.environ[key] for key in ("SystemRoot", "WINDIR", "TEMP", "TMP") if key in os.environ}
        environment.update({"PATH": os.pathsep.join((str(bundle), str(system), str(system.parent))),
                            "MLT_REPOSITORY": str(bundle / "modules"), "MLT_DATA": str(bundle / "data"),
                            "MLT_PROFILES_PATH": str(bundle / "data/profiles")})
        if args.bounded_workers:
            environment.update(MLT_AVFORMAT_THREADS="2", MLT_SLICES_COUNT="4")
        result["workerPolicy"] = "decoder=2, slices=4" if args.bounded_workers else "upstream defaults"
        execute([bundle / "SceneForgeRuntimeProbe.exe", root / "lifecycle.json"], "lifecycle")
        lifecycle = json.loads((root / "lifecycle.json").read_text(encoding="utf-8"))
        if lifecycle["status"] != "passed":
            raise ValueError("Unbounded runtime lifecycle")
        modules = [Path(value).resolve() for value in lifecycle["loaded"]["modules"]]
        external = [str(path) for path in modules if not path.is_relative_to(bundle) and not path.is_relative_to(system.parent)]
        if external:
            raise ValueError("Loaded runtime outside bundle/system: " + str(external))
        loaded_names = {path.name.lower() for path in modules}
        for name in ("qt6core.dll", "libmlt-7.dll", "libmlt++-7.dll", "libmltcore.dll", "libmltplus.dll", "libmltavformat.dll"):
            if name not in loaded_names:
                raise ValueError("Expected runtime module did not load: " + name)
        result["lifecycle"] = lifecycle
        for evidence, kind in ((args.color_evidence, "mixed"), (args.audio_evidence, "mp3")):
            receipt = json.loads((evidence / "result.json").read_text(encoding="utf-8"))
            if receipt.get("status") != "passed" or receipt.get("kind") != kind or not receipt.get("sourcesUnchanged"):
                raise ValueError("Passed source evidence required for " + kind)
        for name in ("sdr.mkv", "pq.mkv", "hlg.mkv"):
            copy(args.color_evidence / name, bundle / "colors" / name)
        execute([bundle / "SceneForgeColorDisplayProbe.exe", bundle / "colors", "blend", "sequential", root / "blend.rgba64"], "color")
        color = json.loads((args.color_evidence / "result.json").read_text(encoding="utf-8"))
        if digest(root / "blend.rgba64") != color["outputDigests"]["blend-sequential.rgba64"]:
            raise ValueError("Isolated color pipeline differs from verified result")
        copy(args.audio_evidence / "压缩 声音.mp3", bundle / "audio/source.mp3")
        execute([bundle / "SceneForgeCompressedAudioProbe.exe", "decode", bundle / "audio/source.mp3", root / "normalized.wav"], "audio")
        audio = json.loads((args.audio_evidence / "result.json").read_text(encoding="utf-8"))
        if digest(root / "normalized.wav") != audio["decode"]["outputSha256"]:
            raise ValueError("Isolated audio pipeline differs from verified result")
        # 明确去掉解码模块的搜索目录必须失败，不能偷偷回到编译时的原始路径。
        reduced = bundle / "modules-without-decode"
        for name in ("core", "plus"):
            copy(args.mlt_build / "out/lib/mlt" / ("libmlt" + name + ".dll"), reduced / ("libmlt" + name + ".dll"))
        environment["MLT_REPOSITORY"] = str(reduced)
        execute([bundle / "SceneForgeRuntimeProbe.exe", root / "missing-module.json"], "missing-module", expected=1)
        if (root / "missing-module.json").exists():
            raise ValueError("Missing decoder produced successful lifecycle evidence")
        environment["MLT_REPOSITORY"] = str(bundle / "modules")
        execute([bundle / "SceneForgeRuntimeProbe.exe", root / "retry-lifecycle.json"], "retry-lifecycle")
        retry = json.loads((root / "retry-lifecycle.json").read_text(encoding="utf-8"))
        if retry["status"] != "passed":
            raise ValueError("Restored decoder did not recover lifecycle")
        result.update(missingDecoderRejected=True, restoredDecoderPassed=True, retryLifecycle=retry)
        result.update(status="passed", colorIdentical=True, audioIdentical=True,
                      filesUnchanged=all(digest(Path(path)) == value for path, value in copied.items()))
        if not result["filesUnchanged"]:
            raise ValueError("Original dependency or fixture changed")
    except Exception as error:
        result.update(status="failed", error=str(error))
    finally:
        result["imports"] = list(inventory.values())
        result["systemImports"] = sorted(set(result["systemImports"]))
        result["stagedBytes"] = sum(item["bytes"] for item in result["files"])
        result["binaryBytes"] = sum(item["bytes"] for item in result["files"] if Path(item["target"]).suffix.lower() in (".dll", ".exe"))
        (root / "result.json").write_text(json.dumps(result, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
        print(json.dumps({key: value for key, value in result.items() if key not in ("files", "imports", "lifecycle", "retryLifecycle", "systemImports")}, ensure_ascii=False, indent=2))
    return 0 if result["status"] == "passed" else 1


if __name__ == "__main__":
    raise SystemExit(main())
