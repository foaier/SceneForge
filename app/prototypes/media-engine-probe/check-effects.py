"""逐像素验证效果组合、局部修正、关闭及定位；记录所有失败。"""

import argparse
import json
from pathlib import Path
import tempfile

import numpy as np
from PIL import Image

from effectfixtures import (COUNT, HEIGHT, WIDTH, decode, digest, mask_frames, picture_frames,
                            prepare, run, shake_frames, title_frames)
from analyzedmotionchecks import check_tracking, check_stabilization


def require(condition, message):
    if not condition:
        raise ValueError(message)


def render(args, root, scenario, order="sequential"):
    path = root / f"{scenario}-{order}.rgba"
    command = [args.probe, root, scenario, order, path]
    run(command, log=path.with_suffix(".log"))
    receipt = json.loads(path.with_suffix(".rgba.json").read_text(encoding="utf-8"))
    positions = receipt["positions"]
    repeats = 2 if order == "shuffled" else 1
    require(sorted(positions) == sorted(list(range(COUNT)) * repeats), "Missing or duplicate rendered frame")
    data = path.read_bytes()
    require(len(data) == len(positions) * WIDTH * HEIGHT * 4, "Wrong effect output size")
    frames = np.frombuffer(data, dtype=np.uint8).reshape(len(positions), HEIGHT, WIDTH, 4)
    ordered = np.empty((COUNT, HEIGHT, WIDTH, 4), dtype=np.uint8)
    seen = set()
    for index, position in enumerate(positions):
        if position in seen:
            near(frames[index], ordered[position], 0, "repeat seek to same frame")
        ordered[position] = frames[index]
        seen.add(position)
    for position in (0, 15, 30):
        Image.fromarray(ordered[position]).save(root / f"{scenario}-{order}-{position}.png")
    return ordered


def near(actual, expected, tolerance, label):
    errors = np.abs(actual.astype(np.float64) - expected.astype(np.float64))
    maximum = float(errors.max())
    require(maximum <= tolerance, f"{label}: max pixel error {maximum}, tolerance {tolerance}")
    return maximum


def mask_check(args, root, results):
    picture = decode(args.ffmpeg, root / "picture.mkv")
    baseline = render(args, root, "mask-baseline")
    expected_base = picture.copy()
    expected_base[:, :, :, :3] = np.floor(picture[:, :, :, :3] * 0.8 + 0.5).astype(np.uint8)
    results["baselineMaxError"] = near(baseline, expected_base, 0, "global adjustment")
    disabled = render(args, root, "mask-disabled")
    near(disabled, baseline, 0, "disabled mask must preserve other effects")
    variants = {}
    for variant in ("enabled", "corrected"):
        actual = render(args, root, "mask-" + variant)
        alpha = mask_frames(variant == "corrected")[:, :, :, 3:4] / 255.0
        strength = (0.25 + np.arange(COUNT) / 60.0)[:, None, None, None]
        processed = np.floor(baseline[:, :, :, :3] * strength + 0.5)
        expected = baseline.copy().astype(np.float64)
        expected[:, :, :, :3] = np.floor(baseline[:, :, :, :3] * (1 - alpha) + processed * alpha + 0.5)
        results[variant + "MaxError"] = near(actual, expected, 1, variant + " full mask composite")
        seek = render(args, root, "mask-" + variant, "shuffled")
        near(seek, actual, 0, "mask random seek")
        variants[variant] = actual
    changed = np.any(variants["corrected"] != variants["enabled"], axis=3)
    changed_frames = np.flatnonzero(changed.any(axis=(1, 2))).tolist()
    require(changed_frames == list(range(13, 18)), "Local correction affected the wrong frames")
    same_mask = mask_frames()[:, :, :, 3] == mask_frames(True)[:, :, :, 3]
    require(not np.any(changed & same_mask), "Local correction changed pixels outside edited mask")
    results.update({"framesPerVariant": COUNT, "pixelsPerVariant": COUNT * WIDTH * HEIGHT,
                    "correctedFrames": changed_frames, "disabledPreservesGlobalEffect": True,
                    "randomSeekExact": True})


def motion_check(args, root, results):
    base = decode(args.ffmpeg, root / "picture.mkv")
    title = title_frames()[0]
    near(render(args, root, "motion-disabled"), base, 0, "disabled motion")
    rendered = {}
    for variant in ("linear", "step", "rotate"):
        actual = render(args, root, "motion-" + variant)
        near(render(args, root, "motion-" + variant, "shuffled"), actual, 0, "motion random seek")
        rendered[variant] = actual
    samples = []
    for variant in ("linear", "step"):
        for frame in (0, 5, 15, 25, 30):
            t = (frame / 30) if variant == "linear" else (1 if frame == 30 else 0)
            x, y, scale, opacity = 60 * t, 30 * t, 1 - t / 2, 1 - t / 2
            # 内部纯色点检查位置、比例、透明度；远离文字和重采样边缘。
            px, py = round(x + 100 * scale), round(y + 62 * scale)
            expected = base[frame, py, px, :3] * (1 - opacity) + title[62, 100, :3] * opacity
            error = near(rendered[variant][frame, py, px, :3], expected, 1, "motion interior")
            # 从当前矩形之外取点，确保没有整帧覆盖背景。
            near(rendered[variant][frame, 160, 300], base[frame, 160, 300], 0, "motion background")
            samples.append({"variant": variant, "frame": frame, "x": px, "y": py, "maxError": error})
    near(rendered["rotate"][0], rendered["linear"][0], 0, "rotation origin")
    bounds = []
    for frame in (0, 15, 30):
        changed = np.max(np.abs(rendered["rotate"][frame, :, :, :3].astype(int)
                               - base[frame, :, :, :3].astype(int)), axis=2) > 20
        ys, xs = np.where(changed)
        require(len(xs) > 100, "Rotated title disappeared")
        bounds.append({"frame": frame, "width": int(xs.max() - xs.min() + 1),
                       "height": int(ys.max() - ys.min() + 1)})
    require(bounds[0]["width"] > 2 * bounds[0]["height"], "Unrotated geometry is wrong")
    require(bounds[2]["height"] > 2 * bounds[2]["width"], "90 degree rotation missing")
    require(not np.array_equal(rendered["rotate"][15], rendered["linear"][15]), "Midpoint rotation missing")
    require(not np.array_equal(rendered["linear"][15], rendered["step"][15]), "Step interpolation became linear")
    results.update({"interiorSamples": samples, "rotationBounds": bounds, "randomSeekExact": True,
                    "scope": "raster title composition; not editable text layout or HDR"})


