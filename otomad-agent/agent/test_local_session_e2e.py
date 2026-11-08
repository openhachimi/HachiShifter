"""Local MCP/Session regression; no model API is used."""
from __future__ import annotations

import json
import os
import sys
import time
from pathlib import Path

import numpy as np
import soundfile as sf

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
import tools as agent_tools
from tools import Session, TOOL_SPECS


ALLOWED_TOOLS = {spec["name"] for spec in TOOL_SPECS}


def call_tool(session: Session, name: str, **arguments):
    if name not in ALLOWED_TOOLS:
        raise AssertionError(f"Runner would reject unregistered tool: {name}")
    return getattr(session, name)(**arguments)


class NoNetworkASR:
    def generate(self, **_arguments):
        return [{"text": ""}]


def notes_in(snapshot: dict):
    out = []
    for track in snapshot["tracks"]:
        for clip in track["clips"]:
            for note in clip["notes"]:
                out.append((track, clip, note))
    return out


def stable_snapshot(snapshot: dict):
    tracks = []
    for track in snapshot["tracks"]:
        clips = []
        for clip in track["clips"]:
            notes = sorted(clip["notes"], key=lambda n: (n["start_seconds"], n["id"]))
            clips.append((round(clip.get("start_seconds", 0.0), 6), tuple(
                (n["id"], n.get("label"), round(n["start_seconds"], 6),
                 round(n["duration_seconds"], 6), n.get("midi"),
                 round(n.get("drift", 0.0), 6), round(n.get("modulation", 0.0), 6),
                 bool(n.get("connected_next"))) for n in notes)))
        tracks.append((track["id"], track.get("pitch_algorithm"), tuple(clips)))
    return tuple(tracks)


