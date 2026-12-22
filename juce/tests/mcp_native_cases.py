"""Regression checks that exercise the public stdio bridge in a disposable editor."""
import hashlib
import json
import pathlib
import shutil


def exercise_native(c, folder, fixture, tools, check):
    required = {
        "native_workflow_status", "native_materialize_reference", "native_tuning_inspect",
        "native_tuning_preview", "native_tuning_commit", "native_tuning_audition",
        "native_curve_preview", "native_glide_preview", "native_material_picker",
        "native_material_candidates", "native_material_action", "editor_review_material",
        "material_listen", "material_annotation_preview", "material_annotation_commit",
        "material_collection_list", "material_collection_save", "material_collection_place",
        "material_collection_audition",
    }
    names = [t["name"] for t in tools]
    check(required.issubset(names) and len(names) == len(set(names)), "19 Live MCP tools registered once")
    (folder / "schemas.json").write_text(json.dumps(tools, ensure_ascii=False, indent=2), encoding="utf8")
    test = folder / "native.hjpx"
    shutil.copy2(fixture, test)
    old = c.status()
    c.wait(c.edit("project_open", {"path": str(test), "discard_unsaved": True}))
    status = c.call("native_workflow_status")
    doc = status["document_id"]
    check(doc != old["document_id"] and status["tracks"][0]["role"] == "native_tuning", "native track and document identity")
    check(c.raw("editor_status", {"document_id": old["document_id"]})["isError"], "stale document guard")
    notes = c.call("editor_query", {"scope":"project"})["notes"]
    ids = [n["id"] for n in notes[:2]]
    c.edit("editor_select", {"note_ids":ids})
    state = c.call("native_tuning_inspect", {"samples":9})
    check(len(state["notes"]) == 2 and all(len(n["own_pitch_midi"]) == 9 for n in state["notes"]), "sampled pitch for selected notes")
    first = ids[0]
    def read_gain():
        return c.call("editor_selection")["notes"][0]["gain"]
    gain = read_gain()
    rev = c.status()["revision"]
    args = dict(document_id=doc, edits=[dict(note_id=first, gain=.55)])
    check(c.raw("native_tuning_preview", args)["isError"], "missing revision guard")
    bad = dict(args, expected_revision=rev, edits=[dict(note_id=first, gain=19)])
    check(c.raw("native_tuning_preview", bad)["isError"], "reject out of range gain")
    preview = c.edit("native_tuning_preview", args)
    check(c.status()["revision"] == rev and read_gain() == gain, "preview has no side effects")
    token = dict(document_id=doc, preview_id=preview["preview_id"])
    c.edit("editor_select", {"note_ids":ids[1:]})
    check(c.raw("native_tuning_commit", dict(token, expected_revision=rev))["isError"], "selection guard")
    c.edit("editor_select", {"note_ids":ids})
    token["preview_id"] = c.edit("native_tuning_preview", args)["preview_id"]
    result = c.wait(c.edit("native_tuning_audition",token), 170)
    paths = [pathlib.Path(result[key]) for key in ("before","proposed")]
    check(result["audio_changed"] and all(p.stat().st_size>4000 for p in paths)
          and len({hashlib.sha256(p.read_bytes()).hexdigest() for p in paths})==2, "isolated A/B audio changed")
    for key, path in zip(("before","proposed"), paths):
        shutil.copy2(path, folder / (key + ".wav"))
    check(c.status()["revision"] == rev and read_gain() == gain, "audition leaves original untouched")
    c.edit("native_tuning_commit", token)
    check(abs(read_gain()-.55)<1e-5 and c.status()["revision"]==rev+1, "gain writeback in one step")
    check(c.raw("native_tuning_commit", dict(token,expected_revision=rev+1))["isError"], "single use token")
    c.edit("undo")
    check(read_gain()==gain, "undo parameter change")
    length = notes[0]["duration_seconds"]
    curve = dict(note_id=first, pitch=[[0.,61.],[length*.5,65.],[length,61.]], amplitude_db=[[0.,-4.],[length,-2.]])
    offer = c.edit("native_curve_preview", dict(document_id=doc,edits=[curve]))
    c.edit("native_tuning_commit",dict(document_id=doc,preview_id=offer["preview_id"]))
    after = c.call("native_tuning_inspect")
    check(after["notes"][0]["own_pitch_midi"]!=state["notes"][0]["own_pitch_midi"], "curve change read back")
    c.edit("undo")
    check(c.call("native_tuning_inspect")["notes"][0]["own_pitch_midi"]==state["notes"][0]["own_pitch_midi"], "curve undo")
    c.wait(c.edit("add_track",{"name":"Native copy"}))
    lane = next(t["track_id"] for t in c.call("native_workflow_status")["tracks"] if t["name"]=="Native copy")
    target = dict(document_id=doc,track_id=lane,note_ids=ids)
    mapped = c.edit("native_materialize_reference",target)
    check(mapped["created"]==2 and set(mapped["note_ids"]).isdisjoint(ids), "reference copied with independent IDs")
    check(c.edit("native_materialize_reference",target)["created"]==0, "no duplicate targets")
    path = folder/"reopen.hjpx"
    c.wait(c.edit("project_save",{"path":str(path)}))
    c.wait(c.edit("project_open",{"path":str(path)}))
    target["document_id"]=c.status()["document_id"]
    again = c.edit("native_materialize_reference",target)
    check(again["created"]==0 and again["note_ids"]==mapped["note_ids"],"reference binding persisted")
