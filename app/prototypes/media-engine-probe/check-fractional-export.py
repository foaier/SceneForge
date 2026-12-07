"""独立验证分数帧率与非零裁剪的实际音画成品，源 WAV 采样不经过引擎参考实现。"""

import argparse
from fractions import Fraction
import hashlib
import json
from pathlib import Path
import struct
import subprocess
import tempfile
import wave
from matroskaverification import verify_frame_rate


def digest(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def boundary(frame, rate):
    exact = Fraction(frame * 1001 * 48000, rate)
    return (exact.numerator * 2 + exact.denominator) // (exact.denominator * 2)


def verify_timing_rejections(output, timing, rate):
    stream = {"avg_frame_rate": timing["probedAverageFrameRate"]}
    rejected = []
    def must_reject(name, path, metadata, numerator):
        try:
            verify_frame_rate(path, metadata, numerator, 1001)
        except ValueError:
            rejected.append(name)
        else:
            raise ValueError(f"Invalid container timing was accepted: {name}")
    must_reject("wrong-requested-rate", output, stream, rate * 2)
    must_reject("wrong-probed-rate", output, {"avg_frame_rate": str(Fraction(rate * 2, 1001))}, rate)
    # 改动本次输出的独立副本，证明纳秒规则仍拒绝超界帧时长；原输出保持不变。
    contents = output.read_bytes()
    identifier = bytes.fromhex("23e383")
    prefix = contents[:4096]
    if prefix.count(identifier) != 1:
        raise ValueError("Timing mutation needs one known DefaultDuration in the test header")
    position = prefix.index(identifier) + len(identifier)
    if contents[position] != 0x84:
        raise ValueError("Timing fixture DefaultDuration does not use four bytes")
    position += 1
    previous = int.from_bytes(contents[position:position + 4], "big")
    changed = output.with_suffix(".timing-tampered.mkv")
    changed.write_bytes(contents[:position] + (previous + 4).to_bytes(4, "big") + contents[position + 4:])
    must_reject("changed-default-duration", changed, stream, rate)
    truncated = output.with_suffix(".timing-truncated.mkv")
    truncated.write_bytes(contents[:position + 2])
    must_reject("truncated-container", truncated, stream, rate)
    return rejected


def verify_output(ffmpeg, output, fixtures, rate, start):
    meta_command = [str(ffmpeg.with_name("ffprobe.exe")), "-v", "error", "-count_frames",
                    "-show_streams", "-show_frames", "-of", "json", str(output)]
    meta = json.loads(subprocess.run(meta_command, capture_output=True, check=True, timeout=20).stdout)
    output.with_suffix(".ffprobe.json").write_text(json.dumps(meta, indent=2) + "\n", encoding="utf-8")
    video = [s for s in meta["streams"] if s["codec_type"] == "video"]
    audio = [s for s in meta["streams"] if s["codec_type"] == "audio"]
    if (len(meta["streams"]) != 2 or len(video) != 1 or len(audio) != 1
            or video[0]["codec_name"] != "ffv1" or video[0]["width"] != 640 or video[0]["height"] != 360
            or video[0]["nb_read_frames"] != "73"
            or audio[0]["codec_name"] != "pcm_s16le" or audio[0]["sample_rate"] != "48000" or audio[0]["channels"] != 2):
        raise ValueError("Fractional export stream metadata changed")
    timing = verify_frame_rate(output, video[0], rate, 1001)
    video_frames = [f for f in meta["frames"] if f["media_type"] == "video"]
    if len(video_frames) != 73:
        raise ValueError("Fractional export frame count changed")
    for index, frame in enumerate(video_frames):
        if abs(Fraction(frame["best_effort_timestamp_time"]) - Fraction(index * 1001, rate)) > Fraction(1, 2000):
            raise ValueError(f"Fractional video timestamp mismatch at {index}")
    def decode(path, audio=False):
        options = ["-map", "0:a:0", "-c:a", "pcm_s16le", "-f", "s16le"] if audio else ["-an", "-fps_mode", "passthrough", "-pix_fmt", "yuv420p", "-f", "rawvideo"]
        command = [str(ffmpeg), "-nostdin", "-v", "error", "-i", str(path), *options, "pipe:1"]
        return subprocess.run(command, capture_output=True, check=True, timeout=20).stdout
    image = decode(output)
    reference = [decode(fixtures / f"clock-markers-{rate}-{source}.mkv") for source in range(2)]
    stride = 640 * 360 * 3 // 2
    if len(image) != 73 * stride or any(len(pixels) != 90 * stride for pixels in reference):
        raise ValueError("Fractional export decoded picture count mismatch")
    for index in range(73):
        gap = 29 <= index < 33
        source = 0 if index < 29 else 1
        source_frame = index + 10 if source == 0 else index - 33 + 20
        for bar in range(8):
            x = bar * 80 + 40
            for plane, offset in enumerate((180 * 640 + x, 640 * 360 + 90 * 320 + x // 2,
                                            640 * 360 * 5 // 4 + 90 * 320 + x // 2)):
                expected = (16 if plane == 0 else 128) if gap else reference[source][source_frame * stride + offset]
                if abs(image[index * stride + offset] - expected) > 1:
                    raise ValueError(f"Fractional source/frame identity changed at {index}/{bar}/{plane}")
    first = boundary(start, rate)
    end = boundary(start + 73, rate)
    expected_count = end - first
    source_pcm = []
    for name, shift in (("dialogue-460s.wav", 0), ("music-460s.wav", boundary(3, rate))):
        with wave.open(str(fixtures / name), "rb") as source:
            if source.getnchannels() != 2 or source.getsampwidth() != 2 or source.getframerate() != 48000:
                raise ValueError("Fractional source PCM format changed")
            source.setpos(first - shift)
            source_pcm.append(source.readframes(expected_count))
    actual = decode(output, audio=True)
    if len(actual) != expected_count * 4 or any(len(pcm) != len(actual) for pcm in source_pcm):
        raise ValueError(f"Fractional exported PCM length: expected={expected_count}, actual={len(actual) // 4}")
    silence_start = boundary(start + 29, rate) - first
    silence_end = boundary(start + 33, rate) - first
    for index, (actual_pair, first_pair, second_pair) in enumerate(zip(
            struct.iter_unpack("<hh", actual), struct.iter_unpack("<hh", source_pcm[0]), struct.iter_unpack("<hh", source_pcm[1]))):
        for channel in range(2):
            expected = 0 if silence_start <= index < silence_end else first_pair[channel] + second_pair[channel]
            if actual_pair[channel] != expected:
                raise ValueError(f"Fractional mix sample mismatch at={index}/{channel} expected={expected} actual={actual_pair[channel]}")
    position = 0
    for frame in (f for f in meta["frames"] if f["media_type"] == "audio"):
        if abs(Fraction(frame["best_effort_timestamp_time"]) - Fraction(position, 48000)) > Fraction(1, 2000):
            raise ValueError("Fractional audio packet timestamp mismatch")
        if frame["nb_samples"] <= 0:
            raise ValueError("Fractional audio packet is empty")
        position += frame["nb_samples"]
    if position != expected_count:
        raise ValueError("Fractional packet sample total changed")
    return {"frames": 73, "sampleFrames": expected_count, "startSample": first, "timing": timing,
            "silenceStartSample": silence_start, "silenceEndSample": silence_end, "maximumPcmError": 0}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--probe", type=Path, required=True)
    parser.add_argument("--ffmpeg", type=Path, required=True)
    parser.add_argument("--build", type=Path, required=True)
    args = parser.parse_args()
    build = args.build.resolve()
    run = Path(tempfile.mkdtemp(prefix="fractional-export-", dir=build))
    report_path = run / "result.json"
    report = {"status": "running", "cases": []}
    def save():
        report_path.write_text(json.dumps(report, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    save()
    try:
        fixtures = build / "fixtures"
        cases = [(24000, 9180), (30000, 13445), (60000, 26899)]
        paths = [fixtures / name for name in ("dialogue-460s.wav", "music-460s.wav")]
        paths += [fixtures / f"clock-markers-{rate}-{source}.mkv" for rate, _ in cases for source in range(2)]
        manifest = json.loads((fixtures / "manifest.json").read_text(encoding="utf-8"))
        source_hashes = {path.name: digest(path) for path in paths}
        if any(source_hashes[p.name] != manifest[p.name]["sha256"] for p in paths):
            raise ValueError("Fractional export source changed from its registered identity")
        report["sourceSha256"] = source_hashes
        for rate, start in cases:
            staged = run / f"{rate}.partial.mkv"
            command = [str(args.probe.resolve()), f"export_fractional_{rate}", str(staged)]
            completed = subprocess.run(command, cwd=build, capture_output=True, check=False, timeout=25)
            (run / f"{rate}.stdout.log").write_bytes(completed.stdout)
            (run / f"{rate}.stderr.log").write_bytes(completed.stderr)
            row = {"rate": rate, "start": start, "command": command, "exitCode": completed.returncode}
            report["cases"].append(row)
            save()
            if completed.returncode != 0:
                raise ValueError(f"Fractional render failed for rate {rate}; {run}")
            rows = [line[len("FRACTIONAL_RESULT "):] for line in completed.stdout.decode("utf-8").splitlines()
                    if line.startswith("FRACTIONAL_RESULT ")]
            if len(rows) != 1:
                raise ValueError("Fractional renderer did not provide one completion result")
            row["renderResult"] = json.loads(rows[0])
            if row["renderResult"] != {"rateNumerator": rate, "rateDenominator": 1001, "startFrame": start,
                    "endFrame": start + 73, "framesObserved": 73,
                    "expectedSampleFrames": boundary(start + 73, rate) - boundary(start, rate)}:
                raise ValueError("Fractional renderer used an unexpected source range")
            row["verification"] = verify_output(args.ffmpeg.resolve(), staged, fixtures, rate, start)
            if rate == 24000:
                report["timingRejections"] = verify_timing_rejections(staged, row["verification"]["timing"], rate)
            if any(digest(path) != source_hashes[path.name] for path in paths):
                raise ValueError("Fractional export changed a source file")
            final = run / f"{rate}.verified.mkv"
            staged.rename(final)
            row.update(status="passed", output=str(final), sha256=digest(final))
            save()
        report["status"] = "passed"
        save()
        print(f"PASS three fractional-rate actual exports, 73 frames each, exact mixed PCM and trim/gap timestamps; {report_path}")
    except Exception as error:
        report.update(status="failed", error=str(error))
        save()
        raise


if __name__ == "__main__":
    main()
