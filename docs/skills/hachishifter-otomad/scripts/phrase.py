"""Build a short, one-track native audition from annotated WAV cuts via HachiShifter MCP."""
import argparse
from copy import deepcopy
import uuid
import tempfile
from hjpx import Node, load_template
from timing import schedule, pitch
import json
from pathlib import Path
import numpy as np
import soundfile as sf
from hachi import Hachi, dump, summary, render, engines, native_engine


def cut(root, spec, path):
    name, anchor, end, label = spec
    src = (root/name).resolve(strict=True)
    if not src.is_relative_to(root) or src.suffix.lower() != ".wav":
        raise ValueError(f"Expected a WAV under the selected recordings folder: {name}")
    info = sf.info(src)
    sr = info.samplerate
    if not (0 <= anchor < end <= info.duration + 0.5/sr):
        raise ValueError(f"Bad range for {src.name}: {anchor}, {end}")
    x, _ = sf.read(src, start=round(anchor*sr), stop=round(end*sr), always_2d=True)
    x = x.mean(axis=1)
    if len(x) < sr*.035 or not np.isfinite(x).all() or x.std() < 1e-5:
        raise ValueError(f"Review cut {label}: too short, invalid or silent")
    a = round(.004*sr)
    b = round(min(.026*sr, .14*len(x)))
    x[:a] *= np.sin(np.linspace(0,np.pi/2,a))**2
    x[-b:] *= np.cos(np.linspace(0,np.pi/2,b))**2
    x *= min(.82/abs(x).max(), .193/x.std())
    sf.write(path, x, sr, subtype="PCM_24")
    return len(x)/sr


F0 = np.dtype([("sec","<f8"), ("midi","<f4"), ("smooth","<f4"), ("voiced","?")])
ROLES = ("consonant", "vowel", "ending")


def compose_clip(base, row):
    clip = deepcopy(base)
    ref = clip.one("NativeSourcePitchReference")
    data = ref.d["data"]
    if data[:1] != b"\x08" or len(data) != 5+F0.itemsize*int.from_bytes(data[1:5], "little"):
        raise ValueError("Unknown native pitch format")
    f = np.frombuffer(data, dtype=F0, offset=5)
    voiced = f[f["voiced"]]
    notes = [n for n in clip.all("Note") if not n.d.get("nativeUnpitched")]
    if not notes or not len(voiced) or not np.all(np.diff(f["sec"]) >= 0):
        raise ValueError(f"{row['key']}: no usable pitch reference, recheck this recording")
    if len(notes) > 1:
        print(f"{row['key']}: {len(notes)} voiced regions. Listen for a second attack.")
    n = notes[0]
    head, body, tail = row["dst"]
    source, target = row["source_knots"], row["target_knots"]
    if abs(clip.d.get("sourceOffsetSeconds", 0.)) > 1e-6 or abs(
            clip.d["sourceDurationSeconds"]-source[-1]) > .001:
        raise ValueError("Expected an untrimmed analysis clip")
    center = float(np.median(voiced["midi"]))
    midi = float(row["midi"])
    label = row["label"]
    clip.d.update(id="clip_"+uuid.uuid4().hex, startSeconds=row["start"],
                  durationSeconds=target[-1], sourceDurationSeconds=source[-1],
                  fadeInSeconds=min(.0035, head*.25), fadeOutSeconds=min(.026, tail*.51))
    clip.children = [ref]+[Node("SourceTimePoint", dict(targetSeconds=t, sourceSeconds=s))
                          for t, s in zip(target, source)]+[n]
    n.d.update(id="note_"+uuid.uuid4().hex, label=label, startSeconds=0., durationSeconds=target[-1],
               nativeRole="vowel", nativeProvenance="user", nativeConfidence=1.,
               nativeSourceStartSeconds=0., nativeSourceEndSeconds=source[-1],
               consonantSeconds=head, attackSpeed=1., vowelSplitsExplicit=True,
               nativeUnpitched=False, nativeIndependentPitch=False, sourcePitchMeasured=True,
               nativePitchHandlesPlaced=True, nativeSparsePitchControls=True, sourceMidiCenter=center,
               modulation=0., drift=0., midiNote=midi, connectedToPrevious=False, connectedToNext=False)
    n.children = []
    knots = pitch(row)
    seconds, pitches = zip(*knots)
    for tm in np.unique(np.r_[np.linspace(0, target[-1], int(np.ceil(target[-1]/.004))+1), target, seconds]):
        pos = np.interp(tm, target, source)
        flag = bool(f["voiced"][np.argmin(abs(f["sec"]-pos))])
        if pos < head-.004 and label not in ("呀","啊"):
            flag = False
        y = np.interp(pos, voiced["sec"], voiced["midi"]) - center
        sm = np.interp(pos, voiced["sec"], voiced["smooth"]) - center
        value = np.interp(tm, seconds, pitches)-midi
        n.children.append(Node("PitchPoint", dict(timeSeconds=float(tm), voiced=flag,
            relativeCents=100*y, withoutVibratoCents=100*sm,
            manualTargetCents=100*value, hasManualTarget=True)))
    for tm, val in knots:
        n.children.append(Node("PitchControlPoint", dict(timeSeconds=tm, targetMidi=val,
            shape="smooth", bezierX1=1/3, bezierX2=2/3, bezierY1=0., bezierY2=1.)))
    boundaries = [source[i] for i in (0,1,3,4)]
    for i, role in enumerate(ROLES):
        n.children.append(Node("NativeSegment", dict(id=n.d["id"]+"_"+str(i+1),
            role=role, alias=("头",label,"尾")[i], provenance="user", confidence=1.,
            sourceStartSeconds=boundaries[i], sourceEndSeconds=boundaries[i+1],
            alignmentSeconds=head, overlapSeconds=0., stretchable=(i==1), stretchWeight=1.)))
    return clip


