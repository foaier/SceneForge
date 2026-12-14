#!/usr/bin/env python3
"""Audit completed RFC-006 sampled visual/audio reviewer labels without grading intent."""

from __future__ import annotations

import argparse
import csv
import hashlib
import json
import re
import sys
from collections import Counter
from datetime import datetime, timezone
from pathlib import Path


VISUAL_TRUTHS = {
    "truthNearBlack": "near_black",
    "truthRepeatedFrame": "repeated_preview_frame",
    "truthCameraJitter": "camera_jitter_risk",
    "truthMotionBlur": "motion_blur_risk",
    "truthSubtitleOcclusion": None,
    "truthAspectMismatch": None,
}
AUDIO_TRUTHS = [
    "truthAudibleDistortion",
    "truthDialogueMasking",
    "truthUnintendedSilence",
    "truthAudibleNoise",
]
VISUAL_COMMON = ["editorialIntent", "requiresCorrection", "reviewedBy"]
AUDIO_COMMON = ["audioVideoSyncAssessment", "audioEditorialIntent", "audioRequiresCorrection", "reviewedBy"]
BOOLEAN_LABELS = {"0", "1", "unclear"}
EDITORIAL_LABELS = {"intended", "unintended", "unclear"}
CORRECTION_LABELS = {"yes", "no", "unclear"}
SYNC_LABELS = {"synchronized", "audio_leads", "audio_lags", "unclear"}
EXPECTED_STARTS = [0, 1600, 3200, 4800, 6400, 8000, 9600, 11200, 12800, 14400, 16000, 17572]
EXPECTED_VIDEO_SHA256 = "f6cc309d0b14e3687d98c787abc111d814889b3920ea734e07cae376bb30866b"
EXPECTED_AUDIO_SHA256 = "8b8482ed217f251da8e6b03e9888e2fb8422a27f098f1ab8d324905626ecfc45"
VIDEO_SHA_COLUMN = "reviewVideoSha256"
AUDIO_SHA_COLUMN = "reviewAudioSha256"
RULE_SPLIT = re.compile(r"[;,\s]+")


