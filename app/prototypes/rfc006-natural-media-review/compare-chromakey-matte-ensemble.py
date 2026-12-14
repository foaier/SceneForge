#!/usr/bin/env python3
"""Evaluate a trained RGB/green-dominance matte blend on authorized plates.

This is an offline experiment. The blend weight and both component mattes are
selected using the paired cleaned plate for frame 00020, then frozen for the
neighboring stills and the separate contiguous motion sample (frames 60–70).
It does not modify or approve the product keyer.
"""

from __future__ import annotations

import argparse
import importlib.util
import json
from pathlib import Path
import sys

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
FEATHER_RADIUS = 3
PRODUCT_SIMILARITY = 0.23
PRODUCT_SOFTNESS = 0.08


def load_comparison_module(script: Path):
    spec = importlib.util.spec_from_file_location("chromakey_model_comparison", script)
    if spec is None or spec.loader is None:
        raise RuntimeError(f"cannot load comparison helpers: {script}")
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def key_color(source: np.ndarray) -> np.ndarray:
    left, top, right, bottom = SAMPLE_REGION
    patch = source[top:bottom, left:right, :3]
    return np.array([np.median(patch[..., channel]) for channel in range(3)], dtype=np.float32)


def make_component_mattes(module, source: np.ndarray, color: np.ndarray, models: dict[str, object]):
    rgb = source[..., :3]
    mattes = {}
    for model_name in ("srgb_rgb_distance", "green_dominance"):
        model = models[model_name]
        distance = module.matte_score(rgb, color, model_name)
        alpha = module.smooth_matte(distance, model["threshold"], model["width"])
        mattes[model_name] = module.product_feather(alpha, FEATHER_RADIUS)
    return mattes


def pair_data(module, media_dir: Path, pair: tuple[str, str]):
    source_path, reference_path = (media_dir / name for name in pair)
    source, source_hash = module.load_rgba64(source_path)
    reference, reference_hash = module.load_rgba64(reference_path)
    return source, reference, {
        "source": source_path.name,
        "source_bytes": source_path.stat().st_size,
        "source_sha256": source_hash,
        "reference": reference_path.name,
        "reference_bytes": reference_path.stat().st_size,
        "reference_sha256": reference_hash,
    }


