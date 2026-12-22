"""Run the timing test offline, or add a temporary project and real render with --render."""
import argparse
import contextlib
import io
import json
import shutil
import sys
import tempfile
from pathlib import Path

from hachi import Hachi, probe, dump, render, find_exe
from timing import schedule, pitch

ROOT = Path(__file__).resolve().parents[1]


def test_plan(plan):
    lengths = {k: spec[2]-spec[1] for k, spec in plan["cuts"].items()}
    rows = schedule(plan, lengths)
    for row in rows:
        for arr in [row["source_knots"], row["target_knots"], [t for t, _ in pitch(row)]]:
            if not all(a < b for a, b in zip(arr, arr[1:])):
                raise ValueError(f"Unordered time points in event {row['index']}")
        if (len(row["src"]) != 3 or len(row["dst"]) != 3 or len(row["target_knots"]) != 5
                or abs(row["start"]+row["target_knots"][1]-row["at"]) > 1e-7):
            raise ValueError(f"Bad timing in event {row['index']}")
    return len(rows)


def end_to_end(exe):
    try:
        import numpy as np
        import soundfile as sf
        from phrase import build
    except (ImportError, OSError) as err:
        raise RuntimeError("Use the editor's engines/python interpreter or install numpy and "
                           "soundfile in a separate environment. " + str(err)) from err
    with tempfile.TemporaryDirectory(prefix="hachi-skill-") as tmp:
        work = Path(tmp)
        out = work/"test A"
        (out/"media").mkdir(parents=True)
        sr = 48000
        t = np.arange(19200)/sr
        x = sum(np.sin(2*np.pi*220*i*t)/i for i in range(1, 7))
        x *= .30*np.minimum(1., t/.03)*np.minimum(1., (.4-t)/.06)
        sf.write(work/"tone.wav",x,sr,subtype="PCM_16")
        plan = dict(bpm=120,offset_seconds=.12,gap_ms=8,engine="mld5",
                    cuts={"A":["tone.wav",0.,.4,"啊"]},marks_ms={"A":[30,60]},
                    events=[["A",0,.7,60],["A",1,1.1,64]])
        test_plan(plan)
        with Hachi(exe) as h:
            info = probe(h)
            if info["missing_for_phrase"] or "mld5" not in info["native_engines"]:
                raise RuntimeError("Check this editor's native MCP tools and MLD5. " + dump(info))
            with contextlib.redirect_stdout(io.StringIO()):
                build(h,plan,work,out)
        moved = work/"复核 B"
        shutil.copytree(out, moved)
        with Hachi(exe) as h:
            snap = h.open(moved/"phrase.hjpx")
            clips = snap["tracks"][0]["clips"]
            if len(clips) != 2 or any(Path(c["source_file"]).resolve(strict=True).parent !=
                                      (moved/"media").resolve() for c in clips):
                raise RuntimeError("Relocated project did not resolve its own media")
        bounce = render(exe,moved/"phrase.hjpx",moved/"render.wav")
        data, rate = sf.read(moved/"render.wav",always_2d=True)
        levels = [float(np.max(np.abs(data[int(rate*s):int(rate*(s+.2))]))) for s in [.14,.64]]
        if not np.isfinite(data).all() or min(levels) < .001:
            raise RuntimeError("Invalid or silent output in a test note")
        return {"editor":str(exe), "server":info["server"], "engine":"mld5",
                "synthetic_notes":len(clips), "relocated_media":True,
                "seconds":bounce["seconds"], "sample_rate":rate, "peaks":levels}


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("--exe",help="Installed HachiShifter Next.exe")
    cli.add_argument("--render",action="store_true",help="Also check MCP, import, retiming, save, relocation and WAV")
    args = cli.parse_args()
    report = {"python":sys.version.split()[0]}
    try:
        demo = json.loads((ROOT/"references"/"phrase.json").read_text(encoding="utf-8-sig"))
        report["scheduled"] = test_plan(demo)
        if report["scheduled"] != 11:
            raise ValueError("Unexpected example. Edit a copy of references/phrase.json.")
        test_plan(dict(bpm=120,offset_seconds=.13,cuts={"A":["demo.wav",0,.215,"A"]},
                       marks_ms={"A":[15,120]},events=[["A",0,.36,76]]))
        report["timing_passed"] = True
        if args.render:
            report["render"] = end_to_end(find_exe(args.exe))
        else:
            report["render"] = "not requested"
    except Exception as err:
        print(dump({**report,"failed":str(err) or type(err).__name__}),file=sys.stderr)
        return 1
    print(dump(report))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
