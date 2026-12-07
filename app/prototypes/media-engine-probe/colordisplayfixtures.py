"""明确色彩语义的原创色块与独立双精度参考；不调用被测转换实现。"""

import hashlib
import json
from pathlib import Path
import subprocess

import numpy as np


WIDTH, HEIGHT, COUNT = 320, 180, 12
TAGS = {"sdr": ("bt709", "bt709", "bt709"), "pq": ("bt2020nc", "bt2020", "smpte2084"),
        "hlg": ("bt2020nc", "bt2020", "arib-std-b67")}


def run(command, data=None, log=None):
    result = subprocess.run([str(value) for value in command], input=data, capture_output=True, timeout=40)
    if log is not None:
        log.write_text(subprocess.list2cmdline([str(value) for value in command]) + "\n"
                       + result.stderr.decode("utf-8", errors="replace"), encoding="utf-8")
    if result.returncode:
        raise ValueError(f"Command failed {result.returncode}: {command}\n"
                         + result.stderr.decode("utf-8", errors="replace"))
    return result.stdout


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def palette(kind, frame):
    gray = np.array([0, 0.10, 0.25, 0.40, 0.50, 0.60, 0.70, 0.751827096 if kind == "pq" else 1.0])
    colors = np.array([[.55, .40, .35], [.35, .55, .40], [.40, .35, .55], [.55, .50, .35],
                       [.35, .50, .55], [.50, .35, .55], [.25, .35, .45], [.50, .55, .60],
                       [.60, .50, .40], [.40, .60, .50], [.50, .40, .60], [.45, .50, .55],
                       [.55, .45, .50], [.50, .55, .45], [.32, .45, .51], [.51, .38, .44]])
    colors = colors * (1 - frame / 110.0)
    return np.concatenate((np.repeat(gray[:, None], 3, axis=1), colors)).reshape(3, 8, 3)


def samples(kind, frame):
    rgb = palette(kind, frame)
    kr, kb = (.2126, .0722) if kind == "sdr" else (.2627, .0593)
    kg = 1 - kr - kb
    y = rgb @ np.array([kr, kg, kb])
    u, v = (rgb[:, :, 2] - y) / (2 * (1 - kb)), (rgb[:, :, 0] - y) / (2 * (1 - kr))
    return np.rint(64 + 876 * y), np.rint(512 + 896 * u), np.rint(512 + 896 * v)