def objective(matte: np.ndarray, reference: np.ndarray, roi: np.ndarray, soft_edge: np.ndarray) -> float:
    alpha = reference[..., 3]
    roi_error = np.abs(matte[roi] - alpha[roi]).mean()
    edge_error = np.abs(matte[soft_edge] - alpha[soft_edge]).mean()
    return 0.5 * float(roi_error) + 0.5 * float(edge_error)


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("media_dir", type=Path, help="directory containing the checked RGBA64 sidecars")
    parser.add_argument("model_report", type=Path, help="JSON report from compare-chromakey-models.py")
    parser.add_argument("output", type=Path, help="JSON report destination")
    args = parser.parse_args()

    sys.dont_write_bytecode = True
    module = load_comparison_module(Path(__file__).with_name("compare-chromakey-models.py"))
    model_report = json.loads(args.model_report.read_text(encoding="utf-8"))
    models = model_report["models"]

    source, reference, training_files = pair_data(module, args.media_dir, STATIC_PAIRS["00020"])
    training_color = key_color(source)
    roi, soft_edge = module.make_masks(reference)
    components = make_component_mattes(module, source, training_color, models)

    candidate_weights = np.linspace(0.0, 1.0, 21)
    objectives = [
        objective(weight * components["srgb_rgb_distance"]
                  + (1.0 - weight) * components["green_dominance"], reference, roi, soft_edge)
        for weight in candidate_weights
    ]
    best_index = min(range(len(objectives)), key=lambda index: (objectives[index], candidate_weights[index]))
    best_weight = float(candidate_weights[best_index])

    evaluations: dict[str, object] = {}
    motion_frames: dict[str, dict[str, np.ndarray]] = {}
    all_pairs = {**STATIC_PAIRS, **MOTION_PAIRS}
    for frame_id, pair in all_pairs.items():
        frame_source, frame_reference, files = pair_data(module, args.media_dir, pair)
        color = key_color(frame_source)
        matte_components = make_component_mattes(module, frame_source, color, models)
        ensemble = best_weight * matte_components["srgb_rgb_distance"] + (1.0 - best_weight) * matte_components["green_dominance"]
        baseline_distance = module.matte_score(frame_source[..., :3], color, "srgb_rgb_distance")
        baseline = module.product_feather(
            module.smooth_matte(baseline_distance, PRODUCT_SIMILARITY, PRODUCT_SOFTNESS), FEATHER_RADIUS
        )
        frame_roi, frame_edge = module.make_masks(frame_reference)
        baseline_metrics = module.score_metrics(
            baseline, frame_source[..., :3], frame_reference, frame_roi, frame_edge
        )
        ensemble_metrics = module.score_metrics(
            ensemble, frame_source[..., :3], frame_reference, frame_roi, frame_edge
        )
        evaluations[frame_id] = {
            "files": files,
            "key_color": [float(channel) for channel in color],
            "product_style_baseline": baseline_metrics,
            "trained_ensemble": ensemble_metrics,
            "delta_vs_product_style": {
                metric: ensemble_metrics[metric] - baseline_metrics[metric]
                for metric in baseline_metrics
            },
        }
        if frame_id.startswith("motion_"):
            motion_frames[frame_id] = {
                "baseline": baseline,
                "ensemble": ensemble,
                "reference_alpha": frame_reference[..., 3],
                "roi": frame_roi,
                "soft_edge": frame_edge,
            }

    temporal_pairs: dict[str, object] = {}
    ordered_motion_frames = sorted(motion_frames)
    for earlier_id, later_id in zip(ordered_motion_frames, ordered_motion_frames[1:]):
        earlier = motion_frames[earlier_id]
        later = motion_frames[later_id]
        roi_union = earlier["roi"] | later["roi"]
        edge_union = earlier["soft_edge"] | later["soft_edge"]
        reference_delta = later["reference_alpha"] - earlier["reference_alpha"]
        pair_result: dict[str, object] = {}
        for matte_name in ("baseline", "ensemble"):
            predicted_delta = later[matte_name] - earlier[matte_name]
            temporal_error = np.abs(predicted_delta - reference_delta)
            pair_result[matte_name] = {
                "person_roi_temporal_alpha_mae": float(temporal_error[roi_union].mean()),
                "soft_edge_temporal_alpha_mae": float(temporal_error[edge_union].mean()),
            }
        pair_result["delta_ensemble_minus_baseline"] = {
            metric: pair_result["ensemble"][metric] - pair_result["baseline"][metric]
            for metric in pair_result["baseline"]
        }
        temporal_pairs[f"{earlier_id}_to_{later_id}"] = pair_result

    temporal_summary: dict[str, object] = {}
    for matte_name in ("baseline", "ensemble"):
        temporal_summary[matte_name] = {
            metric: float(np.mean([
                pair[matte_name][metric]
                for pair in temporal_pairs.values()
            ]))
            for metric in ("person_roi_temporal_alpha_mae", "soft_edge_temporal_alpha_mae")
        }
    temporal_summary["delta_ensemble_minus_baseline"] = {
        metric: temporal_summary["ensemble"][metric] - temporal_summary["baseline"][metric]
        for metric in temporal_summary["baseline"]
    }

    report = {
        "purpose": "offline learned matte ensemble comparison; not a product quality pass",
        "reference": "paired Blender Mango cleaned-plate alpha; sample-specific only",
        "model_report": {
            "file": args.model_report.name,
            "sha256": module.sha256(args.model_report),
        },
        "training": {
            "frame": "00020",
            "files": training_files,
            "key_color_sample_region": list(SAMPLE_REGION),
            "component_models": {
                name: {
                    "threshold": models[name]["threshold"],
                    "width": models[name]["width"],
                }
                for name in ("srgb_rgb_distance", "green_dominance")
            },
            "candidate_ensemble_weights_srgb": [float(weight) for weight in candidate_weights],
            "objective_by_weight": [float(value) for value in objectives],
            "selected_srgb_alpha_weight": best_weight,
            "selected_training_objective": objectives[best_index],
            "feather_radius": FEATHER_RADIUS,
        },
        "product_style_baseline": {
            "similarity": PRODUCT_SIMILARITY,
            "softness": PRODUCT_SOFTNESS,
            "feather_radius": FEATHER_RADIUS,
        },
        "evaluations": evaluations,
        "temporal_motion_evaluation": {
            "definition": "MAE of predicted frame-to-frame alpha change versus paired cleaned-plate alpha change",
            "scope": "union of per-frame person ROI, or union of reference soft-edge pixels, in adjacent sampled frames",
            "pairs": temporal_pairs,
            "mean": temporal_summary,
        },
        "limitations": [
            "the blend weight and component thresholds/widths are selected using one paired cleaned-plate frame",
            "the 11-frame motion sample is contiguous and comes from the same shot, so it is not an independent production-wide sample",
            "the selected ensemble is not directly controlled by the product similarity/softness parameters",
            "cleaned-plate alpha is a reference for these frames, not an artistic or production-wide truth",
            "the ensemble is not adopted by the product from this experiment",
        ],
    }

    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text(json.dumps(report, ensure_ascii=False, indent=2, sort_keys=True, allow_nan=False) + "\n", encoding="utf-8")
    print(json.dumps({
        "output": str(args.output),
        "frames": len(evaluations),
        "selected_srgb_alpha_weight": best_weight,
        "training_objective": objectives[best_index],
    }, ensure_ascii=False))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
