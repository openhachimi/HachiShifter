"""Opt-in real GPU regression: python test-voice-presets.py WORKBENCH OUTPUT.

Two fresh workers, same text/seed, baseline vs saved features. Only test-owned
reference/result files and preset are removed; no running application is touched.
"""
import argparse
import json
import multiprocessing as mp
from pathlib import Path
import queue
import shutil
import sys
import time


def audited_worker(root, requests, events):
    sys.path.insert(0, str(root))
    from studio_engine import configure, worker
    configure()
    from indextts.infer_v2_5 import IndexTTS2
    original = IndexTTS2._load_and_cut_audio
    def read(self, *args, **kwargs):
        events.put(("analysis_read", str(args[0])))
        return original(self, *args, **kwargs)
    IndexTTS2._load_and_cut_audio = read
    worker(requests, events)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("root", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    root, output = args.root.resolve(), args.output.resolve()
    output.mkdir(parents=True, exist_ok=True)
    sys.path.insert(0, str(root))
    from studio_engine import DEFAULT
    from voice_presets import read_preset, export_preset, import_preset
    import numpy as np
    import soundfile as sf
    ref = output / "reference.wav"
    shutil.copyfile(root / "reference.wav", ref)
    cfg = {**DEFAULT, "reference": str(ref), "text": "我看见一道光。", "seed": 1234}
    ctx = mp.get_context("spawn")
    proc = None
    preset = None
    report = {"events": [], "checks": {}}

    def start():
        req, ev = ctx.Queue(), ctx.Queue()
        proc = ctx.Process(target=audited_worker, args=(root, req, ev))
        proc.start()
        return proc, req, ev

    def wait_for(kind):
        deadline = time.monotonic() + 600
        while time.monotonic() < deadline:
            try:
                event = events.get(timeout=1)
            except queue.Empty:
                if not proc.is_alive():
                    raise RuntimeError("Worker exited unexpectedly")
                continue
            report["events"].append(event)
            print(event, flush=True)
            if event[0] == "error":
                raise RuntimeError(event[1])
            if event[0] == kind:
                return event
        raise TimeoutError(kind)

    def stop():
        requests.put(None)
        proc.join(20)
        if proc.is_alive():
            proc.terminate()
            proc.join(5)
        requests.close()
        events.close()

    try:
        proc, requests, events = start()
        requests.put(cfg)
        original = Path(wait_for("done")[1])
        shutil.copyfile(original, output / "baseline.wav")
        requests.put({"_save_voice": "音色预设自动回归"})
        preset = wait_for("voice_saved")[1]
        folder, meta = read_preset(root, preset)
        report["preset_bytes"] = sum(p.stat().st_size for p in folder.iterdir())
        report["checks"]["reference_copied"] = (folder / meta["reference"]).read_bytes() == ref.read_bytes()
        stop()
        export_preset(root, preset, output / "voice.voice.zip")
        imported = import_preset(root, output / "voice.voice.zip")
        shutil.rmtree(root / "voice-presets" / preset)
        preset = imported
        report["checks"]["export_import_completed"] = True
        ref.unlink()
        report["checks"]["original_removed"] = not ref.exists()
        before = len([ev for ev in report["events"] if ev[0] == "analysis_read"])
        proc, requests, events = start()
        requests.put({**cfg, "voice_preset": preset})
        restored = Path(wait_for("done")[1])
        shutil.copyfile(restored, output / "restored.wav")
        after = len([ev for ev in report["events"] if ev[0] == "analysis_read"])
        report["checks"]["fresh_worker_no_reference_analysis"] = before > 0 and after == before
        a, sr = sf.read(output / "baseline.wav")
        b, sr2 = sf.read(output / "restored.wav")
        report["checks"]["audio_bit_exact"] = sr == sr2 and np.array_equal(a, b)
        report["max_abs_error"] = float(np.max(np.abs(a-b))) if a.shape == b.shape else None
        report["checks"]["audio_audible"] = bool(np.max(np.abs(b)) > .01)
        stop()
        proc = None
        # Test results live in OUTPUT; don't add regression entries to the user's history.
        for p in (original, restored):
            p.unlink(missing_ok=True)
            p.with_suffix(".json").unlink(missing_ok=True)
    finally:
        if proc is not None and proc.is_alive():
            proc.terminate()
            proc.join(5)
        if preset:
            shutil.rmtree(root / "voice-presets" / preset)
        (output / "report.json").write_text(json.dumps(report, ensure_ascii=False, indent=2), encoding="utf-8")
    assert all(report["checks"].values()), report


if __name__ == "__main__":
    mp.freeze_support()
    main()
