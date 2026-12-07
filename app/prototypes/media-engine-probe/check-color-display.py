"""验证显示转换的数值、色彩标签、混合合成及随机定位；不替代物理屏幕验收。"""

import argparse
import json
from pathlib import Path
import subprocess
import tempfile

import numpy as np
from PIL import Image

from colordisplayfixtures import (COUNT, HEIGHT, WIDTH, digest, expected_patches, make_source,
                                  reference_chain, run)


def require(condition, message):
    if not condition:
        raise ValueError(message)


def render(args, root, kind, order, label=None):
    output = root / f"{kind}-{label or order}.rgba64"
    command = [args.probe, root, kind, order, output]
    run(command, log=Path(str(output) + ".log"))
    receipt = json.loads(Path(str(output) + ".json").read_text(encoding="utf-8"))
    positions = [frame["position"] for frame in receipt["frames"]]
    repeats = 1 if order == "sequential" else 2
    require(sorted(positions) == sorted(list(range(COUNT)) * repeats), "Frame identity/count changed")
    raw = output.read_bytes()
    require(len(raw) == len(positions) * WIDTH * HEIGHT * 8, "Output byte size changed")
    pictures = np.frombuffer(raw, dtype="<u2").reshape(len(positions), HEIGHT, WIDTH, 4)
    ordered = np.empty((COUNT, HEIGHT, WIDTH, 4), dtype=np.uint16)
    seen = set()
    for frame, position in zip(pictures, positions):
        if position in seen:
            require(np.array_equal(frame, ordered[position]), "Same-frame repeated seek changed pixels")
        ordered[position] = frame
        seen.add(position)
    require(np.all(ordered[:, :, :, 3] == 65535), "Opaque display alpha changed")
    for frame in (0, 5, 11):
        Image.fromarray(np.rint(ordered[frame] / 257).astype(np.uint8)).save(root / f"{kind}-{order}-{frame}.png")
    return ordered


def inspect_patches(actual, kind):
    errors = []
    for frame in range(COUNT):
        reference = expected_patches(kind, frame)
        observed = actual[frame, 30::60, 20::40, :3]
        error = int(np.abs(observed.astype(int) - reference.astype(int)).max())
        errors.append(error)
        require(error <= 8, f"{kind} independent transfer/primaries reference error {error}/65535 at frame {frame}")
    # 灰阶须单调且有足够不同等级，错误标签、全黑/全白输出不能通过。
    gray = actual[0, 30, 20::40, :3].astype(int)
    require(np.all(np.diff(gray[:, 0]) > 0) and int(np.max(np.ptp(gray, axis=1))) <= 2,
            "Grayscale monotonicity/neutrality failed")
    return {"maxError16Bit": max(errors), "patches": COUNT * 24, "channelSamples": COUNT * 24 * 3,
            "grayRgb16": gray.tolist()}


def full_reference(args, root, kind, actual):
    command = [args.ffmpeg, "-nostdin", "-v", "error", "-i", root / (kind + ".mkv"),
               "-vf", reference_chain(kind), "-pix_fmt", "gbrp16le", "-f", "rawvideo", "pipe:1"]
    data = run(command)
    require(len(data) == COUNT * WIDTH * HEIGHT * 6, "CLI reference frame count changed")
    planes = np.frombuffer(data, dtype="<u2").reshape(COUNT, 3, HEIGHT, WIDTH)
    expected = np.stack((planes[:, 2], planes[:, 0], planes[:, 1]), axis=-1)
    error = int(np.abs(actual[:, :, :, :3].astype(int) - expected.astype(int)).max())
    require(error <= 1, f"MLT/libavfilter chain differs from isolated CLI reference: {error}")
    return {"maxError16Bit": error, "command": [str(value) for value in command],
            "scope": "same underlying zscale/tonemap; pipeline comparison, not independent algorithm"}


