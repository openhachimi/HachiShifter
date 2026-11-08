"""每个音“放在哪里”：辅音/元音相对音符起点的位置、音与音之间的音量衔接。

用 HubertFA 日语对齐（已知歌词），对几种音频做同样的测量：

    python note_placement.py <task.json> name=<wav>@<task 起点在音频里的秒数> ...
"""
import json
import os
import sys
from pathlib import Path

import librosa
import numpy as np
import soundfile as sf

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent)); sys.path.insert(0, str(HERE.parent / "annotator"))
import otomad_config as cfg  # noqa: E402
from kana import to_romaji  # noqa: E402

VOWELISH = {"a", "i", "u", "e", "o", "N", "cl"}
SR = 44100


def align(wav, t0, mel, spb, work):
    roma = [to_romaji(n["lyric"]) for n in mel]
    y, _ = librosa.load(wav, sr=SR, mono=True)
    a = max(0.0, t0 + mel[0]["start_beat"] * spb - 0.5)
    b = t0 + (mel[-1]["start_beat"] + mel[-1]["beats"]) * spb + 0.5
    seg = y[int(a * SR):int(b * SR)]
    work.mkdir(parents=True, exist_ok=True)
    sf.write(work / "seg.wav", seg, SR)
    cwd = os.getcwd(); os.chdir(cfg.HFA_DIR); sys.path.insert(0, str(cfg.HFA_DIR))
    try:
        from onnx_infer import InferenceOnnx
        from tools.g2p import DictionaryG2P
        inf = InferenceOnnx(onnx_path=cfg.HFA_MODEL / "model.onnx")
        inf.load_config(); inf.init_decoder(); inf.load_model()
        g2p = DictionaryG2P("ja" if inf.vocab["language_prefix"] else None, cfg.HFA_MODEL / "japanese_dict_full.txt")
        ph, wd, idx = g2p(" ".join(roma))
        inf.dataset = [(work / "seg.wav", ph, wd, idx)]
        inf.predictions = []
        inf.infer(non_lexical_phonemes="AP", pad_times=1, pad_length=5)
    finally:
        os.chdir(cwd)
    words = [w for w in inf.predictions[0][2] if w.text not in {"SP", "AP", "EP", ""}]
    out = []
    for w in words:
        phs = [x for x in w.phonemes if x.text not in {"SP", "AP", "EP", ""}]
        first = phs[0].text.split("/")[-1]
        if first in VOWELISH or len(phs) == 1:
            cs, vs = None, phs[0].start
        else:
            cs, vs = phs[0].start, phs[1].start if len(phs) > 1 else phs[0].end
        out.append({"cons": first if cs is not None else "", "cs": None if cs is None else a + cs - t0,
                    "vs": a + vs - t0, "ve": a + phs[-1].end - t0})
    return out, y, a


def measure(name, wav, t0, mel, spb):
    al, y, a0 = align(wav, t0, mel, spb, HERE / "_align" / name)
    n = min(len(al), len(mel))
    hop = int(SR * 0.005)
    rms = librosa.feature.rms(y=y, frame_length=int(SR * 0.02), hop_length=hop)[0]
    db = 20 * np.log10(rms + 1e-9)
    lv = lambda t: db[min(len(db) - 1, max(0, int((t0 + t) * SR / hop)))]  # noqa: E731
    rows = []
    for i in range(n):
        s = mel[i]["start_beat"] * spb; e = s + mel[i]["beats"] * spb
        r = al[i]
        rows.append({"i": i, "cons": r["cons"], "dur": e - s,
                     "cons_lead": None if r["cs"] is None else r["cs"] - s,
                     "vowel_off": r["vs"] - s, "cons_len": None if r["cs"] is None else r["vs"] - r["cs"],
                     "end_off": r["ve"] - e})
    # 音与音之间：紧挨着的两个音，边界附近最低音量 比 两边元音中段 低多少
    dips = []
    for i in range(n - 1):
        s1 = mel[i + 1]["start_beat"] * spb; e0 = (mel[i]["start_beat"] + mel[i]["beats"]) * spb
        if s1 - e0 > 0.02:
            continue
        mid0 = (mel[i]["start_beat"] + 0.6 * mel[i]["beats"]) * spb
        mid1 = (mel[i + 1]["start_beat"] + 0.6 * mel[i + 1]["beats"]) * spb
        ref = min(lv(mid0), lv(mid1))
        lo = min(lv(s1 + d) for d in np.arange(-0.08, 0.08, 0.005))
        dips.append((al[i + 1]["cons"] if i + 1 < len(al) else "", ref - lo))
    return rows, dips


def summarize(name, rows, dips):
    import collections
    print(f"\n== {name}（对齐 {len(rows)} 个音）")
    lead = [r["cons_lead"] for r in rows if r["cons_lead"] is not None]
    voff = [r["vowel_off"] for r in rows]
    print(f"  辅音起点 相对音符起点：中位 {np.median(lead) * 1000:+.0f} ms（p25 {np.percentile(lead, 25) * 1000:+.0f}, p75 {np.percentile(lead, 75) * 1000:+.0f}）")
    print(f"  元音起点 相对音符起点：中位 {np.median(voff) * 1000:+.0f} ms（p25 {np.percentile(voff, 25) * 1000:+.0f}, p75 {np.percentile(voff, 75) * 1000:+.0f}）")
    by = collections.defaultdict(list)
    for r in rows:
        if r["cons_len"] is not None:
            by[r["cons"]].append(r["cons_len"] * 1000)
    print("  辅音长度(ms)：" + "  ".join(f"{k}:{np.median(v):.0f}(n{len(v)})" for k, v in sorted(by.items(), key=lambda kv: -len(kv[1])) if len(v) >= 3))
    short = [r for r in rows if r["dur"] < 0.2]; long_ = [r for r in rows if r["dur"] >= 0.2]
    for lab, X in (("短音<0.2s", short), ("长音≥0.2s", long_)):
        if X:
            print(f"  {lab} n={len(X)}：元音起点 {np.median([r['vowel_off'] for r in X]) * 1000:+.0f} ms，"
                  f"元音结束 相对音符结束 {np.median([r['end_off'] for r in X]) * 1000:+.0f} ms")
    d = np.array([x[1] for x in dips])
    if len(d):
        print(f"  紧挨的音之间音量下陷：中位 {np.median(d):.1f} dB，>10 dB 占 {np.mean(d > 10):.0%}，>20 dB 占 {np.mean(d > 20):.0%}（n={len(d)}）")
        vowel_next = [x[1] for x in dips if x[0] == ""]
        if vowel_next:
            print(f"    其中后一个音以元音开头：中位 {np.median(vowel_next):.1f} dB（n={len(vowel_next)}）")


def main():
    task = json.loads(Path(sys.argv[1]).read_text(encoding="utf-8"))
    mel = [n for n in task["melody"]]; spb = 60 / task["bpm"]
    allrows = {}
    for arg in sys.argv[2:]:
        name, rest = arg.split("=", 1)
        wav, t0 = rest.rsplit("@", 1)
        rows, dips = measure(name, wav, float(t0), mel, spb)
        summarize(name, rows, dips)
        allrows[name] = {"rows": rows, "dips": dips}
    (HERE / "note_placement.json").write_text(json.dumps(allrows, ensure_ascii=False, default=float), encoding="utf-8")


if __name__ == "__main__":
    main()
