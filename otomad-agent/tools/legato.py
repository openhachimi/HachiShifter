"""在同一轨开启原生重叠并延长相邻音尾，供尾巴自然接到下一个音头。"""
from __future__ import annotations


def notes_of(mcp, track_id):
    tr = next(t for t in mcp.call_json("project_snapshot")["tracks"] if t["id"] == track_id)
    clip = tr["clips"][0] if tr["clips"] else None
    notes = [n for c in tr["clips"] for n in c["notes"]]
    notes.sort(key=lambda n: n["start_seconds"])
    return tr, clip, notes


def tagged_notes(track):
    tagged = []
    for clip in track["clips"]:
        clip_start = float(clip.get("start_seconds", 0.0))
        tagged.extend((clip_start + n["start_seconds"], n, clip) for n in clip["notes"]
                      if n.get("label", "").upper() != "R")
    return sorted(tagged, key=lambda x: (x[0], x[1]["id"]))


def apply_legato(mcp, track_id: str, tail_ms: float = 60.0, fade_floor_db: float = -40.0,
                 head_cut: dict[int, float] | None = None, tail_ratio: float | None = None,
                 tail_min_ms: float = 20.0, tail_max_ms: float = 200.0, rebind=None,
                 edge_fade_ms: float | None = None, settings: dict | None = None) -> dict:
    """同轨开启重叠后延长并淡出音尾；head_cut = {全局音符序号: 压低 dB}。"""
    options = dict(settings or {})
    options["native_audio_overlap"] = True
    ok, text = mcp.call("set_track", track_id=track_id, **options)
    if not ok:
        raise RuntimeError("enable native same-track overlap: " + text)
    snap = mcp.call_json("project_snapshot")
    track = next(t for t in snap["tracks"] if t["id"] == track_id)
    tagged = tagged_notes(track)
    extended = cut = 0
    # resize_note 只拉长音符和音高数据，不会多读素材音频（score 素材音的时钟不变）：
    # MLD5 拿到的源音高与音频错位。所以先全部拉长，再由 rebind 按新时长重新绑定素材，最后才设包络。
    resized, envs = [], []
    for k, (start, n, clip) in enumerate(tagged):
        env = []
        if head_cut and head_cut.get(k):
            g = -abs(head_cut[k])
            cons = float(n.get("consonant_seconds") or 0.0)
            env += [[-max(cons, 0.005), g], [0.04, g], [0.09, 0.0]]
            cut += 1
        dur = n["duration_seconds"]
        if k + 1 < len(tagged):
            nstart, nxt, _ = tagged[k + 1]
            gap = nstart - (start + dur)
            if abs(gap) < 0.03:
                want = (dur * tail_ratio * 1000.0 if tail_ratio else tail_ms)
                want = min(max(want, tail_min_ms), tail_max_ms) if tail_ratio else want
                ext = min(want / 1000.0, 0.5 * nxt["duration_seconds"])
                ncons = float(nxt.get("consonant_seconds") or 0.03)
                fade_from = max(0.5 * dur, (nstart - ncons) - start)
                if edge_fade_ms is not None:
                    fade_from = max(dur, dur + ext - edge_fade_ms / 1000.0)
                new_dur = dur + ext
                mcp.call("resize_note", note_id=n["id"], start_seconds=n["start_seconds"], duration_seconds=new_dur)
                resized.append((k, n, new_dur))
                env += [[fade_from, 0.0], [new_dur, fade_floor_db]]
                extended += 1
        envs.append((n, env))
    rebound = rebind(resized) if (rebind and resized) else None
    for n, env in envs:
        if env:
            env.sort(key=lambda p: p[0])
            if env[0][0] > 0:
                env.insert(0, [0.0, 0.0])
            mcp.call("set_note", note_id=n["id"], amplitude_envelope=env)
    return {"notes": len(tagged), "extended": extended, "head_cut": cut, "rebound": rebound}
