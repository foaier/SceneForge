#!/usr/bin/env python3
"""Serve a generated RFC-006 review pack on loopback and save reviewer exports."""

from __future__ import annotations

import argparse
import csv
import io
import json
import os
import re
import sys
import uuid
from datetime import datetime, timezone
from functools import partial
from http.server import SimpleHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path


EXPECTED_VIDEO_SHA256 = "f6cc309d0b14e3687d98c787abc111d814889b3920ea734e07cae376bb30866b"
EXPECTED_AUDIO_SHA256 = "8b8482ed217f251da8e6b03e9888e2fb8422a27f098f1ab8d324905626ecfc45"
EXPORTS = {
    "visual": ("natural-finding-labels-reviewed", ".csv", 577),
    "audio": ("natural-audio-window-labels-reviewed", ".csv", 13),
    "progress": ("natural-review-progress", ".json", None),
}
MAX_POST_BYTES = 2 * 1024 * 1024


def validate_export(kind: str, content: str) -> None:
    if len(content.encode("utf-8")) > MAX_POST_BYTES:
        raise ValueError("Review export exceeds the 2 MiB limit.")
    if kind in ("visual", "audio"):
        reader = csv.reader(io.StringIO(content.lstrip("\ufeff"), newline=""))
        rows = list(reader)
        expected_count = EXPORTS[kind][2]
        if len(rows) != expected_count:
            raise ValueError(f"Expected {expected_count - 1} CSV data rows; received {max(0, len(rows) - 1)}.")
        if not rows or len(rows[0]) < 5 or any(len(row) != len(rows[0]) for row in rows[1:]):
            raise ValueError("CSV rows have inconsistent columns.")
        if kind == "visual" and "sourceFrame" not in rows[0]:
            raise ValueError("Visual CSV does not contain the sourceFrame field.")
        if kind == "audio" and "firstSample" not in rows[0]:
            raise ValueError("Audio CSV does not contain the firstSample field.")
        for source_column, expected_hash in (("reviewVideoSha256", EXPECTED_VIDEO_SHA256), ("reviewAudioSha256", EXPECTED_AUDIO_SHA256)):
            if source_column not in rows[0] or any(row[rows[0].index(source_column)].lower() != expected_hash for row in rows[1:]):
                raise ValueError(f"CSV rows are not pinned to the authorized {source_column}.")
        column = "sourceFrame" if kind == "visual" else "firstSample"
        column_index = rows[0].index(column)
        actual_coordinates = [int(row[column_index]) for row in rows[1:]]
        if kind == "visual":
            expected_coordinates = [start + offset for start in [0, 1600, 3200, 4800, 6400, 8000, 9600, 11200, 12800, 14400, 16000, 17572] for offset in range(48)]
        else:
            expected_coordinates = [start * 2000 for start in [0, 1600, 3200, 4800, 6400, 8000, 9600, 11200, 12800, 14400, 16000, 17572]]
        if actual_coordinates != expected_coordinates:
            raise ValueError(f"{kind} CSV rows are missing, duplicated, or out of sample order.")
        if content.startswith("\ufeff"):
            return
        raise ValueError("Reviewer CSV must use UTF-8 with BOM so Windows spreadsheet software reads Chinese correctly.")
    report = json.loads(content)
    if report.get("videoSha256", "").lower() != EXPECTED_VIDEO_SHA256:
        raise ValueError("Progress backup is not pinned to the authorized review video.")
    if report.get("audioSha256", "").lower() != EXPECTED_AUDIO_SHA256:
        raise ValueError("Progress backup is not pinned to the authorized review audio.")
    if len(report.get("rows", [])) != 576 or len(report.get("excerpts", [])) != 12:
        raise ValueError("Progress backup must contain all 576 sampled frames and 12 audio windows.")
    expected_frames = [start + offset for start in [0, 1600, 3200, 4800, 6400, 8000, 9600, 11200, 12800, 14400, 16000, 17572] for offset in range(48)]
    expected_audio_frames = [start for start in [0, 1600, 3200, 4800, 6400, 8000, 9600, 11200, 12800, 14400, 16000, 17572]]
    if [int(row.get("sourceFrame", -1)) for row in report["rows"]] != expected_frames:
        raise ValueError("Progress backup frame rows do not match the authorized review sample.")
    if [int(item.get("firstFrame", -1)) for item in report["excerpts"]] != expected_audio_frames:
        raise ValueError("Progress backup audio windows do not match the authorized review sample.")


