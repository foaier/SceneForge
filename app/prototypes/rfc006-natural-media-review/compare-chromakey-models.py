#!/usr/bin/env python3
"""Compare simple chroma-key matte scores against authorized cleaned plates.

This is an offline experiment, not a product keyer or a quality sign-off. It
fits one threshold and transition width on source frame 00020, then evaluates
the unchanged settings on frames 00000 and 00040.
"""

from __future__ import annotations

import argparse
import hashlib
import json
from pathlib import Path
import numpy as np


WIDTH = 1920
HEIGHT = 1012
PIXELS = WIDTH * HEIGHT
RAW_BYTES = PIXELS * 8
FRAME_PAIRS = {
    "00000": ("source_00000_srgb16.rgba64", "cleaned_0001_srgb16.rgba64"),
    "00020": ("source_00020_srgb16.rgba64", "cleaned_0021_srgb16.rgba64"),
    "00040": ("source_00040_srgb16.rgba64", "cleaned_0041_srgb16.rgba64"),
}
SAMPLE_REGION = (1120, 260, 1340, 520)


def sha256(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for block in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(block)
    return digest.hexdigest()


def load_rgba64(path: Path) -> tuple[np.ndarray, str]:
    if path.stat().st_size != RAW_BYTES:
        raise ValueError(f"unexpected RGBA64 length: {path}")
    digest = sha256(path)
    pixels = np.fromfile(path, dtype="<u2").reshape(HEIGHT, WIDTH, 4)
    return pixels.astype(np.float32) / 65535.0, digest


def linear_srgb(value: np.ndarray) -> np.ndarray:
    return np.where(value <= 0.04045, value / 12.92, ((value + 0.055) / 1.055) ** 2.4)


def matte_score(rgb: np.ndarray, key: np.ndarray, model: str) -> np.ndarray:
    red, green, blue = (rgb[..., index] for index in range(3))
    key_red, key_green, key_blue = (float(key[index]) for index in range(3))
    luminance_sum = np.maximum(red + green + blue, 1e-5)
    key_sum = max(key_red + key_green + key_blue, 1e-5)

    if model == "srgb_rgb_distance":
        return np.sqrt(((rgb - key) ** 2).sum(axis=2) / 3.0)
    if model == "linear_rgb_distance":
        return np.sqrt(((linear_srgb(rgb) - linear_srgb(key)) ** 2).sum(axis=2) / 3.0)
    if model == "chromaticity_distance":
        chromaticity = rgb / luminance_sum[..., None]
        return np.sqrt(((chromaticity - key / key_sum) ** 2).sum(axis=2) / 2.0)
    if model == "green_dominance":
        return -np.maximum(green - red, green - blue)
    if model == "relative_green_dominance":
        return -np.maximum(green - red, green - blue) / luminance_sum
    if model == "opponent_distance":
        return np.sqrt(
            (green - red - (key_green - key_red)) ** 2
            + (green - blue - (key_green - key_blue)) ** 2
        )
    if model == "relative_opponent_distance":
        chroma = np.stack(((green - red) / luminance_sum, (green - blue) / luminance_sum), axis=2)
        key_chroma = np.array(
            [(key_green - key_red) / key_sum, (key_green - key_blue) / key_sum], dtype=np.float32
        )
        return np.sqrt(((chroma - key_chroma) ** 2).sum(axis=2) / 2.0)
    raise ValueError(f"unknown matte model: {model}")


def smooth_matte(score: np.ndarray, threshold: float, width: float) -> np.ndarray:
    if width <= 1e-7:
        return (score > threshold).astype(np.float32)
    position = np.clip((score - threshold) / width, 0.0, 1.0)
    return position * position * (3.0 - 2.0 * position)


def box_blur_axis(values: np.ndarray, radius: int, axis: int) -> np.ndarray:
    if radius <= 0:
        return values
    arranged = np.moveaxis(values, axis, -1)
    padded = np.pad(arranged, [(0, 0)] * (arranged.ndim - 1) + [(radius, radius)], mode="edge")
    cumulative = np.cumsum(padded, axis=-1, dtype=np.float32)
    cumulative = np.concatenate((np.zeros_like(cumulative[..., :1]), cumulative), axis=-1)
    window = 2 * radius + 1
    blurred = (cumulative[..., window:] - cumulative[..., :-window]) / window
    return np.moveaxis(blurred, -1, axis)


def product_feather(matte: np.ndarray, radius: int = 3) -> np.ndarray:
    return box_blur_axis(box_blur_axis(matte, radius, 1), radius, 0)


def make_masks(reference: np.ndarray) -> tuple[np.ndarray, np.ndarray]:
    alpha = reference[..., 3]
    foreground_y, foreground_x = np.nonzero(alpha > 512 / 65535)
    if foreground_x.size == 0:
        raise ValueError("cleaned plate has no foreground alpha")
    left = max(0, int(foreground_x.min()) - 24)
    right = min(WIDTH, int(foreground_x.max()) + 25)
    top = max(0, int(foreground_y.min()) - 24)
    bottom = min(HEIGHT, int(foreground_y.max()) + 25)
    roi = np.zeros((HEIGHT, WIDTH), dtype=bool)
    roi[top:bottom, left:right] = True
    soft_edge = (alpha > 512 / 65535) & (alpha < 65023 / 65535)
    return roi, soft_edge


def score_metrics(
    matte: np.ndarray, source: np.ndarray, reference: np.ndarray, roi: np.ndarray, soft_edge: np.ndarray
) -> dict[str, float]:
    expected = reference[..., 3]
    predicted = matte >= 0.5
    truth = expected >= 0.5
    intersection = np.logical_and(predicted, truth).sum()
    union = np.logical_or(predicted, truth).sum()
    red, green, blue = (source[..., index] for index in range(3))
    strong_green = (green > red * 1.2) & (green > blue * 1.2)
    return {
        "person_roi_alpha_mae": float(np.abs(matte[roi] - expected[roi]).mean()),
        "soft_edge_alpha_mae": float(np.abs(matte[soft_edge] - expected[soft_edge]).mean()),
        "global_iou": float(intersection / max(1, union)),
        "strong_green_opaque_fraction": float((predicted[strong_green]).mean()),
    }


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("media_dir", type=Path, help="directory containing the checked RGBA64 sidecars")
    parser.add_argument("output", type=Path, help="JSON report destination")
    parser.add_argument("--sample-step", type=int, default=6, help="training stride; default 6 pixels")
    args = parser.parse_args()
    if args.sample_step < 1 or args.sample_step > 64:
        raise ValueError("sample-step must be between 1 and 64")

    frames: dict[str, dict[str, object]] = {}
    for frame, (source_name, reference_name) in FRAME_PAIRS.items():
        source, source_hash = load_rgba64(args.media_dir / source_name)
        reference, reference_hash = load_rgba64(args.media_dir / reference_name)
        left, top, right, bottom = SAMPLE_REGION
        patch = source[top:bottom, left:right, :3]
        key = np.array([np.median(patch[..., channel]) for channel in range(3)], dtype=np.float32)
        roi, soft_edge = make_masks(reference)
        frames[frame] = {
            "source": source,
            "reference": reference,
            "key": key,
            "roi": roi,
            "soft_edge": soft_edge,
            "source_sha256": source_hash,
            "reference_sha256": reference_hash,
            "key_color": [float(value) for value in key],
        }

    training = frames["00020"]
    train_source = training["source"]
    train_reference = training["reference"]
    train_roi = training["roi"]
    train_edge = training["soft_edge"]
    step = args.sample_step
    train_rgb = train_source[::step, ::step, :3]
    train_alpha = train_reference[::step, ::step, 3]
    train_roi_sample = train_roi[::step, ::step]
    train_edge_sample = train_edge[::step, ::step]

    models = (
        "srgb_rgb_distance",
        "linear_rgb_distance",
        "chromaticity_distance",
        "green_dominance",
        "relative_green_dominance",
        "opponent_distance",
        "relative_opponent_distance",
    )
    results: dict[str, object] = {}
    for model in models:
        training_score = matte_score(train_rgb, training["key"], model)
        lower, upper = np.percentile(training_score, [1, 99])
        thresholds = np.linspace(lower, upper, 81)
        widths = np.linspace(max((upper - lower) * 0.003, 1e-5), (upper - lower) * 0.30, 24)
        best: tuple[float, float, float] | None = None
        for threshold in thresholds:
            for width in widths:
                predicted = smooth_matte(training_score, float(threshold), float(width))
                roi_mae = np.abs(predicted[train_roi_sample] - train_alpha[train_roi_sample]).mean()
                edge_mae = np.abs(predicted[train_edge_sample] - train_alpha[train_edge_sample]).mean()
                objective = 0.5 * float(roi_mae) + 0.5 * float(edge_mae)
                candidate = (objective, float(threshold), float(width))
                if best is None or candidate < best:
                    best = candidate
        assert best is not None
        objective, threshold, width = best
        evaluation: dict[str, object] = {}
        for frame_id, frame in frames.items():
            source = frame["source"]
            reference = frame["reference"]
            score = matte_score(source[..., :3], frame["key"], model)
            matte = product_feather(smooth_matte(score, threshold, width), radius=3)
            evaluation[frame_id] = score_metrics(matte, source[..., :3], reference, frame["roi"], frame["soft_edge"])
        results[model] = {
            "threshold": threshold,
            "width": width,
            "training_objective": objective,
            "evaluation": evaluation,
        }

    baseline: dict[str, object] = {}
    for frame_id, frame in frames.items():
        source = frame["source"]
        rgb = source[..., :3]
        distance = np.sqrt(((rgb - frame["key"]) ** 2).sum(axis=2) / 3.0)
        matte = product_feather(smooth_matte(distance, 0.23, 0.08), radius=3)
        baseline[frame_id] = score_metrics(
            matte, rgb, frame["reference"], frame["roi"], frame["soft_edge"]
        )

    report = {
        "purpose": "exploratory matte-score comparison; not a product quality pass",
        "training_frame": "00020",
        "held_out_frames": ["00000", "00040"],
        "training_stride": step,
        "reference": "paired Blender Mango cleaned-plate alpha; sample-specific only",
        "key_color_sample_region": list(SAMPLE_REGION),
        "post_filter": "product-style separable edge-extended box feather, radius 3 pixels",
        "files": {
            frame_id: {
                "source": FRAME_PAIRS[frame_id][0],
                "source_sha256": frame["source_sha256"],
                "reference": FRAME_PAIRS[frame_id][1],
                "reference_sha256": frame["reference_sha256"],
            }
            for frame_id, frame in frames.items()
        },
        "current_product_style_baseline": {
            "similarity": 0.23,
            "softness": 0.08,
            "feather_radius": 3,
            "evaluation": baseline,
        },
        "models": results,
        "limitations": [
            "threshold and width are fitted on one frame and reused unchanged on two neighboring held-out frames",
            "cleaned-plate alpha is a reference for these frames, not an artistic or production-wide truth",
            "no model is adopted by the product from this experiment",
        ],
    }
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text(json.dumps(report, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    print(json.dumps({"output": str(args.output), "models": len(results), "baseline": baseline}, ensure_ascii=False))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
