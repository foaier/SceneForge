#!/usr/bin/env python3
"""Rebuild review inputs from a successful product run and independent frame hashes."""

from __future__ import annotations

import argparse
import csv
import hashlib
import json
from pathlib import Path
import re


ROOT = Path(__file__).resolve().parents[3]
VIDEO_SHA256 = "f6cc309d0b14e3687d98c787abc111d814889b3920ea734e07cae376bb30866b"
AUDIO_SHA256 = "8b8482ed217f251da8e6b03e9888e2fb8422a27f098f1ab8d324905626ecfc45"
STARTS = [0, 1600, 3200, 4800, 6400, 8000, 9600, 11200, 12800, 14400, 16000, 17572]


def sha256_file(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for block in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(block)
    return digest.hexdigest()


def product_report(log: Path) -> dict:
    text = log.read_text(encoding="utf-8-sig")
    if not re.search(r"Totals:\s+3 passed, 0 failed, 0 skipped", text):
        raise ValueError("The natural workflow must complete with 3 passed, 0 failed, 0 skipped.")
    summaries = re.findall(r"NATURAL_DETECTION_DENSITY (\{[^\r\n]*\})", text)
    if len(summaries) != 1:
        raise ValueError("Expected exactly one complete product analysis summary.")
    report = json.loads(summaries[0])
    if (report.get("frames") != 576 or report.get("movieFrames") != 17620
            or report.get("audioSourceSamples") != 35236467 or report.get("truncated") is not False):
        raise ValueError("Product report does not cover the expected source sample.")
    for field in ("excerpts", "audioExcerpts"):
        excerpts = report[field]
        if [(item["firstFrame"], item["endFrame"]) for item in excerpts] != [(s, s + 48) for s in STARTS]:
            raise ValueError(f"Unexpected product {field} coordinates.")
    for item in report["audioExcerpts"]:
        if (item["firstSample"], item["endSample"]) != (item["firstFrame"] * 2000, item["endFrame"] * 2000):
            raise ValueError("Audio and picture window coordinates differ.")
    return report


def frame_hash_audit(path: Path) -> tuple[dict, set[int]]:
    text = path.read_text(encoding="utf-8-sig")
    if "#tb 0: 1/24" not in text or "#dimensions 0: 1280x534" not in text:
        raise ValueError("Frame hashes must cover the source-resolution 24 fps review copy.")
    hashes = []
    for line in text.splitlines():
        if not line or line.startswith("#"):
            continue
        cells = [cell.strip() for cell in line.split(",")]
        frame = len(hashes)
        if (len(cells) != 6 or list(map(int, cells[:5])) != [0, frame, frame, 1, 1025280]
                or re.fullmatch(r"[0-9a-f]{32}", cells[5]) is None):
            raise ValueError(f"Invalid or missing full-resolution frame hash at {frame}.")
        hashes.append(cells[5])
    if len(hashes) != 17620:
        raise ValueError(f"Expected 17,620 decoded source frames, found {len(hashes)}.")
    runs, repeated = [], set()
    start = 0
    for end in range(1, len(hashes) + 1):
        if end < len(hashes) and hashes[end] == hashes[start]:
            continue
        if end - start > 1:
            runs.append({"firstFrame": start, "endFrame": end, "md5": hashes[start]})
            repeated.update(range(start, end))
        start = end
    return {"sourceSha256": VIDEO_SHA256, "decodedFrameCount": len(hashes),
            "framemd5": {"path": str(path), "sha256": sha256_file(path)},
            "identicalAdjacentFrameRuns": runs,
            "limitation": "Identical decoded bytes do not determine editorial intent or quality."}, repeated


def prepare(video: Path, audio: Path, log: Path, hashes: Path, output: Path) -> None:
    if output.exists():
        raise ValueError("Choose a new evidence directory; existing evidence must not be overwritten.")
    for source, expected in ((video, VIDEO_SHA256), (audio, AUDIO_SHA256)):
        if sha256_file(source) != expected:
            raise ValueError(f"Review source identity mismatch: {source}")
    report = product_report(log)
    frame_audit, repeated = frame_hash_audit(hashes)
    template = Path(__file__).with_name("natural-finding-label-template.csv")
    with template.open(encoding="utf-8-sig", newline="") as stream:
        reader = csv.DictReader(stream)
        fields, rows = reader.fieldnames, list(reader)
    expected_frames = [start + offset for start in STARTS for offset in range(48)]
    if [int(row["sourceFrame"]) for row in rows] != expected_frames:
        raise ValueError("The label template has different sample coordinates.")
    for row in rows:
        frame = int(row["sourceFrame"])
        for key in fields:
            if key.startswith("truth") or key in ("editorialIntent", "requiresCorrection", "reviewedBy", "notes"):
                if row[key]:
                    raise ValueError("The recovery template must contain no human labels.")
        for column, ranges in (("detectedRules", "findingRanges"), ("productAudioCueRules", "audioFindingRanges")):
            row[column] = ",".join(sorted({item["rule"] for item in report[ranges]
                                         if item["firstFrame"] <= frame < item["endFrame"]}))
        row["machineRawFrameRepeat"] = "1" if frame in repeated else "0"
    output.mkdir(parents=True)
    for name, value in (("product-summary.json", report), ("frame-audit.json", frame_audit)):
        (output / name).write_text(json.dumps(value, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    with (output / "label-template.csv").open("w", encoding="utf-8-sig", newline="") as stream:
        writer = csv.DictWriter(stream, fieldnames=fields)
        writer.writeheader()
        writer.writerows(rows)
    receipt = {"reviewVideoSha256": VIDEO_SHA256, "reviewAudioSha256": AUDIO_SHA256,
               "productLog": {"path": str(log), "sha256": sha256_file(log)},
               "frameAuditSha256": sha256_file(output / "frame-audit.json"),
               "sampledFrames": len(rows), "audioWindows": len(report["audioExcerpts"]),
               "humanReviewCompleted": False}
    (output / "recovery-receipt.json").write_text(json.dumps(receipt, indent=2) + "\n", encoding="utf-8")
    print(f"Prepared {len(rows)} blank review rows and 12 audio windows under {output}")


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--product-log", type=Path, required=True)
    parser.add_argument("--framemd5", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--video", type=Path, default=ROOT / "app/build/external-media/tears_of_steel_review_cfr709.mp4")
    parser.add_argument("--audio", type=Path, default=ROOT / "app/build/external-media/tears_of_steel_48k_pcm24.wav")
    args = parser.parse_args()
    prepare(args.video.resolve(), args.audio.resolve(), args.product_log.resolve(),
            args.framemd5.resolve(), args.output.resolve())


if __name__ == "__main__":
    main()
