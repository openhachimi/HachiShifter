"""Estimate vowel starts on one isolated dry WAV. Input times in seconds, lag in ms (+ late).

Exit 0 if all syllables yield estimates, 1 if any are missing, 2 for invalid input.
Review flags and summary numbers are diagnostics. Listen before adjusting a marker.
"""
import argparse
import csv
import json
from pathlib import Path

import numpy as np
import soundfile as sf


def mode(row):
    name = row.get("detector", "auto")
    if name == "auto":
        label = row["label"].strip().lower()
        if label in ("八", "吧", "巴", "啊", "a", "ba"):
            return "open"
        if label in ("比", "笔", "闭", "币", "bi"):
            return "prevoiced"
        if label in ("呀", "鸭", "哟", "ya", "yo"):
            return "glide"
        return "standard"
    if name not in ("standard", "open", "prevoiced", "glide"):
        raise ValueError(f"Unknown detector: {name}")
    return name


def lags(x, sr, target, kind, midi):
    # Centred windows sampled every millisecond. Lower registers need more cycles.
    hz = 440 * 2 ** ((midi - 69) / 12)
    span = min(.048, max(.012, 3.6 / hz))
    width = round(span * sr / 2) * 2
    nfft = 1 << (2 * width - 1).bit_length()
    offsets = np.rint(np.arange(int(1000 * len(x) / sr)) * sr / 1000).astype(int)
    frames = np.lib.stride_tricks.sliding_window_view(np.pad(x, width // 2), width)[offsets]
    power = abs(np.fft.rfft(frames * np.hanning(width), nfft)) ** 2
    freq = np.fft.rfftfreq(nfft, 1 / sr)
    ac = np.fft.irfft(power)
    lower = min(220, max(55, .7 * hz))
    upper = min(1300, max(840, 1.15 * hz))
    corr = ac[:, round(sr / upper):round(sr / lower)].max(1) / np.maximum(ac[:, 0], 1e-12)
    total = max(power.sum(1).max(), 1e-12)

    def band(a, b):
        return 10 * np.log10(np.maximum(power[:, (freq > a) & (freq <= b)].sum(1) / total, 1e-12))

    def relative(v):
        return v - np.percentile(v, 92)

    low = band(min(165, .6 * hz), 950)
    mid = band(950, 3500)
    vowel = 10 * np.log10(10 ** (.1 * low) + 10 ** (.1 * mid))
    score = relative(mid if kind == "open" else low)
    if kind in ("prevoiced", "glide"):
        score = np.minimum(score, vowel + 3)
    if kind == "prevoiced":
        score = np.minimum(score, mid + 8)
    energy = relative(vowel)
    results = []
    for level, periodic in ((-25, .35), (-20, .40), (-18, .47), (-15, .50)):
        good = (score > level) & (corr > periodic) & (energy > level - 3)
        # Require at least ten supported frames within eleven milliseconds.
        hits = np.flatnonzero(np.convolve(good, np.ones(11), "valid") >= 10)
        results.append(int(hits[0]) + 1 - target if hits.size else None)
    return results


def measure(wav, row):
    sr = wav.samplerate
    start, at, dur = [float(row[k]) for k in ("start", "at", "duration")]
    midi = float(row.get("midi", 69))
    end = start + dur
    if not (0 <= start <= at < end <= (len(wav) + 1) / sr and 0 <= midi <= 127):
        raise ValueError(f"Check times or MIDI for event {row['index']}")
    kind = mode(row)
    first = max(start, at - .25)
    target = round((at - first) * 1000)
    wav.seek(round(first * sr))
    frames = round(min(end, at + .090) * sr) - round(first * sr)
    x = wav.read(frames, always_2d=True)
    if not np.isfinite(x).all():
        raise ValueError("Non-finite audio")
    estimates = [None] * 4
    flags = []
    if frames < sr * .020:
        status = "too_short"
    elif np.max(x.std(axis=0)) < 1e-5:
        status = "silent"
    else:
        mono = x.mean(axis=1)
        if mono.std() < .2 * x.std(axis=0).max():
            mono = x[:, x.std(axis=0).argmax()]
        estimates = lags(mono, sr, target, kind, midi)
        lag = estimates[1]
        if lag is None:
            status = "undetected"
        else:
            if None in estimates or max(estimates) - min(estimates) > 9:
                flags.append("threshold_sensitive")
            if abs(lag) > 7:
                flags.append("off_beat")
            if lag + target <= 2:
                flags.append("left_edge")
            if midi < 58 or mono.std() < 1e-3:
                flags.append("low_or_quiet")
            status = "review" if flags else "estimated"
    return dict(track=row["track"], index=row["index"], label=row["label"], at=at,
                detector=kind, weak_ms=estimates[0], onset_ms=estimates[1],
                medium_ms=estimates[2], firm_ms=estimates[3], status=status, flags=" ".join(flags))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("dry", type=Path)
    parser.add_argument("timing", type=Path)
    parser.add_argument("--track", type=int, default=0, help="Zero-based index in timing.json")
    parser.add_argument("--csv", type=Path, help="New file for per-event measurements")
    args = parser.parse_args()
    try:
        rows = json.loads(args.timing.read_text(encoding="utf-8-sig"))
        if not isinstance(rows, list) or args.track < 0:
            raise ValueError("Expected an array of events and a nonnegative track number")
        for row in rows:
            if not isinstance(row, dict) or any(type(row[k]) is not int or row[k] < 0
                                                for k in ("track", "index")):
                raise ValueError("Expected nonnegative integer track and index")
            if not isinstance(row["label"], str) or not row["label"].strip():
                raise ValueError("Expected a nonempty label")
        selected = [r for r in rows if r["track"] == args.track]
        if not selected or len({r["index"] for r in selected}) != len(selected):
            raise ValueError("Track missing or duplicate event index")
        with sf.SoundFile(args.dry) as f:
            if f.format not in ("WAV", "WAVEX", "RF64") or not 8000 <= f.samplerate <= 192000:
                raise ValueError("Expected an 8–192 kHz dry WAV")
            data = [measure(f, row) for row in selected]
        if args.csv:
            with args.csv.open("x", encoding="utf-8-sig", newline="") as f:
                writer = csv.DictWriter(f, fieldnames=list(data[0]))
                writer.writeheader()
                writer.writerows(data)
    except (ValueError, TypeError, OverflowError, KeyError, OSError, RuntimeError, AttributeError) as exc:
        parser.error(str(exc))
    delays = [r["onset_ms"] for r in data if r["onset_ms"] is not None]
    report = dict(track=args.track, count=len(data), detected=len(delays),
                  median_ms=float(np.median(delays)) if delays else None,
                  p95_abs_ms=round(float(np.percentile(np.abs(delays), 95)), 2) if delays else None,
                  max_abs_ms=max(map(abs, delays), default=None),
                  review=[{k: r[k] for k in ("index", "label", "onset_ms", "status", "flags")}
                          for r in data if r["status"] != "estimated"])
    print(json.dumps(report, ensure_ascii=False, allow_nan=False, indent=2))
    return int(len(delays) != len(data))


if __name__ == "__main__":
    raise SystemExit(main())

