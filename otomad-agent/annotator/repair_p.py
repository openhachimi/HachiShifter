"""修复 HubertFA 对齐失败的 P（元音起点）：P 被放到文件末尾、辅音长得离谱、元音只剩几十毫秒。

只改明显出错的条目，区段 ID 不变（已有工程不受影响）。先备份 otto.ini / annotations.json。

    python repair_p.py 日语人力素材/单字 [--apply]
"""
import argparse
import base64
import json
import shutil
import sys
import time
from pathlib import Path

import librosa
import numpy as np

sys.path.insert(0, str(Path(__file__).parent))
from annotate import MIRROR, low_band_rise  # noqa: E402

UNVOICED = ("k", "s", "t", "h", "p", "f", "ch", "sh", "ts")
SR, HOP = 22050, 110


TYPICAL = {}  # 同类辅音中位长度（秒），main() 里填


def suspect(r):
    span = r["end"] - r["start"]
    if span >= 0.25 and (r["consonant_ms"] > 250 or r["vowel_ms"] < max(80, 0.3 * span * 1000)):
        return True  # P 被放到末尾（对齐失败）
    typ = TYPICAL.get(initial(r["romaji"]))
    return bool(typ) and r["consonant_ms"] / 1000 < 0.5 * typ  # 辅音标得过短（P 太早）


def initial(rom):
    for c in ("ch", "sh", "ts", "ky", "gy", "ny", "hy", "by", "py", "my", "ry", "dy", "j", "f"):
        if rom.startswith(c):
            return c
    return rom[0] if rom and rom[0] not in "aiueo" else ""


def typical_consonant(rows):
    """同一个库里对齐成功（置信度 0.9）的条目，按辅音类别取辅音长度中位数。"""
    by = {}
    for r in rows:
        if r.get("variant") != "short_consonant" and r.get("confidence", 0) >= 0.9 and not suspect(r):
            by.setdefault(initial(r["romaji"]), []).append(r["consonant_ms"] / 1000)
    return {k: float(np.median(v)) for k, v in by.items() if len(v) >= 3}