def verify(snap, plan, rows, paths):
    track, = snap["tracks"]
    if (not track.get("compose") or track.get("accompaniment") or track.get("diffsinger")
            or track.get("voicebank_directory") or track["pitch_algorithm"] != plan.get("engine","mld5")
            or len(track["clips"]) != len(rows)
            or abs(snap["beat_origin_seconds"]-plan["offset_seconds"]) > 1e-6
            or abs(snap["bpm"]-plan["bpm"]) > 1e-6):
        raise RuntimeError("Unexpected voice track, tempo or beat origin after save")
    for row, c in zip(rows, sorted(track["clips"], key=lambda c:c["start_seconds"])):
        n, = c["notes"]
        seg = n["native_segments"]
        points = c["source_time_map"]
        view = np.array([[p["source_seconds"],p["target_seconds"]] for p in points])
        bounds = [row["source_knots"][i] for i in (0,1,3,4)]
        if (Path(c["source_file"]).resolve(strict=True) != paths[row["key"]]
                or abs(c["start_seconds"]-row["start"]) > 1e-6
                or abs(c["duration_seconds"]-row["duration"]) > 1e-6
                or len(points)!=5 or not np.allclose(view.T, [row["source_knots"],row["target_knots"]],
                                                    atol=1e-6, rtol=0)
                or abs(c["start_seconds"]+view[1,1]-row["at"]) > 1e-6
                or tuple(s["role"] for s in seg) != ROLES
                or [s["stretchable"] for s in seg] != [False, True, False]
                or any(abs(s["source_start_seconds"]-bounds[i]) > 1e-6
                       or abs(s["source_end_seconds"]-bounds[i+1]) > 1e-6
                       or abs(s["alignment_seconds"]-bounds[1]) > 1e-6 for i,s in enumerate(seg))
                or n["label"]!=row["label"] or abs(n["midi"]-row["midi"]) > .01
                or not n.get("pitch_control_points") and not any(
                    p.get("has_manual_target") for p in n.get("contour", []))):
            raise RuntimeError(f"Inspect the saved syllable at beat {row['beat']}")


