#!/usr/bin/env python3
"""Synthetic acceptance tests for the natural-media reviewer audit."""

from __future__ import annotations

import csv
import importlib.util
import json
import tempfile
import unittest
from pathlib import Path


AUDITOR_PATH = Path(__file__).with_name("audit-natural-review-results.py")
SPEC = importlib.util.spec_from_file_location("natural_review_auditor", AUDITOR_PATH)
assert SPEC is not None and SPEC.loader is not None
AUDITOR = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(AUDITOR)

VIDEO_HASH = "f6cc309d0b14e3687d98c787abc111d814889b3920ea734e07cae376bb30866b"
AUDIO_HASH = "8b8482ed217f251da8e6b03e9888e2fb8422a27f098f1ab8d324905626ecfc45"


def sample_frames() -> list[tuple[str, int]]:
    return [
        (f"{index + 1:02d}", frame)
        for index, start in enumerate(AUDITOR.EXPECTED_STARTS)
        for frame in range(start, start + 48)
    ]


def sample_audio() -> list[tuple[str, int, int, int, int]]:
    return [
        (f"{index + 1:02d}", start, start + 48, start * 2000, (start + 48) * 2000)
        for index, start in enumerate(AUDITOR.EXPECTED_STARTS)
    ]


class NaturalReviewAuditTests(unittest.TestCase):
    def setUp(self) -> None:
        self.temporary = tempfile.TemporaryDirectory()
        self.root = Path(self.temporary.name)
        self.pack = self.root / "pack"
        self.pack.mkdir()
        self.visual_path = self.root / "visual.csv"
        self.audio_path = self.root / "audio.csv"
        self.manifest = {
            "inputs": {
                "reviewVideo": {"sha256": VIDEO_HASH, "decodedFrameCount": 17620},
                "audioPcm": {"sha256": AUDIO_HASH},
                "labelTemplate": {"rowCount": 576},
            }
        }
        (self.pack / "manifest.json").write_text(json.dumps(self.manifest), encoding="utf-8")
        self.visual_rows = self.make_visual_rows(complete=False)
        self.audio_rows = self.make_audio_rows(complete=False)
        self.write_csv(self.visual_path, self.visual_rows)
        self.write_csv(self.audio_path, self.audio_rows)

    def tearDown(self) -> None:
        self.temporary.cleanup()

    @staticmethod
    def write_csv(path: Path, rows: list[dict[str, str]]) -> None:
        with path.open("w", encoding="utf-8-sig", newline="") as stream:
            writer = csv.DictWriter(stream, fieldnames=list(rows[0]))
            writer.writeheader()
            writer.writerows(rows)

    @staticmethod
    def make_visual_rows(*, complete: bool) -> list[dict[str, str]]:
        rows = []
        for index, (sample_id, frame) in enumerate(sample_frames()):
            machine_repeat = "1" if index in {0, 1} else "0"
            detected = []
            if machine_repeat == "1":
                detected.append("repeated_preview_frame")
            if complete and index in {0, 2}:
                detected.append("near_black")
            row = {
                "sampleId": sample_id,
                "sourceFrame": str(frame),
                "detectedRules": ";".join(detected),
                "machineRawFrameRepeat": machine_repeat,
                "reviewVideoSha256": VIDEO_HASH,
                "reviewAudioSha256": AUDIO_HASH,
            }
            for field in AUDITOR.VISUAL_TRUTHS:
                row[field] = ""
                if complete:
                    row[field] = "0"
            if complete:
                row["truthNearBlack"] = "1" if index in {0, 1} else "0"
                row["truthRepeatedFrame"] = machine_repeat
                row["truthMotionBlur"] = "unclear" if index == 0 else "0"
                row["editorialIntent"] = "intended"
                row["requiresCorrection"] = "no"
                row["reviewedBy"] = "Reviewer A"
            else:
                row.update(editorialIntent="", requiresCorrection="", reviewedBy="")
            rows.append(row)
        return rows

    @staticmethod
    def make_audio_rows(*, complete: bool) -> list[dict[str, str]]:
        rows = []
        for sample_id, first, end, first_sample, end_sample in sample_audio():
            row = {
                "sampleId": sample_id,
                "firstFrame": str(first),
                "endFrame": str(end),
                "firstSample": str(first_sample),
                "endSample": str(end_sample),
                "productCueRules": "",
                "reviewVideoSha256": VIDEO_HASH,
                "reviewAudioSha256": AUDIO_HASH,
            }
            row.update({field: "0" if complete else "" for field in AUDITOR.AUDIO_TRUTHS})
            row.update({
                "audioVideoSyncAssessment": "synchronized" if complete else "",
                "audioEditorialIntent": "intended" if complete else "",
                "audioRequiresCorrection": "no" if complete else "",
                "reviewedBy": "Reviewer A" if complete else "",
            })
            rows.append(row)
        return rows

    def report(self) -> dict:
        return AUDITOR.build_report(self.pack, self.visual_path, self.audio_path)

    def test_blank_templates_are_incomplete_and_unresolved(self) -> None:
        report = self.report()
        self.assertFalse(report["completion"]["visualLabelsComplete"])
        self.assertFalse(report["completion"]["audioLabelsComplete"])
        self.assertEqual(report["completion"]["visualFields"]["truthNearBlack"]["reviewed"], 0)
        self.assertEqual(
            report["visualCueComparison"]["truthNearBlack"]["unresolvedOrUnclear"], 576
        )

    def test_complete_labels_produce_sample_only_confusion_matrices(self) -> None:
        self.write_csv(self.visual_path, self.make_visual_rows(complete=True))
        self.write_csv(self.audio_path, self.make_audio_rows(complete=True))
        report = self.report()
        self.assertTrue(report["completion"]["visualLabelsComplete"])
        self.assertTrue(report["completion"]["audioLabelsComplete"])
        self.assertEqual(report["completion"]["visualFields"]["truthMotionBlur"]["labels"]["unclear"], 1)
        metrics = report["visualCueComparison"]["truthNearBlack"]
        self.assertEqual((metrics["tp"], metrics["fp"], metrics["fn"], metrics["tn"]), (1, 1, 1, 573))
        self.assertEqual(metrics["precision"], 0.5)
        self.assertEqual(metrics["recall"], 0.5)
        self.assertTrue(report["independentExactDuplicateFrameComparison"]["specificity"] == 1.0)
        self.assertEqual(report["source"]["reviewedVideoRows"], 576)

    def test_export_with_wrong_source_hash_is_rejected(self) -> None:
        self.visual_rows[-1]["reviewVideoSha256"] = "c" * 64
        self.write_csv(self.visual_path, self.visual_rows)
        with self.assertRaisesRegex(ValueError, "not pinned to the manifest"):
            self.report()

    def test_export_with_reordered_rows_is_rejected(self) -> None:
        self.visual_rows[0], self.visual_rows[1] = self.visual_rows[1], self.visual_rows[0]
        self.write_csv(self.visual_path, self.visual_rows)
        with self.assertRaisesRegex(ValueError, "missing, duplicated, or out of order"):
            self.report()

    def test_invalid_human_label_is_rejected(self) -> None:
        self.visual_rows[0]["truthNearBlack"] = "maybe"
        self.write_csv(self.visual_path, self.visual_rows)
        with self.assertRaisesRegex(ValueError, "Invalid values in truthNearBlack"):
            self.report()

    def test_manifest_with_unapproved_source_hash_is_rejected(self) -> None:
        manifest = json.loads((self.pack / "manifest.json").read_text(encoding="utf-8"))
        manifest["inputs"]["reviewVideo"]["sha256"] = "c" * 64
        (self.pack / "manifest.json").write_text(json.dumps(manifest), encoding="utf-8")
        with self.assertRaisesRegex(ValueError, "do not match the authorized"):
            self.report()


if __name__ == "__main__":
    unittest.main()
