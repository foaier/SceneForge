#!/usr/bin/env python3
"""Fit chroma-key mattes across sampled frames and report temporal holdouts.

This offline experiment uses paired Blender Mango cleaned-plate alpha for one
shot. It fits score thresholds/widths on early still/motion frames, then tests
unchanged settings on later frames. It is not a product change or acceptance.
"""

from __future__ import annotations

import argparse
import hashlib
import importlib.util
import json
from pathlib import Path

import numpy as np


STATIC_PAIRS = {
    "00000": ("source_00000_srgb16.rgba64", "cleaned_0001_srgb16.rgba64"),
    "00020": ("source_00020_srgb16.rgba64", "cleaned_0021_srgb16.rgba64"),
    "00040": ("source_00040_srgb16.rgba64", "cleaned_0041_srgb16.rgba64"),
}
MOTION_PAIRS = {
    f"motion_{frame:05d}": (
        f"motion_source_{frame:05d}_srgb16.rgba64",
        f"motion_cleaned_{frame + 1:04d}_srgb16.rgba64",
    )
    for frame in range(60, 71)
}
SAMPLE_REGION = (1120, 260, 1340, 520)
TRAIN_FRAMES = {"00000", "00020", *(f"motion_{frame:05d}" for frame in range(60, 67))}
TEST_FRAMES = {"00040", *(f"motion_{frame:05d}" for frame in range(67, 71))}
MODELS = ("srgb_rgb_distance", "green_dominance", "opponent_distance", "chromaticity_distance")
PRODUCT_SIMILARITY = 0.23
PRODUCT_SOFTNESS = 0.08
FEATHER_RADIUS = 3
SAMPLE_STEP = 8


