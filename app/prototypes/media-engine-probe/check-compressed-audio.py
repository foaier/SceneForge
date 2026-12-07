"""以独立解码参考核对压缩音频归一化、精确裁剪混音和失败后的恢复。"""

import argparse
from array import array
import hashlib
import json
import math
from pathlib import Path
import struct
import subprocess
import tempfile
import wave


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def run(command, root, name, expected=0):
    with (root / (name + ".log")).open("wb") as log:
        result = subprocess.run([str(value) for value in command], stdout=log, stderr=subprocess.STDOUT, timeout=35)
    if result.returncode != expected:
        raise ValueError(f"{name}: exit {result.returncode}, expected {expected}; see log")


def make_source(path, rate, channels):
    values = array("h")
    for index in range(13 * rate):
        for channel in range(channels):
            # 不同声道、时变包络和稀疏标记使源采样偏移不能被固定周期掩盖。
            phase = index / rate
            signal = 0.12 * math.sin(2 * math.pi * (311 + 197 * channel) * phase)
            signal *= 0.6 + 0.4 * math.sin(2 * math.pi * 0.37 * phase + channel)
            if index % 9973 < 13:
                signal += 0.07 * (1 if channel == 0 else -1)
            values.append(round(signal * 32768))
    with wave.open(str(path), "wb") as output:
        output.setnchannels(channels)
        output.setsampwidth(2)
        output.setframerate(rate)
        output.writeframes(values.tobytes())


def read_float_wave(path):
    data = path.read_bytes()
    if data[:4] != b"RIFF" or data[8:12] != b"WAVE" or struct.unpack_from("<I", data, 4)[0] + 8 != len(data):
        raise ValueError("Invalid normalized WAV")
    offset = 12
    pcm = None
    while offset + 8 <= len(data):
        kind, size = data[offset:offset + 4], struct.unpack_from("<I", data, offset + 4)[0]
        content = data[offset + 8:offset + 8 + size]
        if len(content) != size:
            raise ValueError("Truncated normalized WAV")
        if kind == b"fmt ":
            if struct.unpack_from("<HHIIHH", content) != (3, 2, 48000, 384000, 8, 32):
                raise ValueError("Normalized PCM format differs")
        elif kind == b"data":
            pcm = content
        offset += 8 + size + size % 2
    if pcm is None or len(pcm) % 8:
        raise ValueError("Normalized PCM missing")
    return pcm


