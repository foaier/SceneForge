"""只读核验 Matroska 视频轨默认帧时长；不把 ffprobe 近似帧率当成精确有理数。"""

from fractions import Fraction


def read_vint(stream, identifier=False):
    first = stream.read(1)
    if not first or first[0] == 0:
        raise ValueError("Invalid EBML variable-length integer")
    width = 1
    marker = 128
    while not first[0] & marker:
        width += 1
        marker >>= 1
    if width > (4 if identifier else 8):
        raise ValueError("EBML integer exceeds the supported identifier/size width")
    tail = stream.read(width - 1)
    if len(tail) != width - 1:
        raise ValueError("Truncated EBML integer")
    value = first[0] if identifier else first[0] & (marker - 1)
    for byte in tail:
        value = value * 256 + byte
    if not identifier and value == (1 << (7 * width)) - 1:
        return None
    return value


def elements(stream, start, end):
    position = start
    while position < end:
        stream.seek(position)
        identifier = read_vint(stream, identifier=True)
        size = read_vint(stream)
        body = stream.tell()
        limit = end if size is None else body + size
        if body > limit or limit > end or limit <= position:
            raise ValueError("EBML element exceeds its parent")
        yield identifier, body, limit
        position = limit


def video_duration_ns(path):
    with path.open("rb") as stream:
        size = path.stat().st_size
        for element, body, limit in elements(stream, 0, size):
            if element != 0x18538067:  # Segment
                continue
            for element, body, limit in elements(stream, body, limit):
                if element != 0x1654AE6B:  # Tracks
                    continue
                durations = []
                for element, entry, entry_end in elements(stream, body, limit):
                    if element != 0xAE:  # TrackEntry
                        continue
                    fields = {}
                    for field, value, value_end in elements(stream, entry, entry_end):
                        if field not in (0x83, 0x23E383):  # TrackType / DefaultDuration
                            continue
                        if field in fields or not 1 <= value_end - value <= 8:
                            raise ValueError("Duplicate or invalid Matroska track timing field")
                        stream.seek(value)
                        fields[field] = int.from_bytes(stream.read(value_end - value), "big")
                    if fields.get(0x83) == 1:
                        durations.append(fields.get(0x23E383))
                if len(durations) != 1 or not durations[0]:
                    raise ValueError("Export needs one video track with a default duration")
                return durations[0]
    raise ValueError("Matroska video track timing not found")


def verify_frame_rate(path, stream, numerator, denominator):
    # DefaultDuration 的单位是整数纳秒，精确的分数周期不一定可表示。
    # 容器本值和探测器返回的近似周期均须落在一纳秒内，逐帧 PTS 另行核验。
    expected_period = Fraction(denominator * 1_000_000_000, numerator)
    actual_period = video_duration_ns(path)
    reported_rate = Fraction(stream["avg_frame_rate"])
    if reported_rate <= 0 or abs(actual_period - expected_period) >= 1:
        raise ValueError("Matroska default duration does not represent the requested frame rate")
    if abs(Fraction(1_000_000_000, 1) / reported_rate - expected_period) >= 1:
        raise ValueError("Probed frame rate exceeds Matroska nanosecond precision")
    return {"defaultDurationNanoseconds": actual_period, "probedAverageFrameRate": str(reported_rate),
            "requestedFrameRate": str(Fraction(numerator, denominator))}
