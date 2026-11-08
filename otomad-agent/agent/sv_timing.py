"""用 Synthesizer V（SV1 / Flat 声库）的时长模型决定每个音的辅音和元音时长。

依赖 D:/sv声库/my_voice_project/TrainSV_work/opensv_train（SV1 模型的开源复现，直接读声库文件）。

    from sv_timing import predict_timing
    rows = predict_timing(melody, bpm, voice="Kasane Teto")
    # rows[i] = {"consonants": [(符号, 秒)], "consonant_seconds": 辅音总长（在音符起点之前）,
    #            "vowel_seconds": 元音从音符起点开始的时长, "note_seconds": 音符时长}
"""
from __future__ import annotations

import sys
from functools import lru_cache
from pathlib import Path

OPENSV = Path(r"D:/sv声库/my_voice_project/TrainSV_work")
DATABASES = Path(r"C:/Users/30949/Documents/OPSV/Dreamtonics/Synthesizer V Studio/databases")
sys.path.insert(0, str(OPENSV))
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "annotator"))

REST = 0.1          # SV 训练数据的句首/句尾静音上下文
PHRASE_GAP = 0.25   # 音符间空隙超过这个秒数就当作换句
SPECIAL = {"n": ["N"], "N": ["N"], "っ": ["cl"], "cl": ["cl"]}
MULTI = ("ky", "gy", "ny", "hy", "by", "py", "my", "ry", "ch", "sh", "ts", "dy", "ty")


def phonemes(kana: str) -> list[str]:
    from kana import to_romaji
    r = to_romaji(kana) or ""
    if r in SPECIAL or kana in SPECIAL:
        return SPECIAL.get(r) or SPECIAL[kana]
    if not r:
        return []
    vowel = r[-1]
    cons = r[:-1]
    if not cons:
        return [vowel]
    return [cons, vowel] if (len(cons) == 1 or cons in MULTI) else list(cons) + [vowel]


@lru_cache(maxsize=8)
def _model(voice: str):
    from opensv_train.voice import load_voice
    from opensv_train.duration import DurationModel
    folder = DATABASES / voice
    path = next(folder.glob("*.nofs"), None) or folder
    return DurationModel(load_voice(path).models["duration"])


def predict_timing(melody: list[dict], bpm: float, voice: str = "Kasane Teto") -> list[dict]:
    """melody: [{start_beat, beats, midi, lyric}]。返回与 melody 等长的列表（无歌词的音返回 None）。"""
    from opensv_train.duration import Syllable
    spb = 60.0 / bpm
    model = _model(voice)
    out: list[dict | None] = [None] * len(melody)
    order = sorted(range(len(melody)), key=lambda i: melody[i]["start_beat"])
    # 按空隙分句：每句 [sil] + 音符(+句内空隙 sil) + [sil]
    phrases, cur = [], []
    for i in order:
        if cur:
            prev = melody[cur[-1]]
            gap = (melody[i]["start_beat"] - prev["start_beat"] - prev["beats"]) * spb
            if gap > PHRASE_GAP:
                phrases.append(cur); cur = []
        cur.append(i)
    if cur:
        phrases.append(cur)
    for ph in phrases:
        syl, owner = [Syllable("japanese", ["sil"], REST, melody[ph[0]]["midi"])], [None]
        for k, i in enumerate(ph):
            n = melody[i]
            p = phonemes(n["lyric"])
            if not p:
                continue
            syl.append(Syllable("japanese", p, n["beats"] * spb, n["midi"])); owner.append(i)
            if k + 1 < len(ph):
                nxt = melody[ph[k + 1]]
                gap = (nxt["start_beat"] - n["start_beat"] - n["beats"]) * spb
                if gap > 0.005:
                    syl.append(Syllable("japanese", ["sil"], gap, n["midi"])); owner.append(None)
        syl.append(Syllable("japanese", ["sil"], REST, melody[ph[-1]]["midi"])); owner.append(None)
        pred = model.predict(syl)
        for s_idx, i in enumerate(owner):
            if i is None:
                continue
            mine = [p for p in pred if p.syllable == s_idx]
            vowel_iv = s_idx
            cons = [(p.symbol, p.seconds) for p in mine if p.interval != vowel_iv]
            vow = sum(p.seconds for p in mine if p.interval == vowel_iv)
            out[i] = {"consonants": cons, "consonant_seconds": sum(s for _, s in cons),
                      "vowel_seconds": vow, "note_seconds": melody[i]["beats"] * spb}
    return out


if __name__ == "__main__":
    import json
    task = json.loads(Path(sys.argv[1]).read_text(encoding="utf-8"))
    rows = predict_timing(task["melody"], task["bpm"], sys.argv[2] if len(sys.argv) > 2 else "Kasane Teto")
    for n, r in list(zip(task["melody"], rows))[:20]:
        print(n["lyric"], r and {k: (round(v, 3) if isinstance(v, float) else v) for k, v in r.items()})