def build(h, plan, root, dest):
    if str(h.server.get("version","")).split(".")[:2] != ["0","31"]:
        raise ValueError("The template writer targets 0.31. Use the local editor for this build.")
    engine = plan.get("engine","mld5")
    if not native_engine(engine) or engine not in engines(h.tools):
        raise ValueError(f"Expected an available native engine, got {engine}")
    paths, lengths = {}, {}
    for i, key in enumerate(dict.fromkeys(e[0] for e in plan["events"])):
        paths[key] = dest/"media"/f"unit-{i:03}.wav"
        lengths[key] = cut(root, plan["cuts"][key], paths[key])
    rows = schedule(plan, lengths)
    for row in rows:
        row["sample"] = paths[row["key"]].relative_to(dest).as_posix()
    (dest/"timing.json").write_text(dump(rows), encoding="utf-8")
    h.call("project_new")
    h.call("set_tempo", bpm=plan["bpm"], numerator=4, denominator=4)
    h.call("add_track", name="短句试唱", compose=True)
    tid = h.call("project_snapshot")["tracks"][-1]["id"]
    h.call("set_track", track_id=tid, pitch_algorithm=engine, volume=.72)
    cursor = 0.
    for key, path in paths.items():
        print(key, h.call("import_audio", path=str(path), track_id=tid, inference="cpu",
                          start_seconds=cursor), flush=True)
        cursor += lengths[key]+.5
    # Work exclusively on a temporary, newly analysed template. Do not touch user HJPX files.
    with tempfile.TemporaryDirectory(dir=dest) as tmp:
        temp = Path(tmp)
        h.save_check(temp/"analysis.hjpx")
        root_node = load_template(temp/"analysis.hjpx")
        track = root_node.one("Track")
        if track.d["trackType"]!="hachi" or track.d["id"]!=tid:
            raise ValueError("Not a native recording track")
        templates = {Path(c.d["sourceFile"]).resolve():c for c in track.all("Clip")}
        root_node.d.update(name="短句试唱", beatOriginSeconds=float(plan["offset_seconds"]))
        track.children = [x for x in track.children if x.name!="Clip"]+[
            compose_clip(templates[paths[row["key"]]], row) for row in rows]
        work = temp/"retimed.hjpx"
        work.write_bytes(root_node.encode())
        h.open(work)
        checked = temp/"checked.hjpx"
        verify(h.save_check(checked), plan, rows, paths)
        # A valid absolute name wins over the relative path in this editor.
        # Strip it only in the newly generated and round-trip checked template.
        portable = load_template(checked)
        for clip in portable.one("Track").all("Clip"):
            src = Path(clip.d["sourceFile"]).resolve(strict=True)
            if src not in paths.values() or src.parent != dest/"media":
                raise ValueError("Unexpected external file in generated track")
            clip.d.update(sourceFile="", sourceFileRelative=src.relative_to(dest).as_posix())
        out = dest/"phrase.hjpx"
        with out.open("xb") as f:
            f.write(portable.encode())
        snap = h.open(out)
        verify(snap, plan, rows, paths)
    print(dump(summary(snap)))
    return out


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("plan", type=Path)
    parser.add_argument("recordings", type=Path)
    parser.add_argument("new_folder", type=Path)
    parser.add_argument("--exe")
    args=parser.parse_args()
    data=json.loads(args.plan.read_text(encoding="utf-8-sig"))
    folder=args.new_folder.resolve()
    folder.mkdir(parents=True, exist_ok=False)
    (folder/"media").mkdir()
    with Hachi(args.exe) as h:
        out=build(h,data,args.recordings.resolve(strict=True),folder)
    print(dump(render(args.exe,out,folder/"phrase.wav")))
