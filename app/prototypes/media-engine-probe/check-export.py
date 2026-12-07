"""独立验证 MLT 暂存导出、渲染中取消、真实写入失败与重新导出，不访问用户作品。"""

import argparse
from decimal import Decimal
import hashlib
import json
from pathlib import Path
import subprocess
import tempfile
from exportverification import verify_audio


def digest(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--probe", type=Path, required=True)
    parser.add_argument("--ffmpeg", type=Path, required=True)
    parser.add_argument("--build", type=Path, required=True)
    parser.add_argument("--audio", action="store_true")
    args = parser.parse_args()
    build = args.build.resolve()
    probe = args.probe.resolve()
    ffmpeg = args.ffmpeg.resolve()
    run = Path(tempfile.mkdtemp(prefix="export-probe-", dir=build))
    report = {"status": "running", "directory": str(run), "withAudio": args.audio, "scenarios": []}
    report_path = run / "result.json"
    scenario_prefix = "export_av_" if args.audio else "export_"

    def save():
        report_path.write_text(json.dumps(report, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")

    def render(scenario, output):
        command = [str(probe), scenario, str(output)]
        completed = subprocess.run(command, cwd=build, capture_output=True, timeout=25, check=False)
        (run / f"{scenario}.stdout.log").write_bytes(completed.stdout)
        (run / f"{scenario}.stderr.log").write_bytes(completed.stderr)
        if completed.returncode != 0:
            raise RuntimeError(f"{scenario} returned {completed.returncode}; see {run}")
        rows = [line[len("EXPORT_RESULT "):] for line in completed.stdout.decode("utf-8").splitlines()
                if line.startswith("EXPORT_RESULT ")]
        if len(rows) != 1:
            raise ValueError("Exporter did not produce one final result")
        result = json.loads(rows[0])
        if result.get("scenario") != scenario or result.get("withAudio") != args.audio:
            raise ValueError("Exporter returned a different scenario")
        report["scenarios"].append({"command": command, "result": result})
        save()
        return result

    def decode(path):
        command = [str(ffmpeg), "-nostdin", "-v", "error", "-i", str(path),
                   "-an", "-pix_fmt", "yuv420p", "-f", "rawvideo", "pipe:1"]
        return subprocess.run(command, capture_output=True, check=True, timeout=15).stdout

    save()
    try:
        sources = [build / "fixtures" / f"定位标记 {index}.mkv" for index in range(2)]
        original = [digest(path) for path in sources]
        manifest = json.loads((build / "fixtures/seek-markers-manifest.json").read_text(encoding="utf-8"))
        if any(original[index] != manifest[path.name]["sha256"] for index, path in enumerate(sources)):
            raise ValueError("Export input changed from the independent frame-identity fixtures")
        audio_sources = [build / "fixtures" / name for name in ("dialogue.wav", "music.wav")] if args.audio else []
        audio_digests = [digest(path) for path in audio_sources]
        audio_manifest = json.loads((build / "fixtures/manifest.json").read_text(encoding="utf-8"))
        if any(audio_digests[index] != audio_manifest[path.name]["sha256"] for index, path in enumerate(audio_sources)):
            raise ValueError("Export PCM input changed from the generated source")
        previous = run / "existing-output.mkv"
        previous.write_bytes(b"previous-output-must-survive-cancel-and-failure\n")
        previous_digest = digest(previous)
        refusal_command = [str(probe), scenario_prefix + "success", str(previous)]
        refused = subprocess.run(refusal_command, cwd=build, capture_output=True, timeout=25, check=False)
        (run / "existing-output-refusal.stderr.log").write_bytes(refused.stderr)
        if (refused.returncode == 0 or b"export probe refuses to overwrite a file" not in refused.stderr
                or digest(previous) != previous_digest):
            raise ValueError("Exporter did not preserve a destination that already exists")
        report["existingOutputRefusal"] = {"command": refusal_command, "exitCode": refused.returncode,
                                            "sha256Unchanged": True}

        partial = run / "cancel.partial.mkv"
        cancelled = render(scenario_prefix + "cancel", partial)
        if not cancelled["cancelled"] or cancelled["failed"] or not partial.is_file() or partial.stat().st_size == 0:
            raise ValueError("Cancellation did not occur after actual output began")
        report["cancelledPartialBytes"] = partial.stat().st_size
        # 仅删除本次唯一目录内、已停止并关闭的已知暂存文件，不递归处理目录。
        partial.unlink()
        if digest(previous) != previous_digest:
            raise ValueError("Cancellation changed an existing output")

        failed_path = run / "deliberately-missing-parent" / "failure.partial.mkv"
        failed = render(scenario_prefix + "failure", failed_path)
        if not failed["failed"] or failed["cancelled"] or failed_path.exists() or digest(previous) != previous_digest:
            raise ValueError("Real destination failure was not isolated")

        if args.audio:
            source_partial = run / "source-failure.partial.mkv"
            source_failure = render("export_av_source_failure", source_partial)
            if (not source_failure["sourceFailed"] or not source_failure["failed"]
                    or source_failure["cancelled"] or source_failure["dialogueFramesRead"] != 10):
                raise ValueError("Audio source failure was silently accepted or did not occur during rendering")
            if source_partial.exists():
                source_partial.unlink()
            report["failedSourcePartialRemoved"] = not source_partial.exists()

        staged = run / "success.partial.mkv"
        success = render(scenario_prefix + "success", staged)
        if success["cancelled"] or success["failed"]:
            raise ValueError("Retry did not render successfully")
        metadata_command = [str(ffmpeg.with_name("ffprobe.exe")), "-v", "error", "-count_frames",
                            "-show_streams", "-show_frames", "-of", "json", str(staged)]
        metadata = json.loads(subprocess.run(metadata_command, capture_output=True, check=True, timeout=15).stdout)
        (run / "output-ffprobe.json").write_text(json.dumps(metadata, indent=2) + "\n", encoding="utf-8")
        streams = [stream for stream in metadata["streams"] if stream["codec_type"] == "video"]
        if (len(metadata["streams"]) != (2 if args.audio else 1) or len(streams) != 1
                or streams[0]["codec_name"] != "ffv1" or streams[0]["width"] != 640
                or streams[0]["height"] != 360 or streams[0]["avg_frame_rate"] != "25/1"
                or streams[0]["nb_read_frames"] != "40"):
            raise ValueError("Independent exported stream metadata mismatch")
        frames = [frame for frame in metadata["frames"] if frame["media_type"] == "video"]
        if len(frames) != 40 or any(Decimal(frame["best_effort_timestamp_time"]) != Decimal(index) / 25
                                     for index, frame in enumerate(frames)):
            raise ValueError("Exported frame count/timestamps changed")
        reference = [decode(path) for path in sources]
        actual = decode(staged)
        frame_bytes = 640 * 360 * 3 // 2
        if len(actual) != frame_bytes * 40 or any(len(source) != frame_bytes * 75 for source in reference):
            raise ValueError("Independent decoded export/source byte count mismatch")
        maximum_error = 0
        for frame in range(40):
            gap = 20 <= frame < 25
            source = 0 if frame < 20 else 1
            source_frame = frame + 10 if source == 0 else frame - 25 + 20
            for bar in range(8):
                x = bar * 80 + 40
                for plane, offset in enumerate([180 * 640 + x, 640 * 360 + 90 * 320 + x // 2,
                                                640 * 360 * 5 // 4 + 90 * 320 + x // 2]):
                    expected = (16 if plane == 0 else 128) if gap else reference[source][source_frame * frame_bytes + offset]
                    difference = abs(actual[frame * frame_bytes + offset] - expected)
                    maximum_error = max(maximum_error, difference)
                    if difference > 1:
                        raise ValueError(f"Exported source/frame sample mismatch frame={frame} bar={bar} plane={plane}")
        if args.audio:
            report["audioVerification"] = verify_audio(ffmpeg, staged, audio_sources, metadata)
        if (any(digest(path) != original[index] for index, path in enumerate(sources))
                or any(digest(path) != audio_digests[index] for index, path in enumerate(audio_sources))
                or digest(previous) != previous_digest):
            raise ValueError("Export changed original media or previous output")
        final = run / "verified-output.mkv"
        if final.exists():
            raise ValueError("Refusing to replace an existing verified output")
        staged.rename(final)
        report.update({"status": "passed", "frames": 40, "maximumSampleError": maximum_error,
                       "verifiedOutput": str(final), "verifiedOutputSha256": digest(final),
                       "sourceSha256": original, "audioSourceSha256": audio_digests, "previousOutputSha256": previous_digest,
                       "cancelledPartialRemoved": not partial.exists()})
        save()
        print(f"PASS MLT export cancellation, destination failure and verified retry; 40 frames; max sample error={maximum_error}; {report_path}")
    except Exception as error:
        report.update({"status": "failed", "error": str(error)})
        save()
        raise


if __name__ == "__main__":
    main()