def load_helpers():
    path = Path(__file__).with_name("compare-chromakey-models.py")
    spec = importlib.util.spec_from_file_location("chromakey_model_helpers", path)
    if spec is None or spec.loader is None:
        raise RuntimeError(f"cannot load comparison helpers: {path}")
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def digest_file(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for block in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(block)
    return digest.hexdigest()


def frame_pairs():
    return {**STATIC_PAIRS, **MOTION_PAIRS}


def load_sample(module, media_dir: Path, frame_id: str):
    source_name, reference_name = frame_pairs()[frame_id]
    source_path, reference_path = media_dir / source_name, media_dir / reference_name
    source, source_hash = module.load_rgba64(source_path)
    reference, reference_hash = module.load_rgba64(reference_path)
    key_patch = source[SAMPLE_REGION[1]:SAMPLE_REGION[3], SAMPLE_REGION[0]:SAMPLE_REGION[2], :3]
    key = np.array([np.median(key_patch[..., c]) for c in range(3)], dtype=np.float32)
    roi, edge = module.make_masks(reference)
    step = SAMPLE_STEP
    return {
        "source": source[..., :3][::step, ::step].copy(),
        "alpha": reference[..., 3][::step, ::step].copy(),
        "roi": roi[::step, ::step].copy(),
        "edge": edge[::step, ::step].copy(),
        "key": key,
        "files": {
            "source": source_name,
            "sourceSha256": source_hash,
            "reference": reference_name,
            "referenceSha256": reference_hash,
        },
    }


def objective(matte: np.ndarray, frame: dict[str, object]) -> float:
    alpha, roi, edge = frame["alpha"], frame["roi"], frame["edge"]
    if not np.any(roi) or not np.any(edge):
        raise ValueError("sample grid did not cover the person ROI and soft edge")
    roi_error = np.abs(matte[roi] - alpha[roi]).mean()
    edge_error = np.abs(matte[edge] - alpha[edge]).mean()
    return 0.5 * float(roi_error) + 0.5 * float(edge_error)


def fit_model(module, samples: dict[str, dict[str, object]], model: str):
    training = [samples[name] for name in sorted(TRAIN_FRAMES)]
    scores = [module.matte_score(frame["source"], frame["key"], model) for frame in training]
    joined = np.concatenate([score.reshape(-1) for score in scores])
    low, high = np.quantile(joined, [0.02, 0.98]).astype(float)
    span = max(high - low, 1e-5)
    thresholds = np.linspace(low, high, 41)
    widths = np.array([0.0, 0.01, 0.02, 0.04, 0.06, 0.09, 0.13, 0.18]) * span
    candidates = []
    for threshold in thresholds:
        for width in widths:
            losses = []
            for score, frame in zip(scores, training):
                if width <= 1e-7:
                    matte = (score > threshold).astype(np.float32)
                else:
                    position = np.clip((score - threshold) / width, 0.0, 1.0)
                    matte = position * position * (3.0 - 2.0 * position)
                losses.append(objective(matte, frame))
            candidates.append((float(np.mean(losses)), float(threshold), float(width)))
    candidates.sort(key=lambda item: (item[0], item[1], item[2]))
    return candidates[:3], {"scoreMinP02": low, "scoreMaxP98": high, "trainingCandidateCount": len(candidates)}


def evaluate_full(module, media_dir: Path, frame_id: str, model: str, threshold: float, width: float):
    source_name, reference_name = frame_pairs()[frame_id]
    source, source_hash = module.load_rgba64(media_dir / source_name)
    reference, reference_hash = module.load_rgba64(media_dir / reference_name)
    rgb = source[..., :3]
    key_patch = rgb[SAMPLE_REGION[1]:SAMPLE_REGION[3], SAMPLE_REGION[0]:SAMPLE_REGION[2]]
    key = np.array([np.median(key_patch[..., c]) for c in range(3)], dtype=np.float32)
    score = module.matte_score(rgb, key, model)
    matte = module.product_feather(module.smooth_matte(score, threshold, width), FEATHER_RADIUS)
    roi, edge = module.make_masks(reference)
    metrics = module.score_metrics(matte, rgb, reference, roi, edge)
    return metrics, {"sourceSha256": source_hash, "referenceSha256": reference_hash}


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("media_dir", type=Path, help="directory containing the checked RGBA64 sidecars")
    parser.add_argument("output", type=Path, help="JSON report destination")
    args = parser.parse_args()
    media_dir = args.media_dir.resolve()
    output = args.output.resolve()
    if output.exists():
        parser.error(f"refusing to overwrite existing report: {output}")
    module = load_helpers()
    all_names = sorted(frame_pairs())
    samples = {name: load_sample(module, media_dir, name) for name in all_names}
    if set(samples) != TRAIN_FRAMES | TEST_FRAMES:
        raise AssertionError("train/test split does not cover the loaded frames exactly")

    baselines = {}
    for name in all_names:
        metrics, hashes = evaluate_full(module, media_dir, name, "srgb_rgb_distance", PRODUCT_SIMILARITY, PRODUCT_SOFTNESS)
        baselines[name] = {"metrics": metrics, "files": hashes}

    fitted = {}
    for model in MODELS:
        candidates, range_info = fit_model(module, samples, model)
        candidate_reports = []
        for rank, (train_loss, threshold, width) in enumerate(candidates, start=1):
            frames = {}
            for name in all_names:
                metrics, hashes = evaluate_full(module, media_dir, name, model, threshold, width)
                frames[name] = {"metrics": metrics, "files": hashes}
            candidate_reports.append({
                "rankByTrainingLoss": rank,
                "trainingLossSampledWithoutPostFilter": train_loss,
                "threshold": threshold,
                "width": width,
                "frames": frames,
            })
        fitted[model] = {"search": range_info, "topCandidates": candidate_reports}

    report = {
        "purpose": "cross-frame threshold/width fit for one authorized shot; exploratory only",
        "reference": "paired Blender Mango cleaned-plate alpha; not an artistic or production-wide truth",
        "trainingFrames": sorted(TRAIN_FRAMES),
        "heldOutFrames": sorted(TEST_FRAMES),
        "keySampling": {"region": list(SAMPLE_REGION), "color": "median sRGB in each frame"},
        "fitSampling": {"stride": SAMPLE_STEP, "postFilterInFit": False, "featherRadiusDuringFullEvaluation": FEATHER_RADIUS},
        "productBaseline": {"model": "srgb_rgb_distance", "similarity": PRODUCT_SIMILARITY,
                            "softness": PRODUCT_SOFTNESS, "featherRadius": FEATHER_RADIUS, "frames": baselines},
        "models": fitted,
        "inputs": {name: samples[name]["files"] for name in all_names},
        "limitations": [
            "all train and held-out frames come from one shot and one lighting setup",
            "key color is sampled independently per frame, unlike an unanimated product key-color value",
            "threshold fitting uses a sparse grid and omits feathering; full-resolution results are reported separately",
            "the cleaned-plate alpha is a technical reference for these frames, not an acceptance threshold",
            "no fitted model or parameter is adopted by the product",
        ],
    }
    output.parent.mkdir(parents=True, exist_ok=True)
    output.write_text(json.dumps(report, ensure_ascii=False, indent=2, sort_keys=True, allow_nan=False) + "\n", encoding="utf-8")
    summary = {}
    for model, result in fitted.items():
        top = result["topCandidates"][0]
        test_metrics = [top["frames"][name]["metrics"] for name in sorted(TEST_FRAMES)]
        base_metrics = [baselines[name]["metrics"] for name in sorted(TEST_FRAMES)]
        summary[model] = {
            "fitThreshold": top["threshold"], "fitWidth": top["width"],
            "testMeanSoftEdgeMae": float(np.mean([item["soft_edge_alpha_mae"] for item in test_metrics])),
            "testMeanPersonRoiMae": float(np.mean([item["person_roi_alpha_mae"] for item in test_metrics])),
            "baselineTestMeanSoftEdgeMae": float(np.mean([item["soft_edge_alpha_mae"] for item in base_metrics])),
            "baselineTestMeanPersonRoiMae": float(np.mean([item["person_roi_alpha_mae"] for item in base_metrics])),
            "testMeanStrongGreenOpaqueFraction": float(np.mean([item["strong_green_opaque_fraction"] for item in test_metrics])),
        }
    print(json.dumps({"output": str(output), "trainingFrames": len(TRAIN_FRAMES),
                      "heldOutFrames": len(TEST_FRAMES), "summary": summary}, ensure_ascii=False))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
