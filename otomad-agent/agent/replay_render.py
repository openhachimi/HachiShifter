"""同一套素材（某次运行记录的 picks）+ 同样的音高线/音量/衔接，只换渲染算法设置。

    python replay_render.py runs/<运行目录> --task tasks_local/t10_wonder.json --name mld5_user \
        --render '{"pitch_algorithm":"mld5","stretch_algorithm":"melodyne-hybrid","render_order":"process-then-splice","merge_contiguous_source":true}'
输出 runs/<运行目录>/replay/<name>/，结果追加到 replay/variants.json。
"""
import argparse
import hashlib
import json
import shutil
from pathlib import Path

import tools
from tools import Session


UNVOICED = ("ch", "sh", "ts", "s", "t", "k", "h", "p", "f")


def consonant_release(s, fade, voiced_dip_db):
    """SV/原唱的唱法：后一个音的辅音一开始，前一个元音就收掉。
    清辅音：前一个音在辅音起点用 fade 秒淡到 -60 dB；浊辅音：只下沉 voiced_dip_db。须在 disconnect 之后调用。"""
    from kana import to_romaji
    snap = s.mcp.call_json("project_snapshot")
    done = {"unvoiced": 0, "voiced": 0}
    for tr in snap["tracks"]:
        if tr.get("muted") or not tr.get("compose", True):
            continue
        ns = []
        for c in tr["clips"]:
            for n in c["notes"]:
                if (n.get("label") or "").upper() != "R":
                    ns.append((c["start_seconds"] + n["start_seconds"], n))
        ns.sort(key=lambda x: x[0])
        for (a0, A), (b0, B) in zip(ns, ns[1:]):
            cons = sum(g["source_end_seconds"] - g["source_start_seconds"] for g in B.get("native_segments", []) if g["role"] == "consonant")
            if b0 - (a0 + A["duration_seconds"]) > 0.03:
                continue  # 前后不相接
            if cons < 0.01:  # 元音开头：前一个音在后一个元音起点前后 10 ms 内交叉淡出，不叠元音
                t_v = b0 - a0
                if t_v > fade:
                    s.mcp.call("set_note", note_id=A["id"], amplitude_envelope=[[round(t_v - fade, 4), 0.0], [round(t_v + fade, 4), -60.0]])
                    done["vowel"] = done.get("vowel", 0) + 1
                continue
            rom = to_romaji(B.get("label") or "") or ""
            t_c = b0 - cons - a0  # 后一个音辅音起点，相对 A 的起点
            if t_c <= fade:
                continue
            t_v = b0 - a0  # 后一个音元音起点（= 音符起点），前一个音最晚在这里停
            if rom.startswith(UNVOICED):
                env = [[round(t_c - fade, 4), 0.0], [round(t_c, 4), -60.0]]; done["unvoiced"] += 1
            else:
                env = [[round(t_c - fade, 4), 0.0], [round(t_c, 4), -abs(voiced_dip_db)],
                       [round(max(t_c + 0.001, t_v - fade), 4), -abs(voiced_dip_db)], [round(t_v + 0.005, 4), -60.0]]; done["voiced"] += 1
            ok, text = s.mcp.call("set_note", note_id=A["id"], amplitude_envelope=env)
            if not ok:
                return {"error": text[:200]}
    return done


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("run")
    ap.add_argument("--task", required=True)
    ap.add_argument("--name", required=True)
    ap.add_argument("--render", required=True, help="set_track 参数 JSON")
    ap.add_argument("--tail-ratio", type=float, default=0.15)
    ap.add_argument("--pitch", default="run", help="run=沿用运行时的音高线来源；none=不画线，只把音符设到 乐谱+定音偏移")
    ap.add_argument("--drift", type=float, default=None, help="给定则覆盖拉平（默认流程是 0）")
    ap.add_argument("--modulation", type=float, default=None)
    ap.add_argument("--no-balance", action="store_true", help="不做逐音音量平衡")
    ap.add_argument("--no-legato", action="store_true", help="不做同轨尾巴衔接")
    ap.add_argument("--split", type=int, default=1, help="把音符轮流铺到 K 条轨（不延长、不加包络）")
    ap.add_argument("--save", default=None, help="渲染后另存工程 .hjpx")
    ap.add_argument("--pitch-splits", type=int, default=0, help="--pitch melodyne 时：0=不切，-1=按音高线复杂度不限刀数，N=最多 N 刀")
    ap.add_argument("--split-gain", type=float, default=None)
    ap.add_argument("--min-piece", type=float, default=None)
    ap.add_argument("--min-step", type=float, default=None)
    ap.add_argument("--split-min-dur", type=float, default=None, help="短于这个秒数的音不切")
    ap.add_argument("--short-note", type=float, default=None, help="短于这个秒数的音，漂移不低于 --drift-floor")
    ap.add_argument("--drift-floor", type=float, default=None)
    ap.add_argument("--edge-fade-ms", type=float, default=None, help="尾巴全音量重叠、只在最后 N ms 淡出（Melodyne 式交叉）")
    ap.add_argument("--disconnect", action="store_true", help="最后把所有音符断开为独立的块（断开音频）")
    ap.add_argument("--mute-parity", default=None, choices=["even", "odd"], help="诊断：静音双数(even)或单数(odd)音")
    ap.add_argument("--sv-timing", default=None, help="用这个 SV 声库的时长模型定辅音提前量（写进 UST PreUtterance）")
    ap.add_argument("--consonant-release", action="store_true", help="断开后：后一个音的辅音开始时前一个元音收掉（清辅音全收，浊辅音下沉）")
    ap.add_argument("--release-fade-ms", type=float, default=10.0)
    ap.add_argument("--voiced-dip-db", type=float, default=7.0)
    ap.add_argument("--vowel-fit", default=None, help="stretch|trim，传给 replace_note_material")
    ap.add_argument("--max-vowel-compression", type=float, default=None)
    ap.add_argument("--ref-audio", default=None, help="另存前加一条静音参考轨（从 0 秒开始的原唱片段）")
    a = ap.parse_args()
    run = Path(a.run)
    summ = json.loads((run / "summary.json").read_text(encoding="utf-8"))
    task = json.loads(Path(a.task).read_text(encoding="utf-8"))
    tools.RENDER.clear()
    tools.RENDER.update(json.loads(a.render))
    tools.TIMING.clear()
    if a.sv_timing: tools.TIMING["sv_voice"] = a.sv_timing
    tools.FIT.clear()
    if a.vowel_fit: tools.FIT["vowel_fit"] = a.vowel_fit
    if a.max_vowel_compression: tools.FIT["max_vowel_compression"] = a.max_vowel_compression  # Session 建轨和 legato 复制轨都读这个全局
    out = run / "replay"
    out.mkdir(exist_ok=True)
    d = out / a.name
    if d.exists():
        shutil.rmtree(d)
    d.mkdir()
    s = Session(task, d)
    for k, v in (("tol", a.split_gain), ("min_piece", a.min_piece), ("min_step", a.min_step),
                 ("split_min_duration", a.split_min_dur), ("short_note", a.short_note), ("drift_floor", a.drift_floor)):
        if v is not None:
            s.SPLIT = dict(s.SPLIT, **{k: v})
    s.apply_picks(summ["picks"])
    if a.pitch == "none":
        tune = s._tune()
        for n in s.notes:
            if n.get("material"):
                s.mcp.call("edit_notes_pitch", note_id=n["id"], action="set", midi=n["midi"] + tune)
                n["target"] = n["midi"] + tune
        s.pitch_source = "none"
    elif a.pitch == "source":  # 诊断：每个音唱素材自己的音高（不移调）
        snap0 = s.mcp.call_json("project_snapshot"); centre = {}
        for t in snap0["tracks"]:
            for c in t["clips"]:
                for x in c["notes"]:
                    if x.get("source_midi_center", -1) and x.get("source_midi_center", -1) > 0:
                        centre[x["id"]] = x["source_midi_center"]
        for n in s.notes:
            if n.get("material") and n["id"] in centre:
                s.mcp.call("edit_notes_pitch", note_id=n["id"], action="set", midi=centre[n["id"]])
                n["target"] = centre[n["id"]]
        s.pitch_source = "none"
    elif a.pitch == "melodyne":
        print("melodyne pitch (no split):", s.apply_melodyne_pitch("reference", allow_split=False))
    else:
        s.apply_pitch_curves(summ.get("pitch_source") or "reference")
    if a.drift is not None or a.modulation is not None:
        kw = {k: v for k, v in (("drift", a.drift), ("modulation", a.modulation)) if v is not None}
        for n in s.notes:
            if n.get("material"):
                s.mcp.call("set_note", note_id=n["id"], **kw)
    if a.mute_parity:  # 诊断：静音单/双数音，去掉音与音之间的衔接
        keep = 1 if a.mute_parity == "even" else 0
        for n in s.notes:
            if n.get("material") and n["index"] % 2 != keep:
                s.mcp.call("set_note", note_id=n["id"], gain=0.0)
    if a.split > 1:
        from multitrack import split_round_robin
        split_round_robin(s.mcp, s.track_id, dict(tools.RENDER, volume=s.volume), a.split)
    s.render_and_check()
    if not a.no_balance:
        s.balance_loudness()
    if not a.no_legato:
        s.finalize_legato(tail_ratio=a.tail_ratio, tail_min_ms=20.0, edge_fade_ms=a.edge_fade_ms)
    if a.pitch == "melodyne" and a.pitch_splits != 0:
        print("melodyne pitch (with splits):", s.apply_melodyne_pitch("reference", allow_split=True, max_splits=None if a.pitch_splits < 0 else a.pitch_splits))
    if a.disconnect:
        if a.no_legato:  # 实验：不做尾巴也允许断开（正式流程仍要求先 finalize_legato）
            s.legato_done = True; s.pitch_split_pass_done = True
        print("disconnect:", s.disconnect_all())
    if a.consonant_release:
        print("consonant release:", consonant_release(s, a.release_fade_ms / 1000.0, a.voiced_dip_db))
    chk = s.render_and_check()
    snap = s.mcp.call_json("project_snapshot")
    notes_sample = [{k: n.get(k) for k in ("midi", "drift", "modulation", "flattened")} | {"curve_points": len(n.get("pitch_control_points") or [])}
                    for n in snap["tracks"][0]["clips"][0]["notes"][:4]]
    if a.save:
        if a.ref_audio:
            before = {t["id"] for t in snap["tracks"]}
            ok, text = s.mcp.call("import_audio", path=a.ref_audio, start_seconds=0.0)
            ref = next(t for t in s.mcp.call_json("project_snapshot")["tracks"] if t["id"] not in before)
            s.mcp.call("set_track", track_id=ref["id"], name="原唱参考(静音)", compose=False, muted=True)
        ok, text = s.mcp.call("project_save", path=str(Path(a.save).resolve()))
        print("保存:", text)
    tracks = [{k: t.get(k) for k in ("name", "pitch_algorithm", "stretch_algorithm", "render_order", "merge_contiguous_source")}
              for t in s.mcp.call_json("project_snapshot")["tracks"]]
    s.close()
    wav = Path(chk["render"])
    vj = out / "variants.json"
    result = json.loads(vj.read_text(encoding="utf-8")) if vj.exists() else {}
    result[a.name] = {"wav": str(wav), "score": chk["score"], "md5": hashlib.md5(wav.read_bytes()).hexdigest(),
                      "render": tools.RENDER, "tracks": tracks, "pitch": a.pitch, "drift": a.drift, "modulation": a.modulation,
                      "balance": not a.no_balance, "split": a.split, "legato": not a.no_legato, "project": a.save,
                      "check": {k: chk.get(k) for k in ("in_tune_ratio", "harmonic_ratio", "voicing_mean")},
                      "notes_sample": notes_sample}
    vj.write_text(json.dumps(result, ensure_ascii=False, indent=1), encoding="utf-8")
    print(json.dumps(result[a.name], ensure_ascii=False, indent=1))


if __name__ == "__main__":
    main()
