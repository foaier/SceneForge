"""Stage this product build and audit PE dependencies; not a clean-machine test."""

import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
from datetime import datetime, timezone


def sha256(path):
    value = hashlib.sha256()
    with path.open("rb") as source:
        for block in iter(lambda: source.read(1024 * 1024), b""):
            value.update(block)
    return value.hexdigest()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("build", "qt", "toolchain", "output"):
        parser.add_argument("--" + name, type=Path, required=True)
    args = parser.parse_args()
    build, qt, compiler, output = (p.resolve() for p in (args.build, args.qt, args.toolchain, args.output))
    # Never overwrite a previous review or turn its files into fresh evidence.
    output.mkdir(parents=True, exist_ok=False)
    bundle = output / "bundle"
    bundle.mkdir()
    report = {"status": "failed", "createdAt": datetime.now(timezone.utc).isoformat(),
              "build": str(build), "bundle": str(bundle), "copiedSources": [],
              "imports": [], "systemImports": [], "missing": [],
              "scope": "staged product PE closure and isolated CLI execution on the development host",
              "cleanMachinePassed": False, "releaseLicenseApproved": False}

    def copy(source, destination):
        if source.is_symlink() or not source.is_file():
            raise ValueError("Missing or linked input: " + str(source))
        digest = sha256(source)
        destination.parent.mkdir(parents=True, exist_ok=True)
        if destination.exists() and sha256(destination) != digest:
            raise ValueError("Conflicting destination: " + str(destination))
        if not destination.exists():
            shutil.copyfile(source, destination)
        if sha256(destination) != digest:
            raise ValueError("Copied bytes differ: " + str(source))
        report["copiedSources"].append({"source": str(source), "target": str(destination.relative_to(bundle)), "sha256": digest})

    def tree(source, destination):
        if not source.is_dir():
            raise ValueError("Missing input directory: " + str(source))
        for path in source.rglob("*"):
            if path.is_file():
                copy(path, destination / path.relative_to(source))

    try:
        # The media probe is deployed and launched from media-probe/. A stale
        # root-level build artifact is not part of the product runtime layout.
        for name in ("SceneForge.exe", "SceneForgeDocumentWorker.exe", "SceneForgeExportWorker.exe"):
            copy(build / name, bundle / name)
        worker_dirs = ("media-probe", "media-processing", "sequence-engine", "sequence-video", "sequence-export", "sequence-motion")
        for name in worker_dirs + ("licenses",):
            tree(build / name, bundle / name)
        # PDFium is a root-level dependency of the document reader worker.
        copy(build / "pdfium.dll", bundle / "pdfium.dll")
        environment = dict(os.environ)
        environment["PATH"] = os.pathsep.join((str(qt / "bin"), str(compiler), environment.get("PATH", "")))
        qml_candidates = (build.parent / "qml", build.parent.parent / "qml")
        qmldir = next((path for path in qml_candidates if path.is_dir()), None)
        if qmldir is None:
            raise ValueError("Could not locate the product QML source directory beside the build")
        # The product uses QSQLITE only. Qt's optional server database plugins
        # require separate vendor clients and must not enter this local bundle.
        excluded_sql = "qsqlibase,qsqlmimer,qsqloci,qsqlodbc,qsqlpsql"
        report["excludedOptionalPlugins"] = excluded_sql.split(",")
        command = [str(qt / "bin/windeployqt.exe"), "--release", "--no-patchqt", "--no-translations",
                   "--exclude-plugins", excluded_sql,
                   "--compiler-runtime", "--qmldir", str(qmldir), str(bundle / "SceneForge.exe")]
        report["qmlSourceDirectory"] = str(qmldir)
        report["deploymentCommand"] = command
        with (output / "windeployqt.log").open("wb") as log:
            subprocess.run(command, stdout=log, stderr=subprocess.STDOUT, env=environment, timeout=300, check=True)
        # windeployqt collects Qt's runtime QML imports but does not deploy the
        # application's generated QML module. The executable loads Main via
        # loadFromModule("SceneForge", "Main"), so ship its generated qmldir
        # and QML files alongside Qt imports under the configured import root.
        product_qml_module = build / "SceneForge"
        if not (product_qml_module / "qmldir").is_file() or not (product_qml_module / "qml/Main.qml").is_file():
            raise ValueError("Generated SceneForge QML module is incomplete")
        tree(product_qml_module, bundle / "qml/SceneForge")
        report["productQmlModule"] = {
            "source": str(product_qml_module),
            "target": "qml/SceneForge",
            "qmldirSha256": sha256(bundle / "qml/SceneForge/qmldir"),
            "mainQmlSha256": sha256(bundle / "qml/SceneForge/qml/Main.qml"),
        }
        (bundle / "qt.conf").write_text("[Paths]\nPrefix=.\nPlugins=.\nQmlImports=qml\n", encoding="utf-8")

        # Preserve upstream notices and SBOM evidence as review inputs. They do
        # not settle source, relinking, patent, or redistribution obligations.
        tree(qt.parents[1] / "Licenses", bundle / "licenses/qt-installer")
        for path in (qt / "sbom").glob("*.spdx.json"):
            copy(path, bundle / "licenses/qt-sbom" / path.name)
        dependency_roots = (build, *build.parents)
        dependency_root = next((path for path in dependency_roots
                                if (path / "media-deps").is_dir()
                                and (path / "media-mlt-plus/CMakeCache.txt").is_file()), None)
        if dependency_root is None:
            raise ValueError("Could not locate the configured media dependency build")
        report["mediaDependencyBuildRoot"] = str(dependency_root)
        dl_sources = list((dependency_root / "media-deps").glob("dlfcn-win32-*/COPYING"))
        if len(dl_sources) != 1:
            raise ValueError("Exactly one reviewed dlfcn license is required")
        copy(dl_sources[0], bundle / "licenses/media/dlfcn-COPYING.txt")

        system = Path(os.environ["SystemRoot"]) / "System32"
        imports_cache = {}
        queue = sorted(p for p in bundle.rglob("*") if p.suffix.lower() in (".exe", ".dll"))
        seen = set()
        while queue:
            binary = queue.pop(0)
            if binary in seen:
                continue
            seen.add(binary)
            digest = sha256(binary)
            if digest not in imports_cache:
                result = subprocess.run([str(compiler / "objdump.exe"), "-p", str(binary)], capture_output=True,
                                        text=True, encoding="utf-8", errors="replace", timeout=40, check=True)
                imports_cache[digest] = re.findall(r"DLL Name:\s*(\S+)", result.stdout)
                if not imports_cache[digest]:
                    raise ValueError("No PE imports: " + str(binary))
            relative = binary.relative_to(bundle)
            base = bundle / relative.parts[0] if relative.parts[0] in worker_dirs else bundle
            names = imports_cache[digest]
            report["imports"].append({"binary": str(relative), "sha256": digest, "names": names})
            for name in names:
                if name.lower().startswith(("api-ms-win-", "ext-ms-win-")) or (system / name).is_file():
                    report["systemImports"].append(name)
                    continue
                local = next((p for p in (base / name, binary.parent / name) if p.is_file()), None)
                if local is None:
                    candidates = [p for p in (qt / "bin" / name, compiler / name) if p.is_file()]
                    if candidates:
                        if len({sha256(p) for p in candidates}) != 1:
                            raise ValueError("Ambiguous Qt/compiler dependency: " + name)
                        local = base / name
                        copy(candidates[0], local)
                    else:
                        report["missing"].append({"binary": str(relative), "name": name})
                        continue
                queue.append(local)
        if report["missing"]:
            raise ValueError("Unresolved staged PE dependencies")
        report["staticDependencyClosurePassed"] = True

        isolated = {k: os.environ[k] for k in ("SystemRoot", "WINDIR", "TEMP", "TMP") if k in os.environ}
        isolated.update(PATH=os.pathsep.join((str(bundle), str(system), str(system.parent))),
                        QT_PLUGIN_PATH=str(bundle), QML_IMPORT_PATH=str(bundle / "qml"))
        cli = bundle / "media-processing"
        for name, option in (("ffmpeg", "-version"), ("ffmpeg", "-buildconf"), ("ffprobe", "-version")):
            with (output / (name + option + ".txt")).open("wb") as log:
                subprocess.run([str(cli / (name + ".exe")), option], cwd=cli, env=isolated,
                               stdout=log, stderr=subprocess.STDOUT, timeout=30, check=True)
        config = (output / "ffmpeg-buildconf.txt").read_text(encoding="utf-8", errors="replace")
        report["ffmpegOptions"] = re.findall(r"--(?:enable|disable)-[\w-]+", config)
        cache = (dependency_root / "media-mlt-plus/CMakeCache.txt").read_text(encoding="utf-8")
        report["mltOptions"] = dict(re.findall(r"^((?:GPL3?|MOD_\w+)):\w+=(.*)$", cache, re.MULTILINE))
        report["isolatedCliPassed"] = True
        report["pendingReleaseChecks"] = ["clean Windows installation and real device workflow",
            "Qt and embedded third-party component notice/source obligations", "FFmpeg embedded dependency source/notice obligations",
            "compiler runtime exceptions and replacement/relinking materials", "codec patent/distribution review"]
        report["status"] = "passed-local-static-and-cli"
    except Exception as error:
        report["error"] = str(error)
    finally:
        report["systemImports"] = sorted(set(report["systemImports"]), key=str.lower)
        report["files"] = [{"path": str(p.relative_to(bundle)), "bytes": p.stat().st_size, "sha256": sha256(p)}
                           for p in sorted(bundle.rglob("*")) if p.is_file()]
        report["totalBytes"] = sum(p["bytes"] for p in report["files"])
        (output / "manifest.json").write_text(json.dumps(report, ensure_ascii=False, indent=2), encoding="utf-8")
        print(json.dumps({k: report.get(k) for k in ("status", "error", "staticDependencyClosurePassed", "isolatedCliPassed", "totalBytes")}, ensure_ascii=False))
    return 0 if report["status"] == "passed-local-static-and-cli" else 1


if __name__ == "__main__":
    raise SystemExit(main())
