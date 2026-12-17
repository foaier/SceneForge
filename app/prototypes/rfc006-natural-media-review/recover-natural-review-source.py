#!/usr/bin/env python3
"""Recover the pinned RFC-006 movie from its official source, with resumable ranges."""

from __future__ import annotations

import argparse
from concurrent.futures import ThreadPoolExecutor, as_completed
import hashlib
import json
from pathlib import Path
import re
import time
from urllib.request import Request, urlopen


ROOT = Path(__file__).resolve().parents[3]
SOURCE_URL = "https://download.blender.org/demo/movies/ToS/tears_of_steel_720p.mov"
SOURCE_SIZE = 372178639
SOURCE_SHA256 = "efa9062d9cdb7a338e40ad530dfdf234806743f29ae6a1a136b97ece4e588e8f"
CHUNK_BYTES = 4 * 1024 * 1024


def sha256_file(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for block in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(block)
    return digest.hexdigest()


def download_part(directory: Path, first: int, end: int) -> Path:
    part = directory / f"{first:012d}-{end:012d}.part"
    if part.is_file() and part.stat().st_size == end - first:
        return part
    request = Request(SOURCE_URL, headers={
        "Range": f"bytes={first}-{end - 1}", "Accept-Encoding": "identity",
    })
    for attempt in range(3):
        try:
            with urlopen(request, timeout=30) as response:
                content_range = response.headers.get("Content-Range", "")
                match = re.fullmatch(r"bytes (\d+)-(\d+)/(\d+)", content_range)
                if (response.status != 206 or not match
                        or tuple(map(int, match.groups())) != (first, end - 1, SOURCE_SIZE)):
                    raise ValueError(f"Unexpected source range response: {response.status}, {content_range}")
                data = response.read(end - first + 1)
                if len(data) != end - first:
                    raise ValueError(f"Incomplete range {first}:{end}: {len(data)} bytes")
            temporary = part.with_suffix(".partial")
            temporary.write_bytes(data)
            temporary.replace(part)
            return part
        except Exception:
            if attempt == 2:
                raise
            time.sleep(attempt + 1)
    raise RuntimeError("Unreachable download state")


def recover(target: Path, workers: int) -> dict:
    target.parent.mkdir(parents=True, exist_ok=True)
    if target.is_file() and target.stat().st_size == SOURCE_SIZE:
        if sha256_file(target) == SOURCE_SHA256:
            return {"path": str(target), "bytes": SOURCE_SIZE, "sha256": SOURCE_SHA256,
                    "url": SOURCE_URL, "reusedVerifiedFile": True}
        raise ValueError(f"Existing complete file has a different digest; preserve and inspect it: {target}")
    parts = target.with_name(target.name + ".download-parts")
    parts.mkdir(exist_ok=True)
    prefix_size = target.stat().st_size if target.is_file() else 0
    if prefix_size > SOURCE_SIZE:
        raise ValueError("Existing source is larger than the pinned movie.")
    ranges = [(first, min(first + CHUNK_BYTES, SOURCE_SIZE))
              for first in range(prefix_size, SOURCE_SIZE, CHUNK_BYTES)]
    completed = prefix_size
    downloaded: dict[int, Path] = {}
    with ThreadPoolExecutor(max_workers=workers) as executor:
        pending = {executor.submit(download_part, parts, first, end): (first, end)
                   for first, end in ranges}
        for future in as_completed(pending):
            first, end = pending[future]
            downloaded[first] = future.result()
            completed += end - first
            print(f"Recovered {completed:,}/{SOURCE_SIZE:,} source bytes", flush=True)
    assembled = target.with_name(target.name + ".verified-pending")
    with assembled.open("wb") as output:
        if prefix_size:
            with target.open("rb") as prefix:
                for block in iter(lambda: prefix.read(1024 * 1024), b""):
                    output.write(block)
        for first, _ in ranges:
            with downloaded[first].open("rb") as part:
                for block in iter(lambda: part.read(1024 * 1024), b""):
                    output.write(block)
    actual = sha256_file(assembled)
    if assembled.stat().st_size != SOURCE_SIZE or actual != SOURCE_SHA256:
        raise ValueError(f"Recovered source differs from the pinned movie; kept for inspection: {actual}")
    assembled.replace(target)
    return {"path": str(target), "bytes": SOURCE_SIZE, "sha256": actual,
            "url": SOURCE_URL, "reusedVerifiedFile": False}


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", type=Path,
                        default=ROOT / "app/build/external-media/tears_of_steel_720p.mov")
    parser.add_argument("--workers", type=int, default=6, choices=range(1, 9))
    args = parser.parse_args()
    result = recover(args.output.resolve(), args.workers)
    print(json.dumps(result, ensure_ascii=False, indent=2))


if __name__ == "__main__":
    main()