def sha256_file(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for chunk in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(chunk)
    return digest.hexdigest()


def read_csv(path: Path) -> tuple[list[str], list[dict[str, str]]]:
    try:
        with path.open("r", encoding="utf-8-sig", newline="") as stream:
            reader = csv.DictReader(stream, strict=True)
            if not reader.fieldnames:
                raise ValueError(f"CSV header is missing: {path}")
            fields = list(reader.fieldnames)
            rows = list(reader)
    except (UnicodeDecodeError, csv.Error) as error:
        raise ValueError(f"Cannot read reviewer CSV {path}: {error}") from error
    if len(fields) != len(set(fields)):
        raise ValueError(f"CSV contains duplicate field names: {path}")
    for number, row in enumerate(rows, start=2):
        if None in row or any(value is None for value in row.values()):
            raise ValueError(f"CSV row {number} has a different number of columns: {path}")
    return fields, rows


def require_fields(fields: list[str], required: set[str], path: Path) -> None:
    missing = sorted(required - set(fields))
    if missing:
        raise ValueError(f"{path} is missing columns: {', '.join(missing)}")


def validate_hash_columns(rows: list[dict[str, str]], video_hash: str, audio_hash: str, source: str) -> None:
    for index, row in enumerate(rows, start=1):
        if row.get(VIDEO_SHA_COLUMN, "").lower() != video_hash.lower():
            raise ValueError(f"{source} row {index} is not pinned to the manifest review video.")
        if row.get(AUDIO_SHA_COLUMN, "").lower() != audio_hash.lower():
            raise ValueError(f"{source} row {index} is not pinned to the manifest review audio.")


def classify_field(rows: list[dict[str, str]], field: str, allowed: set[str]) -> dict:
    counts = Counter((row.get(field, "") or "").strip() for row in rows)
    invalid = {key: value for key, value in counts.items() if key and key not in allowed}
    if invalid:
        raise ValueError(f"Invalid values in {field}: {invalid}")
    reviewed = sum(counts[value] for value in allowed)
    return {
        "reviewed": reviewed,
        "unreviewed": counts[""],
        "labels": {label: counts[label] for label in sorted(allowed)},
        "complete": reviewed == len(rows),
    }


def confusion(rows: list[dict[str, str]], truth_field: str, rule: str) -> dict:
    tn = fp = fn = tp = 0
    unresolved = 0
    for row in rows:
        truth = (row.get(truth_field, "") or "").strip()
        if truth not in {"0", "1"}:
            unresolved += 1
            continue
        rules = {value for value in RULE_SPLIT.split(row.get("detectedRules", "")) if value}
        predicted = rule in rules
        if truth == "1" and predicted:
            tp += 1
        elif truth == "0" and predicted:
            fp += 1
        elif truth == "1":
            fn += 1
        else:
            tn += 1
    positives = tp + fn
    negatives = tn + fp
    predictions = tp + fp
    scored = tp + fp + fn + tn
    return {
        "rule": rule,
        "truthField": truth_field,
        "tp": tp,
        "fp": fp,
        "fn": fn,
        "tn": tn,
        "unresolvedOrUnclear": unresolved,
        "scoredLabels": scored,
        "precision": tp / predictions if predictions else None,
        "recall": tp / positives if positives else None,
        "specificity": tn / negatives if negatives else None,
        "interpretation": "Describes only the reviewed sample and this matching rule. It does not measure editorial intent, artistic quality, or footage outside the sample.",
    }


def expected_frame_rows() -> list[tuple[str, int]]:
    return [(f"{index + 1:02d}", frame) for index, start in enumerate(EXPECTED_STARTS) for frame in range(start, start + 48)]


def expected_audio_windows() -> list[tuple[str, int, int, int, int]]:
    result = []
    for index, start in enumerate(EXPECTED_STARTS):
        first_sample = start * 2000
        end_sample = (start + 48) * 2000
        result.append((f"{index + 1:02d}", start, start + 48, first_sample, end_sample))
    return result


def build_report(pack: Path, visual_path: Path, audio_path: Path) -> dict:
    manifest_path = pack / "manifest.json"
    manifest = json.loads(manifest_path.read_text(encoding="utf-8"))
    video_hash = manifest["inputs"]["reviewVideo"]["sha256"].lower()
    audio_hash = manifest["inputs"]["audioPcm"]["sha256"].lower()
    if video_hash != EXPECTED_VIDEO_SHA256 or audio_hash != EXPECTED_AUDIO_SHA256:
        raise ValueError("Manifest source hashes do not match the authorized natural review media.")
    if manifest["inputs"]["reviewVideo"].get("decodedFrameCount") != 17620:
        raise ValueError("Manifest does not describe the authorized 17,620-frame review film.")
    if manifest["inputs"]["labelTemplate"].get("rowCount") != 576:
        raise ValueError("Manifest does not describe the authorized 576-frame sample.")

    visual_fields, visual_rows = read_csv(visual_path)
    audio_fields, audio_rows = read_csv(audio_path)
    require_fields(visual_fields, set(VISUAL_TRUTHS) | set(VISUAL_COMMON) | {"sampleId", "sourceFrame", "detectedRules", "machineRawFrameRepeat", VIDEO_SHA_COLUMN, AUDIO_SHA_COLUMN}, visual_path)
    require_fields(audio_fields, set(AUDIO_TRUTHS) | set(AUDIO_COMMON) | {"sampleId", "firstFrame", "endFrame", "firstSample", "endSample", "productCueRules", VIDEO_SHA_COLUMN, AUDIO_SHA_COLUMN}, audio_path)
    validate_hash_columns(visual_rows, video_hash, audio_hash, "visual CSV")
    validate_hash_columns(audio_rows, video_hash, audio_hash, "audio CSV")

    if len(visual_rows) != 576 or len(audio_rows) != 12:
        raise ValueError(f"Expected 576 visual rows and 12 audio windows; found {len(visual_rows)} and {len(audio_rows)}.")
    for row, (sample_id, frame) in zip(visual_rows, expected_frame_rows()):
        if row.get("sampleId") != sample_id or int(row.get("sourceFrame", -1)) != frame:
            raise ValueError(f"Visual rows are missing, duplicated, or out of order near source frame {frame}.")
        if row.get("machineRawFrameRepeat") not in {"0", "1"}:
            raise ValueError(f"Visual row at frame {frame} has an invalid exact-frame-hash value.")
    for row, (sample_id, first, end, first_sample, end_sample) in zip(audio_rows, expected_audio_windows()):
        actual = (row.get("sampleId"), int(row.get("firstFrame", -1)), int(row.get("endFrame", -1)),
                  int(row.get("firstSample", -1)), int(row.get("endSample", -1)))
        if actual != (sample_id, first, end, first_sample, end_sample):
            raise ValueError(f"Audio windows are missing, duplicated, or out of order near frame {first}.")

    visual_labels = {field: classify_field(visual_rows, field, BOOLEAN_LABELS) for field in VISUAL_TRUTHS}
    visual_labels["editorialIntent"] = classify_field(visual_rows, "editorialIntent", EDITORIAL_LABELS)
    visual_labels["requiresCorrection"] = classify_field(visual_rows, "requiresCorrection", CORRECTION_LABELS)
    audio_labels = {field: classify_field(audio_rows, field, BOOLEAN_LABELS) for field in AUDIO_TRUTHS}
    audio_labels["audioVideoSyncAssessment"] = classify_field(audio_rows, "audioVideoSyncAssessment", SYNC_LABELS)
    audio_labels["audioEditorialIntent"] = classify_field(audio_rows, "audioEditorialIntent", EDITORIAL_LABELS)
    audio_labels["audioRequiresCorrection"] = classify_field(audio_rows, "audioRequiresCorrection", CORRECTION_LABELS)

    visual_ready = all(result["complete"] for result in visual_labels.values()) and all(row.get("reviewedBy", "").strip() for row in visual_rows)
    audio_ready = all(result["complete"] for result in audio_labels.values()) and all(row.get("reviewedBy", "").strip() for row in audio_rows)
    reviewers = sorted({row["reviewedBy"].strip() for row in visual_rows + audio_rows if row.get("reviewedBy", "").strip()})
    direct_comparisons = {
        field: confusion(visual_rows, field, rule)
        for field, rule in VISUAL_TRUTHS.items()
        if rule is not None
    }
    raw_duplicate_check = confusion(
        [dict(row, detectedRules=("repeated_preview_frame" if row["machineRawFrameRepeat"] == "1" else "")) for row in visual_rows],
        "truthRepeatedFrame",
        "repeated_preview_frame",
    )
    cue_summary = []
    for row, window in zip(audio_rows, EXPECTED_STARTS):
        rules = {value for value in RULE_SPLIT.split(row.get("productCueRules", "")) if value}
        cue_summary.append({
            "firstFrame": int(row["firstFrame"]),
            "productCueRules": sorted(rules),
            "humanListeningLabels": {field: row.get(field, "") for field in AUDIO_TRUTHS},
            "humanSyncAssessment": row.get("audioVideoSyncAssessment", ""),
            "productCuesAreNotHumanTruth": True,
        })
    return {
        "generatedUtc": datetime.now(timezone.utc).isoformat(),
        "source": {
            "reviewVideoSha256": video_hash,
            "reviewAudioSha256": audio_hash,
            "videoFrames": 17620,
            "reviewedVideoRows": len(visual_rows),
            "sampledPercent": 100 * len(visual_rows) / 17620,
            "audioWindows": len(audio_rows),
        },
        "reviewFiles": {
            "visual": {"path": str(visual_path), "sha256": sha256_file(visual_path)},
            "audio": {"path": str(audio_path), "sha256": sha256_file(audio_path)},
            "reviewers": reviewers,
        },
        "completion": {
            "visualLabelsComplete": visual_ready,
            "visualFields": visual_labels,
            "audioLabelsComplete": audio_ready,
            "audioFields": audio_labels,
            "reviewersRecordedForEveryVisualRow": all(row.get("reviewedBy", "").strip() for row in visual_rows),
            "reviewersRecordedForEveryAudioWindow": all(row.get("reviewedBy", "").strip() for row in audio_rows),
        },
        "visualCueComparison": direct_comparisons,
        "independentExactDuplicateFrameComparison": raw_duplicate_check,
        "audioCueOverlap": {
            "windows": cue_summary,
            "interpretation": "Audio prompts are measurements, not confirmed audible defects. Window overlap is descriptive and is not a precision/recall result.",
        },
        "limitations": [
            "Only 576 of 17,620 video frames were reviewed. No conclusion applies to unsampled footage.",
            "Metrics compare reviewed findings to human labels only in this sample. They do not establish production-wide detector accuracy or artistic quality.",
            "Intent, correction need, listening quality, and synchronization are reported separately; this script never converts them into a product pass.",
            "Natural green-screen edge quality, full-range media acceptance, physical audio/display devices, Narrator, 150% Windows scaling, clean-machine installation, and release-license review remain separate acceptance gates.",
        ],
    }


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--pack", required=True, help="Generated review pack directory containing manifest.json")
    parser.add_argument("--visual", required=True, help="Exported natural-finding-labels-reviewed.csv")
    parser.add_argument("--audio", required=True, help="Exported natural-audio-window-labels-reviewed.csv")
    parser.add_argument("--output", help="New JSON output path; defaults to a timestamped file under pack/reviews/")
    args = parser.parse_args()
    pack, visual_path, audio_path = Path(args.pack).resolve(), Path(args.visual).resolve(), Path(args.audio).resolve()
    for path in (pack / "manifest.json", visual_path, audio_path):
        if not path.is_file():
            parser.error(f"Required review input not found: {path}")
    report = build_report(pack, visual_path, audio_path)
    if args.output:
        output = Path(args.output).resolve()
    else:
        output_dir = pack / "reviews"
        output_dir.mkdir(exist_ok=True)
        timestamp = datetime.now(timezone.utc).strftime("%Y%m%dT%H%M%SZ")
        output = output_dir / f"natural-review-audit-{timestamp}.json"
    if output.exists():
        parser.error(f"Refusing to overwrite an existing audit report: {output}")
    output.parent.mkdir(parents=True, exist_ok=True)
    output.write_text(json.dumps(report, ensure_ascii=False, indent=2) + "\n", encoding="utf-8", newline="\n")
    print(f"Audit report: {output}")
    print(f"Visual labels complete: {report['completion']['visualLabelsComplete']}; audio labels complete: {report['completion']['audioLabelsComplete']}")
    print("This report describes only the reviewed sample and is not an RFC-006 acceptance pass.")
    return 0


if __name__ == "__main__":
    try:
        raise SystemExit(main())
    except (OSError, ValueError, KeyError, TypeError) as error:
        print(f"ERROR: {error}", file=sys.stderr)
        raise SystemExit(1)
