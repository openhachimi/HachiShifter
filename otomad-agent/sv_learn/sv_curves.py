"""从 SV 渲染（重音Teto、默认参数）提取音高线，按 agent 任务的音符切成 per-note 曲线（pitch_curves 格式）。

    python sv_curves.py <render.wav> <task.json> <out.json> [--beat-offset auto]

曲线是相对 A440 的 MIDI（不是绝对），agent 会再加任务的 tuning_offset。
"""
import argparse
import json
from pathlib import Path

import librosa
import numpy as np

SR, HOP = 22050, 110  # 5 ms


def f0_track(wav, cache):
    if Path(cache).exists():
        z = np.load(cache)
        return z["t"], z["midi"]
    y, _ = librosa.load(wav, sr=SR, mono=True)
    f0, vf, _ = librosa.pyin(y, fmin=130, fmax=1100, sr=SR, frame_length=1024, hop_length=HOP)
    midi = np.where(vf, librosa.hz_to_midi(np.nan_to_num(f0, nan=1.0)), np.nan)
    t = np.arange(len(midi)) * HOP / SR
    np.savez(cache, t=t, midi=midi)
    return t, midi


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("wav"); ap.add_argument("task"); ap.add_argument("out")
    ap.add_argument("--beat-offset", default="auto")
    a = ap.parse_args()
    task = json.loads(Path(a.task).read_text(encoding="utf-8"))
    bpm = task["bpm"]; spb = 60.0 / bpm
    mel = task["melody"]
    t, midi = f0_track(a.wav, a.wav + ".f0.npz")

    def med(b0, beats):
        s, e = b0 * spb, (b0 + beats) * spb
        m = (t >= s + 0.3 * (e - s)) & (t < e) & ~np.isnan(midi)
        return np.median(midi[m]) if m.sum() >= 3 else np.nan

    if a.beat_offset == "auto":  # 找让音高序列吻合最好的起点（任务从 ustx 的 origin_tick 起算）
        guess = task["source"]["origin_tick"] / 480.0
        best = None
        for off in np.arange(guess - 8, guess + 8.001, 0.125):
            err = [abs(med(off + n["start_beat"], n["beats"]) - n["midi"]) for n in mel[:60]]
            err = [x for x in err if np.isfinite(x)]
            sc = np.median(err) if len(err) > 30 else 99
            if best is None or sc < best[0]:
                best = (sc, off)
        off = best[1]
        print(f"beat offset {off} (origin_tick guess {guess}), median |note-f0| {best[0] * 100:.0f} cents")
    else:
        off = float(a.beat_offset)
    curves, miss = {}, 0
    for i, n in enumerate(mel):
        s = (off + n["start_beat"]) * spb; d = n["beats"] * spb
        m = (t >= s) & (t <= s + d) & ~np.isnan(midi)
        if m.sum() < 3:
            miss += 1
            continue
        tt, vv = t[m] - s, midi[m]
        keep = np.arange(0, len(tt), 2)  # 10 ms
        curves[str(i)] = [[round(float(tt[k]), 3), round(float(vv[k]), 3)] for k in keep]
    Path(a.out).write_text(json.dumps(curves), encoding="utf-8")
    dev = [np.median([p[1] for p in c]) - mel[int(k)]["midi"] for k, c in curves.items()]
    print(f"notes {len(mel)}, curves {len(curves)}, no voiced data {miss}; median note offset {np.median(dev) * 100:.0f} cents")


if __name__ == "__main__":
    main()
