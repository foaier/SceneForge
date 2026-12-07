"""音画导出独立验收：使用源 WAV 整数样本验证混音，不复用引擎混合实现。"""

from decimal import Decimal
import struct
import subprocess
import wave


def verify_audio(ffmpeg, staged, source_paths, metadata):
    streams = [stream for stream in metadata["streams"] if stream["codec_type"] == "audio"]
    if (len(streams) != 1 or streams[0]["codec_name"] != "pcm_s16le"
            or streams[0]["channels"] != 2 or streams[0]["sample_rate"] != "48000"):
        raise ValueError("Exported PCM stream format differs from the declared plan")
    sources = []
    for path in source_paths:
        with wave.open(str(path), "rb") as source:
            if (source.getnchannels() != 2 or source.getsampwidth() != 2
                    or source.getframerate() != 48000 or source.getnframes() != 48000):
                raise ValueError("Export audio fixture must be one second of stereo s16le/48k")
            sources.append(list(struct.iter_unpack("<hh", source.readframes(48000))))
    command = [str(ffmpeg), "-nostdin", "-v", "error", "-i", str(staged), "-map", "0:a:0",
               "-c:a", "pcm_s16le", "-f", "s16le", "pipe:1"]
    pcm = subprocess.run(command, capture_output=True, check=True, timeout=15).stdout
    sample_frames = 76800  # 四十帧/25 fps，固定 48 kHz。
    if len(pcm) != sample_frames * 4:
        raise ValueError(f"Exported audio length changed: expected={sample_frames * 4}, actual={len(pcm)}")
    maximum_error = 0
    for index, actual in enumerate(struct.iter_unpack("<hh", pcm)):
        for channel in range(2):
            expected = sources[0][index][channel] if index < 48000 else 0
            music_index = index - 5760  # 三帧延迟，独立换算，不复用 C++ 时钟实现。
            if 0 <= music_index < 48000:
                expected += sources[1][music_index][channel]
            if not -32768 <= expected <= 32767:
                raise ValueError("Reference fixture unexpectedly needs output clipping")
            difference = abs(actual[channel] - expected)
            maximum_error = max(maximum_error, difference)
            if difference != 0:
                raise ValueError(f"Exported mix changed sample={index}, channel={channel}, expected={expected}, actual={actual[channel]}")
    position = 0
    for frame in (frame for frame in metadata["frames"] if frame["media_type"] == "audio"):
        pts = Decimal(frame["best_effort_timestamp_time"])
        # Matroska 当前时间基为毫秒，核对每包与累计源采样时间相符，误差不超过半个时间基。
        if abs(pts - Decimal(position) / 48000) > Decimal("0.0005"):
            raise ValueError("Exported PCM packet timestamp does not follow sample time")
        if frame["nb_samples"] <= 0:
            raise ValueError("Exported PCM packet has no valid samples")
        position += frame["nb_samples"]
    if position != sample_frames:
        raise ValueError("Audio packet sample total does not match decoded audio")
    return {"sampleFrames": sample_frames, "channels": 2, "rate": 48000,
            "musicStartSample": 5760, "lastSignalSampleExclusive": 53760,
            "maximumSampleError": maximum_error, "independentDecodeCommand": command}
