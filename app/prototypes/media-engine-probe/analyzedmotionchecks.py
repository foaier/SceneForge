"""独立核验持久分析、跟踪丢失、局部修改及稳定结果。"""

import json
from pathlib import Path
import shutil
import subprocess

import numpy as np

from effectfixtures import COUNT, decode, digest, encode, run, shake_frames


def require(condition, message):
    if not condition:
        raise ValueError(message)


def analyze(args, root, kind):
    path = root / f"{kind}-analysis.json"
    run([args.probe, root, kind + "-analyze", "sequential", path], log=root / f"{kind}-analysis.log")
    result = json.loads(path.read_text(encoding="utf-8"))
    require(len(result["samples"]) == COUNT and result["opencv"] == "4.12.0", "Analysis version/count changed")
    return result


def corrected(root, kind, analysis, dx):
    copy = json.loads(json.dumps(analysis))
    copy["samples"][15]["x"] += dx
    copy["manualCorrection"] = {"frame": 15, "xDelta": dx, "sourceAnalysisSha256": digest(root / f"{kind}-analysis.json")}
    (root / f"{kind}-corrected.json").write_text(json.dumps(copy, indent=2) + "\n", encoding="utf-8")


def rejection_checks(args, root, kind, analysis):
    records = []
    for label in ("stale-source", "changed-source", "missing-frame", "out-of-range"):
        directory = root / ("reject-" + label)
        directory.mkdir()
        source = root / analysis["source"]
        if label == "changed-source":
            encode(args.ffmpeg, directory, source.stem, np.roll(decode(args.ffmpeg, source), 1, axis=0))
        else:
            shutil.copyfile(source, directory / source.name)
        copy = json.loads(json.dumps(analysis))
        if label == "stale-source":
            copy["sha256"] = "0" * 64
        elif label == "missing-frame":
            copy["samples"].pop(4)
        else:
            copy["samples"][4]["x"] = 1000
        (directory / f"{kind}-analysis.json").write_text(json.dumps(copy), encoding="utf-8")
        scenario = "tracking-enabled" if kind == "tracking" else "stabilize-analysis-enabled"
        output = directory / "must-not-exist.rgba"
        command = [str(value) for value in [args.probe, directory, scenario, "sequential", output]]
        result = subprocess.run(command, capture_output=True, timeout=30)
        error = result.stderr.decode("utf-8", errors="replace")
        expected = {"stale-source": "stale or incompatible", "changed-source": "stale or incompatible",
                    "missing-frame": "incomplete motion analysis",
                    "out-of-range": "invalid analysis number"}[label]
        require(result.returncode != 0 and expected in error and not output.exists(),
                f"Invalid {label} analysis was not rejected before output: {error}")
        records.append({"case": label, "reason": error.strip(), "command": command})
    return records


def check_tracking(args, root, results, render, near):
    analysis = analyze(args, root, "tracking")
    samples = analysis["samples"]
    require(all(sample["valid"] for sample in samples), "Known visible target was lost")
    errors = [max(abs(sample["x"] - (36 + 2 * sample["frame"])),
                  abs(sample["y"] - (60 + sample["frame"] // 5))) for sample in samples]
    require(max(errors) <= 3, f"KCF target localization error: {max(errors)}")
    base = decode(args.ffmpeg, root / "target.mkv")
    near(render(args, root, "tracking-disabled"), base, 0, "disabled tracking")
    actual = render(args, root, "tracking-enabled")
    near(render(args, root, "tracking-enabled", "shuffled"), actual, 0, "persisted tracking random seek")
    bounds = []
    for frame, sample in enumerate(samples):
        changed = np.any(actual[frame] != base[frame], axis=2)
        ys, xs = np.where(changed)
        require(len(xs) > 100, "Tracked overlay missing")
        actual_box = [int(xs.min()), int(ys.min()), int(xs.max() - xs.min() + 1), int(ys.max() - ys.min() + 1)]
        require(actual_box == [sample["x"], sample["y"], sample["w"], sample["h"]], "Marker does not follow persisted result")
        bounds.append(actual_box)
    corrected(root, "tracking", analysis, 4)
    revised = render(args, root, "tracking-corrected")
    changed_frames = np.flatnonzero(np.any(revised != actual, axis=(1, 2, 3))).tolist()
    require(changed_frames == [15], "Target correction leaked into other frames")
    near(render(args, root, "tracking-corrected", "shuffled"), revised, 0, "corrected tracking after reopen")
    lost = analyze(args, root, "tracking-lost")
    invalid = [sample["frame"] for sample in lost["samples"] if not sample["valid"]]
    require(invalid == list(range(23, COUNT)), f"Lost target not reported correctly: {invalid}")
    lost_picture = render(args, root, "tracking-lost-enabled")
    lost_source = decode(args.ffmpeg, root / "lost.mkv")
    near(lost_picture[23:], lost_source[23:], 0, "lost target must not display stale overlay")
    results.update({"algorithm": analysis["algorithm"], "maxTargetErrorPixels": max(errors),
        "trackedBounds": bounds, "correctedFrames": changed_frames, "lostFrames": invalid,
        "randomSeekExact": True, "rejections": rejection_checks(args, root, "tracking", analysis)})


def check_stabilization(args, root, results, render, near, displacement):
    analysis = analyze(args, root, "stabilize")
    require(all(sample["valid"] for sample in analysis["samples"]), "Known translation analysis was uncertain")
    truth = shake_frames()[1]
    error = max(max(abs(sample["x"] - target[0]), abs(sample["y"] - target[1]))
                for sample, target in zip(analysis["samples"], truth))
    require(error < 0.5, f"Translation estimate error exceeds half a pixel: {error}")
    base = decode(args.ffmpeg, root / "shake.mkv")
    near(render(args, root, "stabilize-analysis-disabled"), base, 0, "disabled translation stabilization")
    actual = render(args, root, "stabilize-analysis-enabled")
    near(render(args, root, "stabilize-analysis-enabled", "shuffled"), actual, 0, "analyzed stabilization random seek")
    residual = [displacement(frame, base[0]) for frame in actual]
    source_jitter = float(np.abs(np.diff(np.asarray(truth), axis=0)).mean())
    output_jitter = float(np.abs(np.diff(np.asarray(residual), axis=0)).mean())
    require(output_jitter < 1 and output_jitter < source_jitter * 0.6, "Analyzed stabilization failed to reduce jitter")
    corrected(root, "stabilize", analysis, 3)
    revised = render(args, root, "stabilize-analysis-corrected")
    changed_frames = np.flatnonzero(np.any(revised != actual, axis=(1, 2, 3))).tolist()
    require(changed_frames == [15], "Stabilization correction leaked into other frames")
    near(render(args, root, "stabilize-analysis-corrected", "shuffled"), revised, 0, "corrected stabilization after reopen")
    results.update({"algorithm": analysis["algorithm"], "maxEstimateErrorPixels": error,
        "sourceJitter": source_jitter, "outputJitter": output_jitter, "residualMotion": residual,
        "correctedFrames": changed_frames, "randomSeekExact": True,
        "rejections": rejection_checks(args, root, "stabilize", analysis),
        "scope": "translation relative to first frame; black exposed edges; no rotation/zoom/rolling shutter"})
