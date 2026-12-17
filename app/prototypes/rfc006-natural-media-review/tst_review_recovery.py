#!/usr/bin/env python3
"""Regression checks for recovery evidence and exports outside disposable build output."""

import importlib.util
import csv
import json
from pathlib import Path
import tempfile
from threading import Thread
import unittest
from functools import partial
from http.server import ThreadingHTTPServer
from urllib.error import HTTPError
from urllib.request import Request, urlopen


def module(name, filename):
    spec = importlib.util.spec_from_file_location(name, Path(__file__).with_name(filename))
    result = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(result)
    return result


prepare = module("prepare_review", "prepare-natural-review-evidence.py")
serve = module("serve_review", "serve-natural-review-pack.py")
builder = module("build_review", "build-natural-review-pack.py")


class RecoveryTests(unittest.TestCase):
    def test_window_identifiers_cannot_reassign_picture_groups(self):
        fields, rows = builder.load_rows(builder.DEFAULT_LABELS)
        rows[0]["sampleId"] = "10"
        with tempfile.TemporaryDirectory() as directory:
            labels = Path(directory) / "labels.csv"
            with labels.open("w", encoding="utf-8", newline="") as stream:
                writer = csv.DictWriter(stream, fieldnames=fields)
                writer.writeheader()
                writer.writerows(rows)
            with self.assertRaises(RuntimeError):
                builder.load_rows(labels)

    def test_audio_window_cannot_end_at_a_different_sample(self):
        excerpts = [{"firstFrame": s, "endFrame": s + 48,
                     "firstSample": s * 2000, "endSample": (s + 48) * 2000} for s in prepare.STARTS]
        with tempfile.TemporaryDirectory() as directory:
            report = Path(directory) / "report.json"
            report.write_text(json.dumps({"audioExcerpts": excerpts}), encoding="utf-8")
            self.assertEqual(len(builder.load_audio_excerpts(report)[1]), 12)
            excerpts[0]["endSample"] -= 1
            report.write_text(json.dumps({"audioExcerpts": excerpts}), encoding="utf-8")
            with self.assertRaises(RuntimeError):
                builder.load_audio_excerpts(report)

    def test_failed_or_partial_product_run_is_rejected(self):
        report = {"frames": 576, "movieFrames": 17620, "audioSourceSamples": 35236467,
                  "truncated": False,
                  "excerpts": [{"firstFrame": s, "endFrame": s + 48} for s in prepare.STARTS],
                  "audioExcerpts": [{"firstFrame": s, "endFrame": s + 48,
                                     "firstSample": s * 2000, "endSample": (s + 48) * 2000}
                                    for s in prepare.STARTS]}
        summary = "NATURAL_DETECTION_DENSITY " + json.dumps(report) + "\n"
        with tempfile.TemporaryDirectory() as directory:
            log = Path(directory) / "product.txt"
            log.write_text(summary + "Totals: 3 passed, 0 failed, 0 skipped", encoding="utf-8")
            self.assertEqual(prepare.product_report(log)["frames"], 576)
            for totals in ("", "Totals: 2 passed, 1 failed, 0 skipped", "Totals: 2 passed, 0 failed, 1 skipped"):
                log.write_text(summary + totals, encoding="utf-8")
                with self.assertRaises(ValueError):
                    prepare.product_report(log)
            report["audioExcerpts"][0]["firstSample"] = 1
            log.write_text("NATURAL_DETECTION_DENSITY " + json.dumps(report)
                           + "\nTotals: 3 passed, 0 failed, 0 skipped", encoding="utf-8")
            with self.assertRaises(ValueError):
                prepare.product_report(log)

    def test_full_frame_hashes_reject_gaps_and_keep_repeat_boundaries(self):
        header = "#tb 0: 1/24\n#dimensions 0: 1280x534\n"
        lines = [f"0, {i}, {i}, 1, 1025280, {max(1, i):032x}\n" for i in range(17620)]
        with tempfile.TemporaryDirectory() as directory:
            hashes = Path(directory) / "video.framemd5"
            hashes.write_text(header + "".join(lines), encoding="utf-8")
            audit, repeated = prepare.frame_hash_audit(hashes)
            self.assertEqual(audit["decodedFrameCount"], 17620)
            self.assertEqual(repeated, {0, 1})
            hashes.write_text(header + "".join(lines[:100] + lines[101:]), encoding="utf-8")
            with self.assertRaises(ValueError):
                prepare.frame_hash_audit(hashes)

    def test_external_exports_survive_pack_removal_and_reject_cross_origin(self):
        with tempfile.TemporaryDirectory() as directory:
            pack, exports = Path(directory) / "pack", Path(directory) / "durable" / "reviews"
            pack.mkdir()
            handler = partial(serve.ReviewPackHandler, directory=str(pack), reviews_directory=str(exports))
            server = ThreadingHTTPServer(("127.0.0.1", 0), handler)
            thread = Thread(target=server.serve_forever, daemon=True)
            thread.start()
            try:
                report = {"videoSha256": serve.EXPECTED_VIDEO_SHA256,
                          "audioSha256": serve.EXPECTED_AUDIO_SHA256,
                          "rows": [{"sourceFrame": s + i} for s in prepare.STARTS for i in range(48)],
                          "excerpts": [{"firstFrame": s} for s in prepare.STARTS]}
                body = json.dumps({"content": json.dumps(report, ensure_ascii=False)}).encode("utf-8")
                url = f"http://127.0.0.1:{server.server_port}/api/reviews/progress"
                request = Request(url, data=body, headers={"Content-Type": "application/json"})
                receipts = []
                for _ in range(2):
                    with urlopen(request, timeout=5) as response:
                        self.assertEqual(response.status, 201)
                        receipts.append(json.load(response))
                self.assertNotEqual(receipts[0]["path"], receipts[1]["path"])
                pack.rmdir()
                for receipt in receipts:
                    saved = Path(receipt["path"])
                    self.assertEqual(saved.parent, exports)
                    self.assertEqual(json.loads(saved.read_text(encoding="utf-8")), report)
                request.add_header("Origin", "https://example.com")
                with self.assertRaises(HTTPError) as denied:
                    urlopen(request, timeout=5)
                self.assertEqual(denied.exception.code, 400)
                self.assertEqual(len(list(exports.iterdir())), 2)
            finally:
                server.shutdown()
                thread.join(timeout=5)
                server.server_close()

    def test_write_failure_returns_error_instead_of_saved(self):
        with tempfile.TemporaryDirectory() as directory:
            blocked = Path(directory) / "not-a-directory"
            blocked.write_text("preserve", encoding="utf-8")
            handler = partial(serve.ReviewPackHandler, directory=directory, reviews_directory=str(blocked))
            server = ThreadingHTTPServer(("127.0.0.1", 0), handler)
            thread = Thread(target=server.serve_forever, daemon=True)
            thread.start()
            try:
                report = {"videoSha256": serve.EXPECTED_VIDEO_SHA256,
                          "audioSha256": serve.EXPECTED_AUDIO_SHA256,
                          "rows": [{"sourceFrame": s + i} for s in prepare.STARTS for i in range(48)],
                          "excerpts": [{"firstFrame": s} for s in prepare.STARTS]}
                body = json.dumps({"content": json.dumps(report)}).encode("utf-8")
                request = Request(f"http://127.0.0.1:{server.server_port}/api/reviews/progress", data=body,
                                  headers={"Content-Type": "application/json"})
                with self.assertRaises(HTTPError) as failed:
                    urlopen(request, timeout=5)
                self.assertEqual(failed.exception.code, 500)
                self.assertEqual(blocked.read_text(encoding="utf-8"), "preserve")
            finally:
                server.shutdown()
                thread.join(timeout=5)
                server.server_close()


if __name__ == "__main__":
    unittest.main()