def main() -> None:
    run_dir = HERE / "runs" / f"local_e2e_{time.strftime('%Y%m%d_%H%M%S')}"
    run_dir.mkdir(parents=True, exist_ok=False)
    os.environ.setdefault("NUMBA_CACHE_DIR", str(run_dir / "numba_cache"))
    os.environ["HACHI_MLD5_DUMP"] = str(run_dir / "mld5_dump")
    print(f"run_dir={run_dir}", flush=True)

    source_task = json.loads((HERE / "tasks" / "t01_dajiahao.json").read_text(encoding="utf-8"))
    task = dict(source_task)
    task["id"] = "local_e2e"
    task["title"] = "local MLD5 session regression"
    task["melody"] = source_task["melody"][:4]
    task["melody"][0] = dict(task["melody"][0], beats=0.98)
    task["roots"] = [source_task["roots"][0]]
    glyphs = ["\u5927", "\u5bb6", "\u597d", "\u6211"]

    curves = {}
    for i, note in enumerate(task["melody"]):
        duration = note["beats"] * 60.0 / task["bpm"]
        if i == 0:
            curves[str(i)] = [[0.0, note["midi"]], [duration * 0.38, note["midi"]],
                              [duration * 0.42, note["midi"] + 12], [duration, note["midi"] + 12]]
        else:
            curves[str(i)] = [[0.0, note["midi"]], [duration, note["midi"]]]
    curve_path = run_dir / "pitch_curves.json"
    curve_path.write_text(json.dumps(curves), encoding="utf-8")
    task["pitch_curves"] = {"reference": str(curve_path)}
    task["pitch_curves_absolute"] = ["reference"]

    agent_tools.asr_model = lambda: NoNetworkASR()
    print("starting Session", flush=True)
    session = Session(task, run_dir)
    try:
        print("Session ready", flush=True)
        original_call = session.mcp.call
        material_rebind_calls = []

        def traced_call(tool_name, **arguments):
            if tool_name == "replace_note_material":
                material_rebind_calls.append(arguments.get("choices", []))
            return original_call(tool_name, **arguments)

        session.mcp.call = traced_call
        view = call_tool(session, "get_task")
        assert view["note_count"] == 4
        lyrics = call_tool(session, "assign_lyrics", assignments=[{"note": i, "char": ch}
                                                                    for i, ch in enumerate(glyphs)])
        assert lyrics.get("ok") and not lyrics["notes_without_lyric"]
        print("lyrics assigned", flush=True)

        found = call_tool(session, "search_materials_batch", first_note=0, last_note=3, top=1)
        print("materials searched", flush=True)
        choices = []
        for row in found["notes"]:
            top = row.get("top") or []
            if not top:
                raise AssertionError(f"No material candidate for note {row['note']}: {row}")
            choices.append({"note": row["note"], "candidate_id": top[0]["candidate_id"]})
        applied = call_tool(session, "apply_materials", choices=choices)
        assert applied.get("ok") and applied["applied"] == 4, applied
        print("materials applied", flush=True)
        expected_region_by_note = {n["index"]: n["pick"]["region_id"] for n in session.notes}
        assert "error" in call_tool(session, "apply_melodyne_pitch", source="reference", allow_split=True)
        assert "error" in call_tool(session, "disconnect_all")

        fitted = call_tool(session, "apply_melodyne_pitch", source="reference", allow_split=False)
        assert fitted.get("ok") and fitted["splits"] == 0, fitted

        legato = call_tool(session, "finalize_legato", tail_ratio=0.15)
        assert legato.get("ok") and legato.get("extended", 0) >= 1, legato
        print(f"legato finalized: {legato}", flush=True)
        after_legato = session.mcp.call_json("project_snapshot")
        assert len(after_legato["tracks"]) == 1
        assert after_legato["tracks"][0].get("native_audio_overlap") is True
        assert len(notes_in(after_legato)) == 4
        assert "error" in call_tool(session, "disconnect_all")

        fitted = call_tool(session, "apply_melodyne_pitch", source="reference", allow_split=True, max_splits=1)
        assert fitted.get("ok") and fitted["splits"] >= 1, fitted
        after_fit = session.mcp.call_json("project_snapshot")
        assert len(notes_in(after_fit)) == 5, f"Expected one split, got {len(notes_in(after_fit))} notes"

        disconnected = call_tool(session, "disconnect_all")
        assert disconnected.get("ok") and disconnected["notes_disconnected"] >= 5, disconnected
        print("audio disconnected after pitch split", flush=True)
        after_disconnect = session.mcp.call_json("project_snapshot")
        assert len(after_disconnect["tracks"]) == 1 and len(notes_in(after_disconnect)) == 5
        assert "short_fragments" in disconnected
        test_note = next(n for _, _, n in notes_in(after_disconnect) if n.get("label", "").upper() != "R")
        test_duration = float(test_note["duration_seconds"])
        envelope = call_tool(session, "set_fragment_amplitude_envelope", note_id=test_note["id"],
                             points=[[0.0, -3.0]])
        assert envelope.get("ok") and envelope["points"][-1] == [test_duration, 0.0], envelope
        assert sum(n[2]["duration_seconds"] > 0.5 for n in notes_in(after_legato)) >= 1
        assert len(material_rebind_calls) == 2, f"Expected initial binding plus legato rebind, got {len(material_rebind_calls)} calls"
        final_note_starts = {note["id"]: float(clip.get("start_seconds", 0.0)) + note["start_seconds"]
                             for track in after_legato["tracks"] for clip in track["clips"] for note in clip["notes"]}
        rebind_checks = []
        for choice in material_rebind_calls[-1]:
            start = final_note_starts[choice["note_id"]]
            owners = [base for base in session.notes
                      if base["start"] - 0.01 <= start < base["start"] + base["duration"] - 0.005]
            if not owners:
                owners = [min(session.notes, key=lambda base: abs(base["start"] - start))]
            expected_region = owners[0]["pick"]["region_id"]
            assert choice["region_id"] == expected_region, (choice, start, expected_region)
            rebind_checks.append({"start": round(start, 4), "region_id": choice["region_id"]})

        project = run_dir / "post_legato.hjpx"
        saved, detail = session.mcp.call("project_save", path=str(project))
        assert saved and project.is_file(), detail
        blob = project.read_bytes()
        region_counts = {region: blob.count(region.encode("ascii")) for region in expected_region_by_note.values()}
        print(json.dumps({"stage": "material_bindings_after_legato", "expected_region_by_note": expected_region_by_note,
                          "serialized_region_counts": region_counts}, ensure_ascii=False))

        checked = call_tool(session, "render_and_check")
        print(f"render checked: score={checked.get('score')}", flush=True)
        assert "error" not in checked, checked
        dump_dir = run_dir / "mld5_dump"
        request_files = sorted(dump_dir.glob("*_req.json"))
        assert request_files, f"No MLD5 request dumps found in {dump_dir}"
        request_rows = [json.loads(path.read_text(encoding="utf-8")) for path in request_files]
        unique_requests = {row["request_sha256"]: row for row in request_rows}
        request_summary = []
        for row in unique_requests.values():
            input_duration = row["input_samples"] / row["sample_rate"]
            mapped = [point[1] for point in row["time_map"]]
            mapped_duration = max(mapped) - min(mapped)
            assert abs(mapped_duration - input_duration) <= 2.0 / row["sample_rate"]
            request_summary.append({"sha": row["request_sha256"][:12], "pcm": row["source_pcm_sha256"][:12],
                                    "input_duration": round(input_duration, 6),
                                    "mapped_duration": round(mapped_duration, 6),
                                    "target_samples": row["target_samples"]})
        parent_row = session.index[expected_region_by_note[0]]
        parent_start = float(parent_row["start"])
        parent_end = float(parent_row["end"])
        parent_duration = float(parent_row["end"]) - float(parent_row["start"])
        expected_source_file = Path(session.notes[0]["pick"]["audio_path"]).resolve()
        tolerance = 2.0 / sf.info(expected_source_file).samplerate
        parent_requests = [row for row in unique_requests.values()
                           if Path(row["source_file"]).resolve() == expected_source_file
                           and abs(float(row["source_offset_seconds"]) - parent_start) <= tolerance
                           and abs(float(row["source_offset_seconds"]) + float(row["source_duration_seconds"])
                                   - parent_end) <= tolerance]
        assert len(parent_requests) == 1, (parent_duration, request_summary)
        row = parent_requests[0]
        assert abs(float(row["source_duration_seconds"]) - parent_duration) <= tolerance
        stem = next(path.name.removesuffix("_req.json") for path in request_files
                    if json.loads(path.read_text(encoding="utf-8")).get("request_sha256") == row["request_sha256"])
        input_pcm, input_rate = sf.read(dump_dir / f"{stem}_in.wav", dtype="float32", always_2d=True)
        assert input_rate == row["sample_rate"]
        assert abs(parent_duration - row["input_samples"] / input_rate) <= tolerance
        source_rate = sf.info(expected_source_file).samplerate
        assert source_rate == input_rate
        source_start_sample = round(parent_start * source_rate)
        source_pcm, _ = sf.read(expected_source_file, start=source_start_sample,
                                frames=row["input_samples"], dtype="float32", always_2d=True)
        assert source_pcm.shape[0] == input_pcm.shape[0] and source_pcm.shape[1] >= input_pcm.shape[1]
        np.testing.assert_allclose(input_pcm, source_pcm[:, :input_pcm.shape[1]], rtol=0, atol=1e-5)
        source_checks = [{"start": round(parent_start, 6), "end": round(parent_end, 6),
                          "input_samples": int(row["input_samples"]),
                          "pcm_sha256": row["source_pcm_sha256"][:12]}]
        split_source_checks = {"region_id": expected_region_by_note[0],
                               "same_take_touching_pieces_merged": True,
                               "source_file": str(expected_source_file),
                               "ranges": source_checks, "parent_start": round(parent_start, 6),
                               "parent_end": round(parent_end, 6)}
        print(json.dumps({"stage": "mld5_request_ranges", "unique_requests": request_summary}, ensure_ascii=False))
        expected_state = stable_snapshot(session.mcp.call_json("project_snapshot"))
        # Exercise finish's real project-open recovery branch using the saved best snapshot.
        session.last_check["score"] = session.best["score"] - 1
        finished = call_tool(session, "finish", summary="local integration regression")
        assert finished.get("ok") and finished.get("saved") and finished.get("restored_best"), finished

        result_path = run_dir / "result.hjpx"
        assert result_path.is_file()
        ok, detail = session.mcp.call("project_open", path=str(result_path), discard_unsaved=True)
        assert ok, detail
        reopened = session.mcp.call_json("project_snapshot")
        assert stable_snapshot(reopened) == expected_state, "Saved/reopened project lost note, pitch, connection, or track state"
        assert len(notes_in(reopened)) == 5 and len(reopened["tracks"]) == 1
        roundtrip_path = run_dir / "roundtrip.hjpx"
        saved, detail = session.mcp.call("project_save", path=str(roundtrip_path))
        assert saved, detail
        assert result_path.read_bytes() == roundtrip_path.read_bytes(), "Serialized project changed after open/save round trip"
        print(json.dumps({"stage": "complete", "run_dir": str(run_dir), "splits": fitted["splits"],
                          "disconnected": disconnected["notes_disconnected"], "legato": legato,
                          "rebind_checks": rebind_checks,
                          "split_source_checks": split_source_checks,
                          "score": checked.get("score"), "restored_best": finished["restored_best"],
                          "reopened_tracks": len(reopened["tracks"]), "reopened_notes": len(notes_in(reopened))},
                         ensure_ascii=False, indent=2))
    finally:
        session.close()


if __name__ == "__main__":
    main()
