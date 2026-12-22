#!/usr/bin/env python3
"""Compare aligned integer PCM WAVs. Exit 0 for a local edit, 1 for a mismatch, 2 for invalid input."""
import argparse
import json
import math
import struct
import wave


def seconds(value):
    n = float(value)
    if not math.isfinite(n) or n < 0:
        raise ValueError("时间必须是有限的非负秒数")
    return n


def compare(old, new, windows, pad, tail):
    channels, width, rate, frames, compression, _ = old.getparams()
    if compression != "NONE" or old.getparams()[:5] != new.getparams()[:5]:
        raise ValueError("两个文件须为采样率、声道数、位深和总帧数相同的整数 PCM WAV")
    if frames <= 0 or rate <= 0:
        raise ValueError("无有效音频")
    duration = frames / rate
    spans, allowed = [], []
    for window in windows:
        start, end = map(seconds, window.split(":"))
        if not 0 <= start < end <= duration:
            raise ValueError(f"{window} 超出范围或起止顺序错误，音频长 {duration:.9f} 秒")
        lo, hi = round(start * rate), round(end * rate)
        if lo >= hi:
            raise ValueError(f"{window} 按最近采样点取整后为空")
        spans.append((lo, hi))
        left = round(max(0, start - pad) * rate)
        right = round(min(duration, end + pad + tail) * rate)
        allowed.append((left, right))

    # Split at every boundary so each interval has uniform membership, even for overlapping edits.
    edges = sorted({0, frames} | {t for span in spans + allowed for t in span})
    counts = [0] * len(spans)
    total = outside = 0
    frame = struct.Struct(f"{channels * width}s")
    for start, end in zip(edges, edges[1:]):
        changes = 0
        for pos in range(start, end, 32768):
            n = min(32768, end - pos)
            a, b = old.readframes(n), new.readframes(n)
            if len(a) != n * frame.size or len(b) != n * frame.size:
                raise ValueError("WAV 数据提前结束")
            if a != b:
                changes += sum(x != y for x, y in zip(frame.iter_unpack(a), frame.iter_unpack(b)))
        total += changes
        if not any(lo <= start < hi for lo, hi in allowed):
            outside += changes
        for i, (lo, hi) in enumerate(spans):
            if lo <= start < hi:
                counts[i] += changes
    return dict(sample_rate=rate, total_frames=frames, changed_frames=total,
                outside_changed_frames=outside, window_changed_frames=counts,
                passed=outside == 0 and all(counts))


def main():
    p = argparse.ArgumentParser(description="按帧比较两份 PCM WAV，检查修订是否只发生在指定位置。")
    p.add_argument("old")
    p.add_argument("new")
    p.add_argument("--window", action="append", required=True, metavar="START:END",
                   help="秒，左闭右开，可重复。每个原始窗口都须有改动，输出按输入顺序计数。")
    p.add_argument("--pad", type=seconds, default=0.0, help="每个窗口前后允许的余量（秒）")
    p.add_argument("--tail", type=seconds, default=0.0, help="仅在窗口末尾额外允许的混响尾音（秒）")
    args = p.parse_args()
    try:
        with wave.open(args.old, "rb") as old, wave.open(args.new, "rb") as new:
            report = compare(old, new, args.window, args.pad, args.tail)
    except (OSError, ValueError, EOFError, wave.Error, struct.error, OverflowError) as exc:
        p.error(str(exc) or "WAV 无效")
    print(json.dumps(report))
    return 0 if report["passed"] else 1


if __name__ == "__main__":
    raise SystemExit(main())
