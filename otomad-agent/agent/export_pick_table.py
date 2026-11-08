"""导出逐字选字表：每个字实际用了哪条素材、在候选里排第几、前几名候选的打分细节。

    python export_pick_table.py runs/<run>/summary.json tasks_local/t10_wonder_multi.json out_dir [--top 8]

输出 out_dir/pick_table.csv（每字一行，选中的素材）和 pick_candidates.json（每字前 N 名候选全字段）。
"""
import argparse
import csv
import json
from pathlib import Path

import tools
from tools import Session


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("summary")
    ap.add_argument("task")
    ap.add_argument("out")
    ap.add_argument("--top", type=int, default=8)
    a = ap.parse_args()
    summ = json.loads(Path(a.summary).read_text(encoding="utf-8"))
    task = json.loads(Path(a.task).read_text(encoding="utf-8"))
    out = Path(a.out); out.mkdir(parents=True, exist_ok=True)
    tools.FIT.clear(); tools.FIT.update(summ.get("fit") or {})
    (out / "_session").mkdir(exist_ok=True)
    s = Session(task, out / "_session")
    picks = {int(k): v for k, v in summ["picks"].items()}
    rows, full = [], {}
    try:
        for n in s.notes:
            k = n["index"]
            if not n["char"]:
                continue
            r = s.search_materials(k, limit=500)
            cands = r.get("candidates", [])
            p = picks.get(k)
            rank, chosen = None, None
            if p:
                for i, c in enumerate(cands):
                    if s.cands[c["candidate_id"]]["region_id"] == p["region_id"]:
                        rank, chosen = i + 1, c
                        break
            meta = s.index.get(p["region_id"], {}) if p else {}
            best = cands[0] if cands else None
            rows.append({
                "note": k, "start_s": round(n["start"], 3), "lyric": n["char"], "romaji": n["pinyin"],
                "note_ms": round(n["duration"] * 1000), "target_midi": n["midi"],
                "picked": p["material"] if p else "", "picked_said": meta.get("asr_text") or "(单字素材)",
                "picked_folder": meta.get("folder", ""), "in_chain": bool(p) and chosen is None,
                "rank": rank, "n_candidates": len(cands),
                "score": chosen and chosen["score"], "shift_st": chosen and chosen["semitone_shift"],
                "stretch_x": chosen and chosen["stretch_x"], "cons_ms": chosen and chosen["consonant_ms"],
                "vowel_ms": chosen and chosen["vowel_ms"], "robust": chosen and chosen["robust"],
                "confidence": chosen and chosen["confidence"],
                "best_score": best and best["score"], "best_source": best and best["source"],
                "best_shift_st": best and best["semitone_shift"], "best_stretch_x": best and best["stretch_x"],
            })
            full[k] = {"lyric": n["char"], "picked_region": p and p["region_id"], "candidates": cands[:a.top]}
    finally:
        s.close()
    with open(out / "pick_table.csv", "w", newline="", encoding="utf-8-sig") as f:
        w = csv.DictWriter(f, fieldnames=list(rows[0])); w.writeheader(); w.writerows(rows)
    (out / "pick_candidates.json").write_text(json.dumps(full, ensure_ascii=False, indent=1, default=str), encoding="utf-8")
    print("rows", len(rows), "->", out)


if __name__ == "__main__":
    main()