def new_p(y, r, typical):
    a, b = r["start"], r["end"]
    if b - a < 0.15:
        return None, "区间太短，不修"
    seg = y[int(a * SR):int(b * SR)]
    f0, vf, _ = librosa.pyin(seg, fmin=80, fmax=1500, sr=SR, frame_length=1024, hop_length=HOP)
    rms = librosa.feature.rms(y=seg, frame_length=1024, hop_length=HOP)[0]
    db = 20 * np.log10(np.maximum(rms, 1e-6))[:len(vf)]
    loud = db > db.max() - 12
    onset = None
    for i in range(len(vf) - 5):
        if vf[i:i + 5].all() and loud[i:i + 5].all():
            onset = a + i * HOP / SR
            break
    rom = r["romaji"]
    ini = initial(rom)
    typ = typical.get(ini)
    vowel_only = ini == "" or rom == "n"
    if vowel_only:
        p, how = a, "纯元音"
    elif onset is None:
        return None, "找不到持续有声段"
    elif rom.startswith(UNVOICED):
        p, how = onset, "清辅音：有声起点"
    else:
        rule = low_band_rise(y, SR, max(0.0, a - 0.03), b)
        if rule is not None and a <= rule <= a + 0.3:
            p, how = rule, "浊辅音：低频能量上升"
        else:
            p, how = onset + 0.04, "浊辅音：有声起点+40ms"
    if typ is not None and not vowel_only and p - a > 2.0 * typ and not rom.startswith(UNVOICED):
        p, how = a + typ, f"浊辅音检测过长，用同类辅音中位长度 {typ * 1000:.0f}ms"
    if typ is not None and not vowel_only and p - a < 0.5 * typ:
        p, how = max(onset or a, a) + typ if not rom.startswith(UNVOICED) else a + typ, f"检测值偏短，用同类辅音中位长度 {typ * 1000:.0f}ms"
    p = min(max(a, p), a + 0.35, b - 0.1)
    s2 = y[int(p * SR):int(b * SR)]
    f, v, _ = librosa.pyin(s2, fmin=80, fmax=1500, sr=SR, frame_length=1024, hop_length=220)
    midi = round(float(librosa.hz_to_midi(np.nanmedian(f[v]))), 2) if v.any() else None
    return (round(p, 4), midi), how


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("subdir")
    ap.add_argument("--apply", action="store_true")
    a = ap.parse_args()
    root = MIRROR / a.subdir
    ann_f, ini_f = root / "annotations.json", root / "otto.ini"
    ann = json.loads(ann_f.read_text(encoding="utf-8"))
    rows = ann["rows"]
    fixes = {}
    typical = typical_consonant(rows)
    TYPICAL.update(typical)
    print("同类辅音中位长度(ms):", {k: round(v * 1000) for k, v in sorted(typical.items())})
    for r in rows:
        if r.get("variant") == "short_consonant" or not suspect(r) or r["romaji"] in ("n", "N"):
            continue
        y, _ = librosa.load(str(root / r["file"]), sr=SR, mono=True)
        res, how = new_p(y, r, typical)
        if res is None:
            print(f"  跳过 {r['file']}: {how}")
            continue
        p, midi = res
        fixes[r["file"]] = (p, midi, how)
        print(f"{r['file']:16s} {r['romaji']:4s} P {r['p']:.3f}->{p:.3f}  辅音 {r['consonant_ms']:.0f}->{(p - r['start']) * 1000:.0f}ms"
              f"  元音 {r['vowel_ms']:.0f}->{(r['end'] - p) * 1000:.0f}ms  音高 {r.get('median_midi')}->{midi}  ({how})")
    if not a.apply:
        print(f"{len(fixes)} 条待修（加 --apply 写入）")
        return
    stamp = time.strftime("%Y%m%d-%H%M%S")
    shutil.copy2(ann_f, ann_f.with_suffix(f".json.bak-{stamp}"))
    shutil.copy2(ini_f, ini_f.with_suffix(f".ini.bak-{stamp}"))
    edits = {}  # region_id -> (start_s, p_s)
    for r in rows:
        if r["file"] not in fixes or r.get("variant") == "short_consonant":
            continue  # 短辅音版本带分段元数据且默认不参与选字，不动
        p, midi, how = fixes[r["file"]]
        r["p"] = p
        r["consonant_ms"] = round((p - r["start"]) * 1000, 1)
        r["vowel_ms"] = round((r["end"] - p) * 1000, 1)
        if midi is not None:
            r["median_midi"] = midi
        r.setdefault("notes", []).append(f"P 修复（{how}）")
        edits[r["region_id"]] = (r["start"], p)
    lines = ini_f.read_text(encoding="utf-8").splitlines()
    done = 0
    for i, line in enumerate(lines):
        rid = line.split("=", 1)[0]
        if rid not in edits:
            continue
        start, p = edits[rid]
        head, rest = line.split("=", 1)
        parts = rest.split("|")
        meta = next((x for x in parts if x.startswith("meta:")), "")
        if parts[3].count(":") != 2 or (meta and "segments" in base64.b64decode(meta[5:] + "==").decode("utf-8", "ignore")):
            print("  跳过（多分段条目）", rid)
            continue
        s_ms, e_ms = parts[1].split(",")
        p_ms, s_new = p * 1000, start * 1000
        parts[1] = f"{s_new:.1f},{e_ms}"
        ovl = parts[2].split(",")[2]
        parts[2] = f"{p_ms - s_new:.1f},{p_ms - s_new:.1f},{ovl}"
        parts[3] = f"C:{p_ms:.1f},V:{e_ms}"
        lines[i] = head + "=" + "|".join(parts)
        done += 1
    ini_f.write_bytes(("\n".join(lines) + "\n").encode("utf-8"))  # 保持 LF（write_text 在 Windows 会写成 CRLF）
    ann_f.write_text(json.dumps(ann, ensure_ascii=False, indent=1), encoding="utf-8")
    print(f"已写入：otto.ini {done} 行，annotations.json {len(edits)} 行；备份后缀 {stamp}")


if __name__ == "__main__":
    main()