class ReviewPackHandler(SimpleHTTPRequestHandler):
    server_version = "NaturalReviewPack/1.0"

    def __init__(self, *args, reviews_directory: str | None = None, **kwargs):
        self.reviews_directory = Path(reviews_directory).resolve() if reviews_directory else None
        super().__init__(*args, **kwargs)

    def do_POST(self) -> None:
        match = re.fullmatch(r"/api/reviews/(visual|audio|progress)", self.path)
        if not match:
            self.send_error(404, "Unknown local review export endpoint")
            return
        kind = match.group(1)
        try:
            origin = self.headers.get("Origin")
            expected_origin = f"http://127.0.0.1:{self.server.server_port}"
            if origin and origin != expected_origin:
                raise ValueError("Cross-origin review exports are not accepted.")
            fetch_site = self.headers.get("Sec-Fetch-Site")
            if fetch_site and fetch_site != "same-origin":
                raise ValueError("Review exports must be submitted from the local review page.")
            size = int(self.headers.get("Content-Length", "0"))
            if size <= 0 or size > MAX_POST_BYTES:
                raise ValueError("Invalid review export size.")
            if self.headers.get_content_type() != "application/json":
                raise ValueError("Expected application/json request body.")
            body = json.loads(self.rfile.read(size).decode("utf-8"))
            content = body.get("content")
            if not isinstance(content, str):
                raise ValueError("Missing string content field.")
            validate_export(kind, content)
            prefix, extension, _ = EXPORTS[kind]
            timestamp = datetime.now(timezone.utc).strftime("%Y%m%dT%H%M%S.%fZ")
            reviews_dir = self.reviews_directory or Path(self.directory) / "reviews"
            reviews_dir.mkdir(parents=True, exist_ok=True)
            filename = f"{prefix}-{timestamp}-{uuid.uuid4().hex[:8]}{extension}"
            destination = reviews_dir / filename
            temporary = reviews_dir / f".{filename}.tmp"
            temporary.write_text(content, encoding="utf-8", newline="")
            os.replace(temporary, destination)
            response = json.dumps({"path": str(destination) if self.reviews_directory else f"reviews/{filename}",
                                   "bytes": destination.stat().st_size}).encode("utf-8")
            self.send_response(201)
            self.send_header("Content-Type", "application/json; charset=utf-8")
            self.send_header("Content-Length", str(len(response)))
            self.send_header("Cache-Control", "no-store")
            self.end_headers()
            self.wfile.write(response)
        except (ValueError, UnicodeDecodeError, json.JSONDecodeError, OSError) as error:
            response = json.dumps({"error": str(error)}, ensure_ascii=False).encode("utf-8")
            self.send_response(500 if isinstance(error, OSError) else 400)
            self.send_header("Content-Type", "application/json; charset=utf-8")
            self.send_header("Content-Length", str(len(response)))
            self.send_header("Cache-Control", "no-store")
            self.end_headers()
            self.wfile.write(response)


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--root", required=True, help="Path to a generated review-pack directory containing index.html")
    parser.add_argument("--port", type=int, default=8765)
    parser.add_argument("--reviews-dir", help="Save exports outside the generated pack, for example review-data/rfc006")
    args = parser.parse_args()
    root = Path(args.root).resolve()
    if not (root / "index.html").is_file() or not (root / "manifest.json").is_file():
        parser.error("--root must name a completed review-pack directory with index.html and manifest.json")
    if not 1024 <= args.port <= 65535:
        parser.error("--port must be between 1024 and 65535")
    reviews = Path(args.reviews_dir).resolve() if args.reviews_dir else root / "reviews"
    handler = partial(ReviewPackHandler, directory=str(root), reviews_directory=args.reviews_dir)
    server = ThreadingHTTPServer(("127.0.0.1", args.port), handler)
    print(f"Serving local review pack at http://127.0.0.1:{args.port}/")
    print(f"Review exports will be saved under {reviews}; bind address is loopback only.")
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        print("Review-pack server stopped.")
    finally:
        server.server_close()
    return 0


if __name__ == "__main__":
    try:
        raise SystemExit(main())
    except OSError as error:
        print(f"ERROR: {error}", file=sys.stderr)
        raise SystemExit(1)