def displacement(frame, reference):
    # 独立的相位相关仅用于测量残余位移，不使用滤镜提供的运动结果。
    a = frame[32:-32, 32:-32, 0].astype(float)
    b = reference[32:-32, 32:-32, 0].astype(float)
    product = np.fft.fft2(a - a.mean()) * np.conj(np.fft.fft2(b - b.mean()))
    correlation = np.fft.ifft2(product / np.maximum(np.abs(product), 1e-12)).real
    y, x = np.unravel_index(correlation.argmax(), correlation.shape)
    if x > a.shape[1] // 2:
        x -= a.shape[1]
    if y > a.shape[0] // 2:
        y -= a.shape[0]
    return int(x), int(y)


def stabilize_check(args, root, results):
    base = render(args, root, "stabilize-baseline")
    near(base, decode(args.ffmpeg, root / "shake.mkv"), 0, "stabilization baseline")
    near(render(args, root, "stabilize-disabled"), base, 0, "disabled stabilization")
    actual = render(args, root, "stabilize-enabled")
    source_motion = [displacement(frame, base[0]) for frame in base]
    require(source_motion == shake_frames()[1], "Independent motion measurement does not match truth")
    output_motion = [displacement(frame, base[0]) for frame in actual]
    source_jitter = float(np.abs(np.diff(np.asarray(source_motion), axis=0)).mean())
    output_jitter = float(np.abs(np.diff(np.asarray(output_motion), axis=0)).mean())
    results.update({"sourceMotion": source_motion, "outputMotion": output_motion,
                    "sourceJitter": source_jitter, "outputJitter": output_jitter})
    failures = []
    if output_jitter >= source_jitter * 0.6:
        failures.append("Stabilization did not sufficiently reduce known jitter")
    # 保留 FFmpeg 直接输出对照，用于区分上游滤镜与 MLT 适配问题。
    reference = root / "ffmpeg-reference.mkv"
    command = [args.ffmpeg, "-nostdin", "-n", "-v", "error", "-i", root / "shake.mkv", "-vf",
        "deshake=rx=16:ry=16:edge=blank:blocksize=8:contrast=20:search=exhaustive",
        "-an", "-c:v", "ffv1", "-threads", "1", reference]
    run(command, log=root / "ffmpeg-reference.log")
    reference_frames = decode(args.ffmpeg, reference)
    reference_motion = [displacement(frame, base[0]) for frame in reference_frames]
    results["ffmpegReference"] = {"motion": reference_motion,
        "jitter": float(np.abs(np.diff(np.asarray(reference_motion), axis=0)).mean()),
        "sha256": digest(reference)}
    try:
        shuffled = render(args, root, "stabilize-enabled", "shuffled")
        results["seekMaxError"] = int(np.abs(shuffled.astype(int) - actual.astype(int)).max())
        near(shuffled, actual, 0, "stateful stabilization random seek")
    except ValueError as error:
        failures.append(str(error))
    results["failures"] = failures
    require(not failures, "; ".join(failures))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--probe", type=Path, required=True)
    parser.add_argument("--ffmpeg", type=Path, required=True)
    parser.add_argument("--build", type=Path, required=True)
    parser.add_argument("--kind", choices=("mask", "motion", "stabilize", "tracking", "stabilize_analysis"), required=True)
    args = parser.parse_args()
    root = Path(tempfile.mkdtemp(prefix="effects-" + args.kind + "-", dir=args.build.resolve()))
    results = {"kind": args.kind, "status": "failed", "directory": str(root), "width": WIDTH,
               "height": HEIGHT, "frames": COUNT, "rate": "25/1"}
    originals = {}
    try:
        originals = prepare(args.ffmpeg, root, args.kind)
        results["sources"] = originals
        if args.kind == "tracking":
            check_tracking(args, root, results, render, near)
        elif args.kind == "stabilize_analysis":
            check_stabilization(args, root, results, render, near, displacement)
        else:
            {"mask": mask_check, "motion": motion_check, "stabilize": stabilize_check}[args.kind](args, root, results)
        results["status"] = "passed"
    except Exception as error:
        results["error"] = str(error)
    finally:
        results["sourcesUnchanged"] = all(digest(root / name) == value for name, value in originals.items())
        if not results["sourcesUnchanged"]:
            results.update(status="failed", error="Source changed during effect check")
        (root / "result.json").write_text(json.dumps(results, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
        print(json.dumps(results, ensure_ascii=False, indent=2), flush=True)
    return 0 if results["status"] == "passed" else 1


if __name__ == "__main__":
    raise SystemExit(main())