def raw_frame(kind, frame):
    y, u, v = samples(kind, frame)
    return b"".join(np.repeat(np.repeat(plane, height // 3, axis=0), width // 8, axis=1)
                    .astype("<u2").tobytes() for plane, width, height in
                    ((y, WIDTH, HEIGHT), (u, WIDTH // 2, HEIGHT // 2), (v, WIDTH // 2, HEIGHT // 2)))


def make_source(ffmpeg, root, kind, *, name=None, unknown=False, interlaced=False):
    path = root / ((name or kind) + ".mkv")
    matrix, primaries, transfer = TAGS[kind]
    transfer = "unknown" if unknown else transfer
    pixels = b"".join(raw_frame(kind, frame) for frame in range(COUNT))
    filters = "setparams=range=limited:color_primaries=" + primaries + ":color_trc=" + transfer + ":colorspace=" + matrix
    if interlaced:
        filters += ",setfield=tff"
    command = [ffmpeg, "-nostdin", "-n", "-v", "error", "-f", "rawvideo", "-pix_fmt", "yuv420p10le",
               "-s", "320x180", "-r", "25", "-i", "pipe:0", "-an", "-vf", filters,
               "-c:v", "ffv1", "-level", "3", "-threads", "1", "-color_range", "tv",
               "-colorspace", matrix, "-color_primaries", primaries, "-color_trc", transfer, path]
    run(command, pixels)
    decoded = run([ffmpeg, "-nostdin", "-v", "error", "-i", path, "-pix_fmt", "yuv420p10le",
                   "-f", "rawvideo", "pipe:1"])
    if decoded != pixels:
        raise ValueError("Fixture source pixels changed after encoding")
    metadata = json.loads(run([ffmpeg.with_name("ffprobe.exe"), "-v", "error", "-show_entries",
        "stream=codec_name,width,height,pix_fmt,color_range,color_space,color_primaries,color_transfer,avg_frame_rate:"
        "frame=width,height,pix_fmt,color_range,color_space,color_primaries,color_transfer,interlaced_frame,"
        "best_effort_timestamp_time", "-of", "json", path]))
    if len(metadata["streams"]) != 1 or len(metadata["frames"]) != COUNT:
        raise ValueError("Unexpected source stream/frame count")
    for row in metadata["streams"] + metadata["frames"]:
        expected = dict(width=WIDTH, height=HEIGHT, pix_fmt="yuv420p10le", color_range="tv",
                        color_space=matrix, color_primaries=primaries)
        if not unknown:
            expected["color_transfer"] = transfer
        for key, value in expected.items():
            if row.get(key) != value:
                raise ValueError(f"Source {key} mismatch {row.get(key)} != {value}")
    for index, row in enumerate(metadata["frames"]):
        if int(row["interlaced_frame"]) != int(interlaced) or abs(float(row["best_effort_timestamp_time"]) - index / 25) > 1e-6:
            raise ValueError("Source scan/PTS differs from expected")
    return {"sha256": digest(path), "rawSha256": hashlib.sha256(pixels).hexdigest(),
            "metadata": metadata, "command": [str(value) for value in command]}


def primary_matrix(primaries):
    # 从 CIE xy 原色和 D65 白点推导 RGB→XYZ，而非调用色彩库。
    xy = np.array([[.64, .33], [.30, .60], [.15, .06]]) if primaries == "709" else np.array([[.708, .292], [.170, .797], [.131, .046]])
    basis = np.array([[x / y, 1, (1 - x - y) / y] for x, y in xy]).T
    white = np.array([.3127 / .3290, 1, (1 - .3127 - .3290) / .3290])
    return basis @ np.diag(np.linalg.solve(basis, white))


def srgb(linear):
    positive = np.maximum(linear, 0)
    return np.where(positive <= .0031308, 12.92 * positive,
                    1.055 * np.power(positive, 1 / 2.4) - .055)


def expected_patches(kind, frame):
    y, u, v = samples(kind, frame)
    y, cb, cr = (y - 64) / 876, (u - 512) / 896, (v - 512) / 896
    kr, kb = (.2126, .0722) if kind == "sdr" else (.2627, .0593)
    red, blue = y + 2 * (1 - kr) * cr, y + 2 * (1 - kb) * cb
    green = (y - kr * red - kb * blue) / (1 - kr - kb)
    encoded = np.maximum(np.stack((red, green, blue), axis=-1), 0)
    if kind == "sdr":
        # 显示参考 Rec.709 对应 BT.1886，不能拿相机 OETF 逆式代替显示 EOTF。
        linear = encoded ** 2.4
    elif kind == "pq":
        m1, m2, c1, c2, c3 = 2610 / 16384, 2523 / 32, 3424 / 4096, 2413 / 128, 2392 / 128
        p = encoded ** (1 / m2)
        linear = (np.maximum(p - c1, 0) / (c2 - c3 * p)) ** (1 / m1) * 100
    else:
        a, b, c = .17883277, 1 - 4 * .17883277, .5 - .17883277 * np.log(4 * .17883277)
        scene = np.where(encoded <= .5, encoded ** 2 / 3, (np.exp((encoded - c) / a) + b) / 12)
        luminance = scene @ np.array([.2627, .6780, .0593])
        linear = scene * np.maximum(luminance, 0)[..., None] ** .2 * 10
    if kind != "sdr":
        conversion = np.linalg.inv(primary_matrix("709")) @ primary_matrix("2020")
        linear = linear @ conversion.T
        signal = np.maximum(linear.max(axis=-1, keepdims=True), 1e-6)
        linear *= 1.1 / (signal + 1)
    return np.rint(np.clip(srgb(linear), 0, 1) * 65535).astype(np.uint16)


def reference_chain(kind):
    matrix, primaries, transfer = TAGS[kind]
    chain = (f"zscale=matrixin={matrix}:primariesin={primaries}:transferin={transfer}:rangein=limited:"
             "chromalin=left:matrix=gbr:primaries=709:transfer=linear:range=full:npl=100:agamma=0,format=gbrpf32le,")
    if kind != "sdr":
        chain += "tonemap=reinhard:param=0.5:desat=0:peak=10,"
    return chain + ("zscale=matrixin=gbr:primariesin=709:transferin=linear:rangein=full:matrix=gbr:"
                    "primaries=709:transfer=iec61966-2-1:range=full:agamma=0:dither=none,format=gbrp16le")
