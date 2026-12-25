"""Fast storage/UI regression with small tensors, no model weights loaded."""
import json
from pathlib import Path
import sys
import tempfile
from types import SimpleNamespace

root = Path(sys.argv[1]).resolve()
output = Path(sys.argv[2]).resolve()
output.mkdir(parents=True, exist_ok=True)
sys.path.insert(0, str(root))
import torch
import tkinter as tk
import voice_presets as vp
from studio import Studio
from studio_engine import DEFAULT, ACCEL
from voice_preset_install import upgrade

checks = {}
with tempfile.TemporaryDirectory(prefix="voice-presets-") as work:
    local = Path(work)
    source = local / "source/indextts"
    source.mkdir(parents=True)
    (source / "infer_v2_5.py").write_text("fixture")
    reference = local / "original.wav"
    reference.write_bytes(b"test reference bytes")
    opts = (DEFAULT["device"], *(DEFAULT[k] for k in ACCEL))
    model = SimpleNamespace(device="cpu", cache_spk_audio_prompt=str(reference), cache_emo_audio_prompt=str(reference))
    for i, key in enumerate((*vp.FIELDS, "cache_emo_cond")):
        setattr(model, key, torch.full((1, 3, 8), i + .5, dtype=torch.bfloat16))
    args = {"reference": str(reference), "voice_preset": ""}
    session = vp.VoiceSession(local)
    session.prepare(model, args, opts)
    session.succeeded(model, args, opts)
    ident = session.save(model, "声音 A")
    second = session.save(model, "声音 A")
    checks["duplicate_names_preserve_both"] = ident != second
    folder, meta = vp.read_preset(local, ident)
    args["voice_preset"] = ident
    vp.resolve_reference(local, args)
    target = SimpleNamespace(device="cpu")
    session.prepare(target, args, opts)
    checks["all_tensors_and_dtype_exact"] = all(torch.equal(getattr(model, k), getattr(target, k)) for k in (*vp.FIELDS, "cache_emo_cond"))
    try:
        session.prepare(target, args, ("CPU · FP32", *opts[1:]))
    except ValueError:
        checks["different_compute_mode_rejected"] = True
    reference.write_bytes(b"changed original")
    try:
        session.save(model, "stale")
    except ValueError:
        checks["changed_reference_not_saved"] = True
    reference.unlink()
    session.prepare(target, args, opts)
    checks["independent_of_original"] = target.cache_spk_audio_prompt == args["reference"]
    # A custom emotion is not the default emotion of the voice.
    custom = vp.VoiceSession(local)
    model.cache_emo_audio_prompt = "different emotion.wav"
    model._load_and_cut_audio = lambda *a, **k: (None, 16000)
    model.extract_features = lambda *a, **k: {"input_features": torch.ones((1, 3)), "attention_mask": torch.ones((1, 3))}
    model.get_emb = lambda *a: torch.full((1, 3, 8), 42.)
    custom.prepare(model, {"reference": args["reference"]}, opts)
    custom.succeeded(model, {"reference": args["reference"]}, opts)
    custom_id = custom.save(model, "独立情绪")
    custom_args = {"voice_preset": custom_id}
    vp.resolve_reference(local, custom_args)
    custom.prepare(target, custom_args, opts)
    checks["external_emotion_not_saved_as_voice"] = bool((target.cache_emo_cond == 42).all())
    win = tk.Tk()
    win.withdraw()
    app = Studio(win)
    app.voices.root = local
    app.voices.refresh()
    checks["all_saved_voices_listed"] = len(app.voices.entries) == 4
    checks["ui_no_model_on_open"] = app.proc is None
    pos = next(i for i, (_, k) in enumerate(app.voices.entries) if k == ident)
    app.voices.choice.current(pos)
    app.voices.choose()
    checks["ui_load_sets_owned_reference"] = app.vars["voice_preset"].get() == ident and app.vars["reference"].get() == args["reference"]
    checks["selection_persisted"] = json.loads((local / "studio-settings.json").read_text(encoding="utf-8"))["voice_preset"] == ident
    import studio_engine
    studio_engine.ROOT = local
    cfg = app.snapshot()
    checks["generation_receives_preset"] = cfg["voice_preset"] == ident
    app.vars["reference"].set("another.wav")
    checks["changing_reference_clears_preset"] = app.vars["voice_preset"].get() == "" and app.voices.choice.current() == 0
    checks["save_disabled_without_success"] = app.voices.save_button.instate(["disabled"])
    app.close()
    tensors = folder / "features.safetensors"
    tensors.write_bytes(b"corrupt")
    try:
        session.prepare(target, args, opts)
    except ValueError:
        checks["corrupt_features_rejected"] = True
    studio = (root / "studio.py").read_text(encoding="utf-8")
    engine = (root / "studio_engine.py").read_text(encoding="utf-8")
    checks["installer_idempotent"] = upgrade(studio, engine) == (studio, engine)
(output / "ui-report.json").write_text(json.dumps(checks, ensure_ascii=False, indent=2), encoding="utf-8")
print(json.dumps(checks, indent=2))
assert len(checks) == 15 and all(checks.values())