def conversion_rejections(args, root, kind, actual):
    cases = [("reduced-to-eight-bit", np.rint(actual / 257).astype(np.uint16) * 257)]
    wrong = root / (kind + "-wrong-gamma.gbrp16")
    command = [args.ffmpeg, "-nostdin", "-n", "-v", "error", "-i", root / (kind + ".mkv"),
        "-vf", reference_chain(kind).replace("transfer=iec61966-2-1", "transfer=bt709"),
        "-pix_fmt", "gbrp16le", "-f", "rawvideo", wrong]
    run(command, log=root / (kind + "-wrong-gamma.log"))
    planes = np.fromfile(wrong, dtype="<u2").reshape(COUNT, 3, HEIGHT, WIDTH)
    bad = actual.copy()
    bad[:, :, :, :3] = np.stack((planes[:, 2], planes[:, 0], planes[:, 1]), axis=-1)
    cases.append(("wrong-output-transfer", bad))
    if kind != "sdr":
        path = root / (kind + "-no-tonemap.gbrp16")
        command = [args.ffmpeg, "-nostdin", "-n", "-v", "error", "-i", root / (kind + ".mkv"),
            "-vf", reference_chain(kind).replace("tonemap=reinhard:param=0.5:desat=0:peak=10,", ""),
            "-pix_fmt", "gbrp16le", "-f", "rawvideo", path]
        run(command, log=root / (kind + "-no-tonemap.log"))
        planes = np.fromfile(path, dtype="<u2").reshape(COUNT, 3, HEIGHT, WIDTH)
        bad = actual.copy()
        bad[:, :, :, :3] = np.stack((planes[:, 2], planes[:, 0], planes[:, 1]), axis=-1)
        cases.append(("HDR-without-tonemap", bad))
    rejected = []
    for name, bad in cases:
        try:
            inspect_patches(bad, kind)
        except ValueError as error:
            require("reference error" in str(error), "Conversion counterexample failed for unrelated reason")
            rejected.append({"case": name, "reason": str(error)})
        else:
            raise ValueError("Invalid conversion passed: " + name)
    return rejected