def boundary(frame, rate):
    return (frame * 1001 * 48000 + rate // 2) // rate


def check_mix(path, reference, rate):
    receipt = json.loads(Path(str(path) + ".json").read_text(encoding="utf-8"))
    frames = receipt["frames"]
    values = array("f", path.read_bytes())
    expected_count = 77 if receipt["order"] == "sequential" else 154
    if len(frames) != expected_count or sorted(set(item["frame"] for item in frames)) != list(range(3, 80)):
        raise ValueError("Missing mix positions")
    maximum = 0.0
    offset = 0
    identities = {}
    for item in frames:
        frame = item["frame"]
        count = boundary(frame + 1, rate) - boundary(frame, rate)
        if item["count"] != count or item["firstSample"] != boundary(frame, rate):
            raise ValueError("Fractional sample boundary changed")
        first = 1237 + boundary(frame, rate) - boundary(3, rate)
        second = 96017 + boundary(frame, rate) - boundary(8, rate)
        for sample in range(count):
            for channel in range(2):
                expected = reference[(first + sample) * 2 + channel]
                if frame >= 8:
                    expected += reference[(second + sample) * 2 + channel]
                actual = values[offset + sample * 2 + channel]
                if not math.isfinite(actual):
                    raise ValueError("Nonfinite mixed sample")
                maximum = max(maximum, abs(expected - actual))
        block = values[offset:offset + count * 2].tobytes()
        if frame in identities and identities[frame] != block:
            raise ValueError("Repeated seek returned different sound")
        identities[frame] = block
        offset += count * 2
    if offset != len(values) or maximum > 1.2e-7:
        raise ValueError(f"Mixed sample identity differs: maxError={maximum}, samples={offset}/{len(values)}")
    return {"reads": len(frames), "maxError": maximum, "samples": offset // 2}, identities


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--probe", type=Path, required=True)
    parser.add_argument("--ffmpeg", type=Path, required=True)
    parser.add_argument("--build", type=Path, required=True)
    parser.add_argument("--kind", choices=("mp3", "m4a", "adts"), required=True)
    args = parser.parse_args()
    root = Path(tempfile.mkdtemp(prefix="compressed-audio-" + args.kind + "-", dir=args.build.resolve()))
    result = {"status": "failed", "kind": args.kind, "directory": str(root)}
    original = root / "原创声音.wav"
    rate, channels = (44100, 1) if args.kind == "adts" else (48000, 2)
    make_source(original, rate, channels)
    source = root / ("压缩 声音." + ("aac" if args.kind == "adts" else args.kind))
    reference_path = root / "reference.f32"
    output = root / "normalized.wav"
    before = {}
    try:
        encoder = "libmp3lame" if args.kind == "mp3" else "aac"
        encode = [args.ffmpeg, "-v", "error", "-nostdin", "-n", "-i", original, "-c:a", encoder, "-b:a", "192k", source]
        run(encode, root, "encode")
        before = {original.name: digest(original), source.name: digest(source)}
        reference_command = [args.ffmpeg, "-v", "error", "-nostdin", "-n", "-i", source, "-map", "0:a:0",
                             "-ar", "48000", "-ac", "2", "-c:a", "pcm_f32le", "-f", "f32le", reference_path]
        run(reference_command, root, "reference")
        result["referenceCommand"] = [str(value) for value in reference_command]
        run([args.probe, "decode", source, output], root, "decode")
        actual = array("f", read_float_wave(output))
        reference = array("f", reference_path.read_bytes())
        if not actual or len(actual) != len(reference):
            raise ValueError(f"Decoded sample count differs {len(actual)}/{len(reference)}")
        error = max(abs(a - b) for a, b in zip(actual, reference))
        if any(not math.isfinite(value) for value in actual) or error > 1.2e-7:
            raise ValueError(f"Decoded sample content differs: {error}")
        if args.kind == "mp3" and len(actual) != 13 * 48000 * 2:
            raise ValueError("MP3 gapless metadata not honored")
        result["decode"] = {"samples": len(actual) // 2, "originalSamplesAt48k": 13 * 48000,
                            "maxError": error, "referenceSha256": digest(reference_path), "outputSha256": digest(output)}
        shift_error = max(abs(reference[index] - reference[index + 2]) for index in range(0, len(reference) - 2, 2))
        quantization_error = max(abs(value - round(value * 32768) / 32768) for value in reference)
        if min(shift_error, quantization_error) <= 1.2e-7:
            raise ValueError("Reference cannot distinguish a one-sample shift or 16-bit reduction")
        result["negativeControls"] = {"oneSampleShiftError": shift_error, "reductionTo16BitError": quantization_error}
        result["mix"] = {}
        for numerator in (24000, 30000, 60000):
            sequential = root / f"mix-{numerator}-sequential.f32"
            shuffled = root / f"mix-{numerator}-shuffled.f32"
            run([args.probe, "render", output, sequential, numerator, "sequential"], root, f"mix-{numerator}-sequential")
            sequential_result, identities = check_mix(sequential, reference, numerator)
            run([args.probe, "render", output, shuffled, numerator, "shuffled"], root, f"mix-{numerator}-shuffled")
            shuffled_result, repeated = check_mix(shuffled, reference, numerator)
            if identities != repeated:
                raise ValueError("Sequential and shuffled mix content differs")
            result["mix"][str(numerator)] = {"sequential": sequential_result, "shuffled": shuffled_result}
        cancelled = root / "cancelled.wav"
        run([args.probe, "cancel", source, cancelled], root, "cancel", 1)
        if cancelled.exists() or list(root.glob(".audio-normalization-*")):
            raise ValueError("Cancelled normalization left a partial output")
        existing = root / "existing.wav"
        existing.write_bytes(b"previous output")
        run([args.probe, "decode", source, existing], root, "existing", 1)
        if existing.read_bytes() != b"previous output":
            raise ValueError("Existing output overwritten")
        collision = root / "collision.wav"
        run([args.probe, "collision", source, collision], root, "collision", 1)
        if collision.read_bytes() != b"older output created during preparation" or list(root.glob(".audio-normalization-*")):
            raise ValueError("Output appearing during decode overwritten or temp leaked")
        broken = root / "broken.mp3"
        broken.write_bytes(b"not a valid recording")
        run([args.probe, "decode", broken, root / "broken.wav"], root, "broken", 1)
        run([args.probe, "decode", original, root / "unsupported.wav"], root, "unsupported", 1)
        multi = root / "multiple.mka"
        run([args.ffmpeg, "-v", "error", "-nostdin", "-n", "-i", source, "-map", "0:a", "-map", "0:a", "-c", "copy", multi], root, "multi-create")
        run([args.probe, "decode", multi, root / "multi.wav"], root, "multi", 1)
        gap = root / "timestamp-gap.m4a"
        run([args.ffmpeg, "-v", "error", "-nostdin", "-n", "-i", original, "-af",
             r"asetpts=PTS+gte(T\,1)*0.2/TB", "-c:a", "aac", "-b:a", "192k", gap], root, "gap-create")
        run([args.probe, "decode", gap, root / "gap.wav"], root, "gap", 1)
        if "audio timestamp gap or overlap" not in (root / "gap.log").read_text(encoding="utf-8"):
            raise ValueError("Timestamp fixture did not reach the decoded continuity check")
        if args.kind == "adts":
            second = root / "changed-format.aac"
            run([args.ffmpeg, "-v", "error", "-nostdin", "-n", "-i", original, "-ar", "48000", "-ac", "2",
                 "-c:a", "aac", "-b:a", "192k", second], root, "changed-format-create")
            changed = root / "midstream-change.aac"
            changed.write_bytes(source.read_bytes() + second.read_bytes())
            run([args.probe, "decode", changed, root / "changed.wav"], root, "changed", 1)
            if "decoded audio changed format" not in (root / "changed.log").read_text(encoding="utf-8"):
                raise ValueError("Changed-format fixture did not reach per-frame validation")
            if (root / "changed.wav").exists():
                raise ValueError("Changed-format source published a partial output")
            result["midstreamFormatChangeRejected"] = True
        retry = root / "retry.wav"
        run([args.probe, "decode", source, retry], root, "retry")
        if retry.read_bytes() != output.read_bytes() or any((root / name).exists() for name in ("broken.wav", "unsupported.wav", "multi.wav", "gap.wav")):
            raise ValueError("Failed decode published output or retry differs")
        result["failureChecks"] = ["cancel-after-output-begins", "existing-target", "target-created-during-decode",
                                   "corrupt-input", "unsupported-codec", "multiple-streams", "decoded-timestamp-gap", "fresh-retry"]
        result["status"] = "passed"
    except Exception as error:
        result["error"] = str(error)
    finally:
        result["sourcesUnchanged"] = bool(before) and all(digest(root / name) == value for name, value in before.items())
        if not result["sourcesUnchanged"]:
            result.update(status="failed", error="Source recording changed or creation incomplete")
        (root / "result.json").write_text(json.dumps(result, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
        print(json.dumps(result, ensure_ascii=False, indent=2), flush=True)
    return 0 if result["status"] == "passed" else 1


if __name__ == "__main__":
    raise SystemExit(main())
