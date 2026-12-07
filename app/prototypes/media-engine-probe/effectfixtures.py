"""原创效果样例与独立解码，不使用网络素材或外部模型。"""

import hashlib
from pathlib import Path
import subprocess

import numpy as np
from PIL import Image, ImageDraw, ImageFilter, ImageFont

WIDTH, HEIGHT, COUNT = 320, 180, 31


def run(command, data=None, log=None):
    result = subprocess.run([str(x) for x in command], input=data, capture_output=True, timeout=60)
    if log is not None:
        log.write_text(subprocess.list2cmdline([str(x) for x in command]) + "\n"
                       + result.stderr.decode("utf-8", errors="replace"), encoding="utf-8")
    if result.returncode:
        raise ValueError(f"Command failed ({result.returncode}): {command}\n"
                         + result.stderr.decode("utf-8", errors="replace"))
    return result.stdout


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def decode(ffmpeg, path):
    data = run([ffmpeg, "-nostdin", "-v", "error", "-i", path, "-an", "-pix_fmt", "rgba",
                "-f", "rawvideo", "pipe:1"])
    if len(data) != COUNT * WIDTH * HEIGHT * 4:
        raise ValueError("Unexpected decoded byte count")
    return np.frombuffer(data, dtype=np.uint8).reshape(COUNT, HEIGHT, WIDTH, 4)


def encode(ffmpeg, root, name, frames):
    path = root / (name + ".mkv")
    run([ffmpeg, "-nostdin", "-n", "-v", "error", "-f", "rawvideo", "-pix_fmt", "rgba",
         "-s", f"{WIDTH}x{HEIGHT}", "-r", "25", "-i", "pipe:0", "-an", "-c:v", "ffv1",
         "-threads", "1", "-pix_fmt", "bgra", path], np.asarray(frames, dtype=np.uint8).tobytes())
    if not np.array_equal(decode(ffmpeg, path), frames):
        raise ValueError(f"Fixture roundtrip changed {name}")
    return path


def picture_frames():
    y, x = np.mgrid[:HEIGHT, :WIDTH]
    frames = np.empty((COUNT, HEIGHT, WIDTH, 4), dtype=np.uint8)
    for frame in range(COUNT):
        frames[frame, :, :, 0] = 40 + (x * 2 + frame) % 110
        frames[frame, :, :, 1] = 55 + (y + frame * 3) % 95
        frames[frame, :, :, 2] = 60 + (x + y + frame * 2) % 90
        frames[frame, :, :, 3] = 255
    return frames


def mask_frames(corrected=False):
    frames = []
    for frame in range(COUNT):
        dx = frame * 2
        mask = Image.new("L", (WIDTH, HEIGHT))
        draw = ImageDraw.Draw(mask)
        # 凹多边形、独立孔洞、三像素羽化；仅修改中间五帧的局部边缘。
        draw.polygon([(30 + dx, 25), (200 + dx, 25), (180 + dx, 80),
                      (210 + dx, 150), (55 + dx, 145), (85 + dx, 80)], fill=255)
        radius = 27 if corrected and 13 <= frame <= 17 else 15
        draw.ellipse((135 + dx - radius, 75 - radius, 135 + dx + radius, 75 + radius), fill=0)
        alpha = np.asarray(mask.filter(ImageFilter.GaussianBlur(3)))
        rgba = np.full((HEIGHT, WIDTH, 4), 255, dtype=np.uint8)
        rgba[:, :, 3] = alpha
        frames.append(rgba)
    return np.stack(frames)


def title_frames():
    image = Image.new("RGBA", (WIDTH, HEIGHT))
    draw = ImageDraw.Draw(image)
    draw.rectangle((20, 30, 139, 69), fill=(240, 180, 80, 255))
    # 样例为栅格标题图形，不声称引擎已有可编辑文字排版。
    draw.text((26, 34), "Scene 05", font=ImageFont.load_default(size=13), fill=(20, 20, 20, 255))
    return np.repeat(np.asarray(image)[None, :, :, :], COUNT, axis=0)


def shake_frames():
    random = np.random.default_rng(506005)
    texture = random.integers(20, 235, (HEIGHT + 32, WIDTH + 32), dtype=np.uint8)
    texture = np.asarray(Image.fromarray(texture).filter(ImageFilter.GaussianBlur(0.65)))
    # 非周期纹理避免平移判定歧义，坐标表作为独立运动真值。
    movements = [(0, 0)] + [((7 if f % 2 else -7), (5 if f % 3 else -5)) for f in range(1, COUNT)]
    frames = np.empty((COUNT, HEIGHT, WIDTH, 4), dtype=np.uint8)
    for f, (dx, dy) in enumerate(movements):
        crop = texture[16 - dy:16 - dy + HEIGHT, 16 - dx:16 - dx + WIDTH]
        frames[f, :, :, :3] = crop[:, :, None]
        frames[f, :, :, 3] = 255
    return frames, movements


def target_frames(lost=False):
    random = np.random.default_rng(506003)
    target = random.integers(35, 245, (40, 48, 3), dtype=np.uint8)
    frames = np.full((COUNT, HEIGHT, WIDTH, 4), 255, dtype=np.uint8)
    y, x = np.mgrid[:HEIGHT, :WIDTH]
    for frame in range(COUNT):
        for channel in range(3):
            frames[frame, :, :, channel] = 20 + (x // 12 + y // 8 + channel * 7) % 25
        if not lost or frame < 23:
            left, top = 36 + 2 * frame, 60 + frame // 5
            frames[frame, top:top + 40, left:left + 48, :3] = target
    return frames


def marker_frames():
    image = Image.new("RGBA", (WIDTH, HEIGHT))
    ImageDraw.Draw(image).rectangle((36, 60, 83, 99), outline=(250, 20, 30, 255), width=2)
    return np.repeat(np.asarray(image)[None, :, :, :], COUNT, axis=0)


def prepare(ffmpeg, root, kind):
    paths = []
    if kind in ("mask", "motion"):
        paths.append(encode(ffmpeg, root, "picture", picture_frames()))
    if kind == "mask":
        paths.append(encode(ffmpeg, root, "mask", mask_frames()))
        paths.append(encode(ffmpeg, root, "mask-corrected", mask_frames(True)))
    if kind == "motion":
        paths.append(encode(ffmpeg, root, "title", title_frames()))
    if kind.startswith("stabilize"):
        paths.append(encode(ffmpeg, root, "shake", shake_frames()[0]))
    if kind == "tracking":
        paths.append(encode(ffmpeg, root, "target", target_frames()))
        paths.append(encode(ffmpeg, root, "lost", target_frames(True)))
        paths.append(encode(ffmpeg, root, "marker", marker_frames()))
    return {path.name: digest(path) for path in paths}
