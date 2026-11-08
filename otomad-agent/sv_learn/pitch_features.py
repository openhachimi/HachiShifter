"""比较几种音高线的“唱法特征”：音符间过渡、长音颤音、句尾。

    python pitch_features.py <task.json> name=<per-note curves.json | snapshot.json> ...

per-note curves: {"note_index": [[t_local, midi], ...]}；snapshot: HachiShifter project_snapshot（用 rendered_target_cents）。
"""
import json
import sys
from pathlib import Path

import numpy as np

DT = 0.01


def timeline_from_curves(curves, mel, spb):
    pts = []
    for k, c in curves.items():
        s = mel[int(k)]["start_beat"] * spb
        pts += [(s + t, v) for t, v in c]
    return pts


def timeline_from_snapshot(snap):
    pts = []
    for tr in snap["tracks"]:
        if tr.get("muted") or not tr.get("compose", True):
            continue
        for c in tr["clips"]:
            for n in c["notes"]:
                if (n.get("label") or "").upper() == "R":
                    continue
                t0 = c["start_seconds"] + n["start_seconds"]
                for p in n.get("contour") or []:
                    if p["voiced"] and 0 <= p["time_seconds"] <= n["duration_seconds"]:
                        pts.append((t0 + p["time_seconds"], n["midi"] + p["rendered_target_cents"] / 100))
    return pts


def grid(pts, end):
    g = np.full(int(end / DT) + 1, np.nan)
    acc = {}
    for t, v in pts:
        k = int(round(t / DT))
        if 0 <= k < len(g):
            acc.setdefault(k, []).append(v)
    for k, vs in acc.items():
        g[k] = np.mean(vs)
    return g


def features(g, mel, spb):
    cents = lambda a: 100 * a  # noqa: E731
    trans, vib, ends = [], [], []
    for i in range(len(mel) - 1):
        a, b = mel[i], mel[i + 1]
        e = (a["start_beat"] + a["beats"]) * spb
        s = b["start_beat"] * spb
        if s - e > 0.02 or a["midi"] == b["midi"]:
            continue
        iv = b["midi"] - a["midi"]
        k0 = int((s - 0.25) / DT); k1 = int((s + 0.25) / DT)
        seg = g[k0:k1]; ts = np.arange(k0, k1) * DT - s
        ok = ~np.isnan(seg)
        if ok.sum() < 30:
            continue
        x = (seg - a["midi"]) / iv  # 0 = 前一音, 1 = 后一音
        x = np.where(ok, x, np.nan)
        def first(cond):
            idx = np.where(cond & ok)[0]
            return ts[idx[0]] if len(idx) else np.nan
        t10, t50, t90 = first(x >= 0.1), first(x >= 0.5), first(x >= 0.9)
        after = x[(ts > t50) & (ts < t50 + 0.2)] if np.isfinite(t50) else np.array([])
        over = cents(np.nanmax(after) - 1) * abs(iv) if len(after) else np.nan
        before = x[(ts > -0.25) & (ts < (t10 if np.isfinite(t10) else 0))]
        prep = cents(-np.nanmin(before)) * abs(iv) if len(before) else np.nan
        trans.append((iv, t10, t50, t90, over, prep))
    for i, n in enumerate(mel):
        s = n["start_beat"] * spb; d = n["beats"] * spb
        k0, k1 = int((s + 0.12) / DT), int((s + d - 0.05) / DT)
        seg = g[k0:k1]
        if d >= 0.4 and np.isfinite(seg).mean() > 0.8:
            seg = np.interp(np.arange(len(seg)), np.where(np.isfinite(seg))[0], seg[np.isfinite(seg)])
            trend = np.convolve(seg, np.ones(15) / 15, mode="same")
            osc = (seg - trend)[8:-8] * 100
            if len(osc) > 20:
                zc = np.sum(np.diff(np.sign(osc)) != 0) / 2 / (len(osc) * DT)
                env = np.abs(osc); half = len(env) // 2
                vib.append((d, 2.83 * np.std(osc), zc, np.mean(env[:half]), np.mean(env[half:])))
        nxt = mel[i + 1] if i + 1 < len(mel) else None
        if nxt is None or nxt["start_beat"] * spb - (s + d) > 0.15:
            tail = g[int((s + d - 0.08) / DT):int((s + d) / DT)]
            body = g[int((s + 0.3 * d) / DT):int((s + 0.7 * d) / DT)]
            if np.isfinite(tail).sum() >= 3 and np.isfinite(body).sum() >= 3:
                ends.append(100 * (np.nanmean(tail[-3:]) - np.nanmedian(body)))
    return np.array(trans, float), np.array(vib, float), np.array(ends, float)


def main():
    task = json.loads(Path(sys.argv[1]).read_text(encoding="utf-8"))
    mel = task["melody"]; spb = 60 / task["bpm"]
    end = (mel[-1]["start_beat"] + mel[-1]["beats"]) * spb + 1
    for arg in sys.argv[2:]:
        name, path = arg.split("=", 1)
        d = json.loads(Path(path).read_text(encoding="utf-8"))
        pts = timeline_from_snapshot(d) if "tracks" in d else timeline_from_curves(d, mel, spb)
        T, V, E = features(grid(pts, end), mel, spb)
        print(f"\n== {name}")
        if len(T):
            up, dn = T[T[:, 0] > 0], T[T[:, 0] < 0]
            for lab, X in (("上行", up), ("下行", dn)):
                if len(X):
                    print(f"  {lab}过渡 n={len(X)}: 10%点 {np.nanmedian(X[:, 1]) * 1000:+.0f}ms  50%点 {np.nanmedian(X[:, 2]) * 1000:+.0f}ms  "
                          f"90%点 {np.nanmedian(X[:, 3]) * 1000:+.0f}ms  (相对音符边界)  冲过头 {np.nanmedian(X[:, 4]):.0f}c  反向预备 {np.nanmedian(X[:, 5]):.0f}c")
        if len(V):
            print(f"  长音(≥0.4s) n={len(V)}: 颤音峰峰 {np.median(V[:, 1]):.0f}c  频率 {np.median(V[:, 2]):.1f}Hz  前半/后半起伏 {np.median(V[:, 3]):.0f}/{np.median(V[:, 4]):.0f}c")
        if len(E):
            print(f"  句尾 n={len(E)}: 最后80ms 相对音身 中位 {np.median(E):+.0f}c  下滑>30c 占 {np.mean(E < -30):.0%}")


if __name__ == "__main__":
    main()
