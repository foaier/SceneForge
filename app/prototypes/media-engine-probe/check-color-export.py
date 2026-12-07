"""独立解码 MLT 十位彩色裁剪输出，逐样本检查精度、色彩标签及时间。"""

import argparse
from array import array
from fractions import Fraction
import json
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

from colorfixture import (COLOR_TAGS, FRAME_BYTES, HEIGHT, WIDTH, decode, digest, make_source,
                          metadata, run_command, source_frame)


class VerificationError(ValueError):
    pass


def verify_output(ffmpeg, path, name, frames):
    observed = metadata(ffmpeg, path)
    streams = observed.get("streams", [])
    actual_frames = observed.get("frames", [])
    if len(streams) != 1 or streams[0].get("codec_type") != "video" or streams[0].get("codec_name") != "ffv1":
        raise VerificationError("Expected one FFV1 video stream")
    if len(actual_frames) != len(frames) or Fraction(streams[0].get("avg_frame_rate", "0/1")) != 25:
        raise VerificationError("Frame count/rate changed")
    expected_fields = {"width": WIDTH, "height": HEIGHT, "pix_fmt": "yuv420p10le", "color_range": "tv",
                       **COLOR_TAGS[name]}
    for row in streams + actual_frames:
        for key, expected in expected_fields.items():
            if row.get(key) != expected:
                raise VerificationError(f"{key}: expected {expected}, actual {row.get(key)}")
    for index, frame in enumerate(actual_frames):
        if frame.get("interlaced_frame") != 0:
            raise VerificationError("Progressive-only path requires actual progressive frames")
        if Fraction(frame.get("best_effort_timestamp_time", "-1")) != Fraction(index, 25):
            raise VerificationError(f"Frame {index} PTS changed")
    pixels = decode(ffmpeg, path)
    if len(pixels) != len(frames) * FRAME_BYTES:
        raise VerificationError("Decoded frame byte count changed")
    max_errors = [0, 0, 0]
    counts = [0, 0, 0]
    for position, (source, frame) in enumerate(frames):
        actual = pixels[position * FRAME_BYTES:(position + 1) * FRAME_BYTES]
        expected = source_frame(source, frame)
        if actual != expected:
            actual_values, expected_values = array("H"), array("H")
            actual_values.frombytes(actual)
            expected_values.frombytes(expected)
            if sys.byteorder != "little":
                actual_values.byteswap()
                expected_values.byteswap()
            for sample, (value, target) in enumerate(zip(actual_values, expected_values)):
                plane = 0 if sample < WIDTH * HEIGHT else (1 if sample < WIDTH * HEIGHT * 5 // 4 else 2)
                error = abs(value - target)
                max_errors[plane] = max(max_errors[plane], error)
                counts[plane] += int(error != 0)
    if any(counts):
        raise VerificationError(f"Full-frame Y/U/V changed: maximum errors={max_errors}; unequal samples={counts}")
    return {"frames": len(frames), "samplesPerPlane": [len(frames) * WIDTH * HEIGHT,
                len(frames) * WIDTH * HEIGHT // 4, len(frames) * WIDTH * HEIGHT // 4],
            "maxErrorYuv": max_errors, "unequalSamplesYuv": counts, "metadata": observed}


def rejection_checks(ffmpeg, staged, root, name, frames):
    # 用实际重编码的反例确认校验器不只认“文件可播放”和 HDR 标签。
    cases = [
        ("eight-bit", ["-pix_fmt", "yuv420p"], name, frames, "pix_fmt"),
        ("wrong-transfer", ["-vf", "setparams=color_trc=linear", "-color_trc", "linear"],
         name, frames, "color_transfer"),
        ("lost-low-bits", ["-vf", "format=yuv420p,format=yuv420p10le", "-pix_fmt", "yuv420p10le"],
         name, frames, "Y/U/V changed"),
    ]
    result = []
    for label, options, expected_name, expected_frames, expected_error in cases:
        target = root / f"reject-{label}.mkv"
        command = [ffmpeg, "-nostdin", "-n", "-v", "error", "-i", staged, "-an", "-c:v", "ffv1",
                   "-threads", "1", *options, target]
        run_command(command)
        try:
            verify_output(ffmpeg, target, expected_name, expected_frames)
        except VerificationError as error:
            if expected_error not in str(error):
                raise ValueError(f"{label} failed for unexpected reason: {error}") from error
            result.append({"case": label, "reason": str(error), "sha256": digest(target),
                           "command": [str(value) for value in command]})
        else:
            raise ValueError(f"Invalid {label} output was accepted")
    try:
        verify_output(ffmpeg, staged, name, list(reversed(frames)))
    except VerificationError as error:
        if "Y/U/V changed" not in str(error):
            raise
        result.append({"case": "wrong-clip-order", "reason": str(error)})
    else:
        raise ValueError("Incorrect clip/frame order was accepted")
    return result


def reject_interlaced_source(ffmpeg, probe, root, scenario):
    # 在独立目录制作真实隔行声明，不能篡改刚通过校验的原件。
    rejection = root / "reject-interlaced"
    rejection.mkdir()
    source = rejection / "input-0.mkv"
    command = [ffmpeg, "-nostdin", "-n", "-v", "error", "-i", root / "input-0.mkv",
               "-vf", "setfield=tff", "-an", "-c:v", "ffv1", "-threads", "1", source]
    run_command(command)
    probed = metadata(ffmpeg, source)
    if not probed.get("frames") or any(frame.get("interlaced_frame") != 1 for frame in probed["frames"]):
        raise ValueError("Interlaced negative fixture was not encoded as interlaced")
    shutil.copyfile(root / "input-1.mkv", rejection / "input-1.mkv")
    staged = rejection / "rejected.partial.mkv"
    render_command = [str(probe), scenario, str(staged)]
    completed = subprocess.run(render_command, cwd=root, capture_output=True, check=False, timeout=25)
    (rejection / "render.stdout.log").write_bytes(completed.stdout)
    (rejection / "render.stderr.log").write_bytes(completed.stderr)
    reason = "progressive-only color path rejects unsupported or interlaced input"
    if completed.returncode != 1 or reason not in completed.stderr.decode("utf-8") or staged.exists():
        raise ValueError("Progressive adapter did not reject interlaced input before export")
    return {"case": "interlaced-source", "reason": reason, "exitCode": completed.returncode,
            "command": [str(value) for value in command], "renderCommand": render_command,
            "sourceSha256": digest(source), "metadata": probed}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--probe", type=Path, required=True)
    parser.add_argument("--ffmpeg", type=Path, required=True)
    parser.add_argument("--build", type=Path, required=True)
    parser.add_argument("--default-loader", action="store_true", help="Keep the unmodified loader precision diagnostic")
    args = parser.parse_args()
    build, ffmpeg = args.build.resolve(), args.ffmpeg.resolve()
    run = Path(tempfile.mkdtemp(prefix="color-export-", dir=build))
    report_path = run / "result.json"
    report = {"status": "running", "cases": [], "defaultLoader": args.default_loader,
              "scope": "10-bit YUV trim fidelity; no display or tone mapping"}

    def save():
        report_path.write_text(json.dumps(report, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")

    save()
    for name in COLOR_TAGS:
        row = {"name": name, "status": "running"}
        report["cases"].append(row)
        save()
        try:
            root = run / f"彩色 {name}"
            root.mkdir()
            sources = [make_source(ffmpeg, root, name, source) for source in range(2)]
            row["sources"] = sources
            for source, record in enumerate(sources):
                record["verification"] = verify_output(ffmpeg, Path(record["file"]), name,
                                                       [(source, frame) for frame in range(18)])
            save()
            staged = root / "result.partial.mkv"
            scenario = f"export_color_{name}" + ("_default" if args.default_loader else "")
            command = [str(args.probe.resolve()), scenario, str(staged)]
            completed = subprocess.run(command, cwd=build, capture_output=True, check=False, timeout=25)
            (root / "render.stdout.log").write_bytes(completed.stdout)
            (root / "render.stderr.log").write_bytes(completed.stderr)
            row.update(command=command, exitCode=completed.returncode)
            save()
            if completed.returncode != 0:
                raise ValueError(f"Actual render failed: {completed.returncode}")
            summaries = [line[len("COLOR_EXPORT_RESULT "):] for line in completed.stdout.decode("utf-8").splitlines()
                         if line.startswith("COLOR_EXPORT_RESULT ")]
            expected_report = {"scenario": scenario, "framesObserved": 14, "defaultLoader": args.default_loader,
                               "matrix": 709 if name == "sdr" else 2020,
                               "transfer": {"sdr": 1, "pq": 16, "hlg": 18}[name],
                               "primaries": 1 if name == "sdr" else 9}
            if len(summaries) != 1 or json.loads(summaries[0]) != expected_report:
                raise ValueError("Renderer did not confirm the expected scenario and full frame count")
            row["renderResult"] = json.loads(summaries[0])
            frames = [(0, frame) for frame in range(2, 9)] + [(1, frame) for frame in range(7, 14)]
            row["verification"] = verify_output(ffmpeg, staged, name, frames)
            row["stageSha256"] = {}
            for label in ("source", "playlist", "tractor"):
                stage = root / f"{label}.yuv"
                if stage.read_bytes() != source_frame(0, 2):
                    raise VerificationError(f"First frame changed at {label} stage")
                row["stageSha256"][label] = digest(stage)
            row["rejections"] = rejection_checks(ffmpeg, staged, root, name, frames)
            if not args.default_loader:
                row["rejections"].append(reject_interlaced_source(ffmpeg, args.probe.resolve(), root, scenario))
            if any(digest(Path(record["file"])) != record["sha256"] for record in sources):
                raise ValueError("Export changed a source file")
            final = root / "result.verified.mkv"
            staged.rename(final)
            row.update(status="passed", output=str(final), sha256=digest(final))
        except Exception as error:
            row.update(status="failed", error=str(error))
        finally:
            # 失败的默认链诊断也核对原件，不能只在成功分支记录来源保护。
            records = row.get("sources", [])
            unchanged = len(records) == 2 and all(Path(record["file"]).is_file()
                and digest(Path(record["file"])) == record["sha256"] for record in records)
            row["sourcesUnchanged"] = unchanged
            if records and not unchanged:
                row.update(status="failed", error=row.get("error", "") + "; source verification failed")
        save()
    report["status"] = "passed" if all(row["status"] == "passed" for row in report["cases"]) else "failed"
    save()
    for row in report["cases"]:
        print(f"{row['status'].upper()} {row['name']}: {row.get('error', '14 frames, all YUV samples exact; negative cases rejected')}")
    print(f"Color export report: {report_path}")
    if report["status"] != "passed":
        raise SystemExit(1)


if __name__ == "__main__":
    main()
