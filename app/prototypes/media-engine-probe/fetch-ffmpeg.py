"""仅下载并校验原型所用的固定 Windows LGPL shared 构建，解压到 app/build。"""

import hashlib
import json
from pathlib import Path, PurePosixPath
import urllib.request
import zipfile


URL = "https://api.github.com/repos/FFmpeg-Builds/FFmpeg-Builds/releases/assets/841124846"
SHA256 = "bc29d8d20ebd9b4639a7004a9278d3d8c64f6e59bc581c5cea15c6cf119e6d52"
SIZE = 81588894


def main():
    cache = Path(__file__).resolve().parents[2] / "build/media-deps"
    cache.mkdir(parents=True, exist_ok=True)
    archive = cache / "ffmpeg-n8.1-asset-841124846.zip"
    if not archive.exists():
        request = urllib.request.Request(URL, headers={"User-Agent": "SceneForge-Media-Probe",
                                                     "Accept": "application/octet-stream"})
        # 有界读取并先验摘要，失败不落下可被误用的归档。
        with urllib.request.urlopen(request, timeout=45) as response:
            data = response.read(SIZE + 1)
        if len(data) != SIZE or hashlib.sha256(data).hexdigest() != SHA256:
            raise ValueError("FFmpeg release asset size/hash mismatch")
        archive.write_bytes(data)
    if archive.stat().st_size != SIZE or hashlib.sha256(archive.read_bytes()).hexdigest() != SHA256:
        raise ValueError("FFmpeg cached asset size/hash mismatch")
    destination = cache / "ffmpeg-841124846"
    with zipfile.ZipFile(archive) as bundle:
        for info in bundle.infolist():
            path = PurePosixPath(info.filename)
            if path.is_absolute() or ".." in path.parts or "\\" in info.filename or ":" in info.filename:
                raise ValueError("unexpected path in FFmpeg archive")
            if (info.external_attr >> 16) & 0o170000 == 0o120000:
                raise ValueError("unexpected symlink in FFmpeg archive")
        if not destination.exists():
            bundle.extractall(destination)
        # 重复运行时核验展开的文件，不能只核验归档却执行后来被改动的二进制。
        for info in bundle.infolist():
            if info.is_dir():
                continue
            extracted = destination / info.filename
            if extracted.is_symlink() or extracted.read_bytes() != bundle.read(info):
                raise ValueError(f"Extracted FFmpeg file changed: {info.filename}")
    roots = [item for item in destination.iterdir() if (item / "include/libavformat/avformat.h").is_file()]
    if len(roots) != 1:
        raise ValueError("FFmpeg archive does not contain one development prefix")
    receipt = {"url": URL, "assetId": 841124846, "sha256": SHA256, "size": SIZE,
               "prefix": str(roots[0]), "scope": "isolated prototype, not product redistribution approval"}
    (cache / "ffmpeg-probe-receipt.json").write_text(json.dumps(receipt, indent=2) + "\n", encoding="utf-8")
    print(json.dumps(receipt, indent=2))


if __name__ == "__main__":
    main()