def rejection_checks(args, root):
    results = []
    for name, options, expected in (("unknown", {"unknown": True}, "unsupported or unknown"),
            ("interlaced", {"interlaced": True}, "color/scan attributes")):
        make_source(args.ffmpeg, root, "sdr", name=name, **options)
        output = root / (name + "-must-not-exist.rgba64")
        command = [str(v) for v in [args.probe, root, name, "sequential", output]]
        process = subprocess.run(command, capture_output=True, timeout=40)
        error = process.stderr.decode("utf-8", errors="replace")
        require(process.returncode == 1 and expected in error and not output.exists(),
                f"Unsupported source {name} was not rejected correctly: {error}")
        results.append({"case": name, "reason": error.strip(), "command": command,
                        "sourceSha256": digest(root / (name + ".mkv"))})
    # 容器声明逐行，后六帧实际隔行，必须在转换途中正常失败而非崩溃/发布部分结果。
    path = root / "mixedscan.mkv"
    filters = ("[0:v]split[a][b];[a]trim=end_frame=6,setfield=prog[a1];"
               "[b]trim=start_frame=6,setpts=PTS-STARTPTS,setfield=tff[b1];[a1][b1]concat=n=2:v=1:a=0[out]")
    command = [args.ffmpeg, "-nostdin", "-n", "-v", "error", "-i", root / "sdr.mkv", "-filter_complex", filters,
               "-map", "[out]", "-c:v", "ffv1", "-threads", "1", path]
    run(command)
    meta = json.loads(run([args.ffmpeg.with_name("ffprobe.exe"), "-v", "error", "-show_entries",
                          "stream=field_order:frame=interlaced_frame", "-of", "json", path]))
    require(meta["streams"][0]["field_order"] == "progressive"
            and [frame["interlaced_frame"] for frame in meta["frames"]] == [0] * 6 + [1] * 6,
            "Mixed scan negative fixture does not reach the intended decode failure")
    output = root / "mixedscan-must-not-exist.rgba64"
    tested = [str(value) for value in [args.probe, root, "mixedscan", "sequential", output]]
    process = subprocess.run(tested, capture_output=True, timeout=40)
    error = process.stderr.decode("utf-8", errors="replace")
    require(process.returncode == 1 and "decoded frame color/scan" in error and not output.exists(),
            f"Late scan change was not safely rejected: exit {process.returncode}; {error}")
    results.append({"case": "mixedscan", "reason": error.strip(), "command": tested,
                    "fixtureCommand": [str(value) for value in command], "metadata": meta, "sourceSha256": digest(path)})
    # 此后独立重试必须恢复，不复用失效转换器或残留失败状态。
    restored = render(args, root, "sequence", "sequential", "retry")
    require(np.array_equal(restored, np.fromfile(root / "sequence-sequential.rgba64", dtype="<u2")
        .reshape(COUNT, HEIGHT, WIDTH, 4)), "Valid sequence could not recover after failed source")
    results.append({"case": "retry-after-failure", "exact": True})
    return results


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--probe", type=Path, required=True)
    parser.add_argument("--ffmpeg", type=Path, required=True)
    parser.add_argument("--build", type=Path, required=True)
    parser.add_argument("--kind", choices=("sdr", "pq", "hlg", "mixed"), required=True)
    args = parser.parse_args()
    root = Path(tempfile.mkdtemp(prefix="color-display-" + args.kind + "-", dir=args.build.resolve()))
    result = {"status": "failed", "kind": args.kind, "directory": str(root), "sources": {}}
    try:
        colors = ("sdr", "pq", "hlg") if args.kind == "mixed" else (args.kind,)
        individual = {}
        for kind in colors:
            result["sources"][kind] = make_source(args.ffmpeg, root, kind)
            actual = render(args, root, kind, "sequential")
            require(np.array_equal(actual, render(args, root, kind, "shuffled")), "Random seek differs from continuous display")
            result[kind] = {"independentReference": inspect_patches(actual, kind),
                            "fullPipelineReference": full_reference(args, root, kind, actual), "randomSeekExact": True,
                            "conversionRejections": conversion_rejections(args, root, kind, actual)}
            individual[kind] = actual
        if args.kind == "mixed":
            sequence = render(args, root, "sequence", "sequential")
            expected = np.concatenate((individual["sdr"][:4], individual["pq"][4:8], individual["hlg"][8:]))
            require(np.array_equal(sequence, expected), "Mixed color trimmed sequence pixels differ")
            require(np.array_equal(sequence, render(args, root, "sequence", "shuffled")), "Mixed sequence random seek differs")
            blend = render(args, root, "blend", "sequential")
            reference = sum(value.astype(float) for value in individual.values()) / 3
            error = int(np.abs(blend.astype(int) - np.rint(reference).astype(int)).max())
            require(error <= 2, f"Display-space three-track composition differs: {error}")
            require(np.array_equal(blend, render(args, root, "blend", "shuffled")), "Mixed blend random seek differs")
            result["mixed"] = {"sequenceExact": True, "blendMaxError16Bit": error,
                "space": "encoded sRGB composition; not linear-light/HDR mastering"}
            result["rejections"] = rejection_checks(args, root)
        result["status"] = "passed"
    except Exception as error:
        result["error"] = str(error)
    finally:
        result["sourcesUnchanged"] = all(digest(root / (kind + ".mkv")) == value["sha256"]
                                          for kind, value in result["sources"].items())
        if not result["sourcesUnchanged"]:
            result.update(status="failed", error="Source changed during display conversion")
        result["outputDigests"] = {path.name: digest(path) for path in root.glob("*.rgba64")}
        (root / "result.json").write_text(json.dumps(result, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
        print(json.dumps({key: value for key, value in result.items() if key != "sources"}, ensure_ascii=False, indent=2))
    return 0 if result["status"] == "passed" else 1


if __name__ == "__main__":
    raise SystemExit(main())
