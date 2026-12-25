"""Preset management/portable identity regression, with tiny model fixtures."""
import json
import os
from pathlib import Path
import shutil
import sys
import tempfile
import time
import zipfile

sys.path.insert(0, sys.argv[1])
import torch
import tkinter as tk
from tkinter import messagebox, simpledialog, filedialog
import voice_presets as vp
from studio import Studio
from studio_engine import DEFAULT, ACCEL
from types import SimpleNamespace

out = Path(sys.argv[2]); out.mkdir(parents=True, exist_ok=True)
checks = {}
with tempfile.TemporaryDirectory(prefix="voice-transfer-") as tmp:
    base = Path(tmp)
    a, b = base / "computer-a", base / "computer-b"
    for root in (a, b):
        (root / "source/indextts").mkdir(parents=True)
        (root / "source/indextts/infer_v2_5.py").write_text("same inference code")
        (root / "source/checkpoints").mkdir()
        (root / "source/checkpoints/model.pth").write_bytes(b"identical model content")
    os.utime(b / "source/checkpoints/model.pth", (1000000, 1000000))
    opts = (DEFAULT["device"], *(DEFAULT[k] for k in ACCEL))
    checks["portable_identity_ignores_location_and_timestamps"] = vp.portable_signature(a, opts) == vp.portable_signature(b, opts)
    ref = base / "source.wav"; ref.write_bytes(b"fixture audio bytes")
    model = SimpleNamespace(device="cpu", cache_emo_audio_prompt=str(ref))
    for key in (*vp.FIELDS, "cache_emo_cond"):
        setattr(model, key, torch.ones((1, 2, 3)))
    session = vp.VoiceSession(a)
    args = {"reference": str(ref)}
    session.prepare(model, args, opts); session.succeeded(model, args, opts)
    ident = session.save(model, "声音 A")
    folder, meta = vp.read_preset(a, ident)
    feature_bytes = (folder / "features.safetensors").read_bytes()
    vp.rename_preset(a, ident, "声音甲")
    checks["rename_keeps_id_and_features"] = vp.read_preset(a, ident)[1]["name"] == "声音甲" and (folder / "features.safetensors").read_bytes() == feature_bytes
    # Existing 296 presets gain portable metadata through export on the originating machine.
    meta = vp.read_preset(a, ident)[1]; meta.pop("portable_signature"); vp.write_meta(folder, meta)
    package = base / "voice.zip"
    vp.export_preset(a, ident, package)
    checks["legacy_export_upgrades_identity"] = "portable_signature" in vp.read_preset(a, ident)[1]
    with zipfile.ZipFile(package) as z:
        exported = json.loads(z.read("preset.json"))
        payload = {name: z.read(name) for name in z.namelist()}
    checks["package_no_original_path_or_weights"] = "original_reference" not in exported and "signature" not in exported and len(payload) == 3
    imported = vp.import_preset(b, package)
    repeated = vp.import_preset(b, package)
    dest, imported_meta = vp.read_preset(b, imported)
    checks["repeat_import_never_overwrites"] = imported != repeated and vp.read_preset(b, repeated)[1]["name"] == imported_meta["name"]
    checks["payload_bit_exact"] = (dest / "features.safetensors").read_bytes() == feature_bytes and (dest / exported["reference"]).read_bytes() == ref.read_bytes()
    restored = {"voice_preset": imported}; vp.resolve_reference(b, restored)
    target = SimpleNamespace(device="cpu")
    vp.VoiceSession(b).prepare(target, restored, opts)
    checks["other_computer_restores_features"] = torch.equal(target.cache_spk_cond, model.cache_spk_cond)
    (b / "source/checkpoints/model.pth").write_bytes(b"different model content")
    try:
        vp.VoiceSession(b).prepare(target, restored, opts)
    except ValueError:
        checks["changed_model_rejected"] = True
    def bad_package(name, data):
        p = base / (name + ".zip")
        with zipfile.ZipFile(p, "w") as z:
            for path, content in data.items():
                z.writestr(path, content)
        count = len(list((b / "voice-presets").iterdir()))
        try:
            vp.import_preset(b, p)
        except Exception:
            checks[name] = count == len(list((b / "voice-presets").iterdir()))
    bad_package("corrupt_features_rejected_without_partial", {**payload, "features.safetensors": b"broken"})
    bad_package("traversal_rejected_without_partial", {"preset.json": payload["preset.json"], "../escape": b"bad", "features.safetensors": payload["features.safetensors"]})
    win = tk.Tk(); win.withdraw(); app = Studio(win)
    panel = app.voices; panel.root = b; panel.refresh()
    app.vars["voice_preset"].set(imported); panel.refresh(); panel.choose()
    simpledialog.askstring = lambda *a, **k: "重命名后的音色"
    panel.rename()
    checks["rename_ui_refreshes_selection"] = app.vars["voice_preset"].get() == imported and "重命名后的音色" in panel.choice.get()
    messagebox.askyesno = lambda *a, **k: False
    panel.delete()
    checks["delete_cancel_preserves_preset"] = dest.exists()
    messagebox.askyesno = lambda *a, **k: True
    panel.delete()
    checks["delete_clears_selection_and_owned_files"] = not dest.exists() and not app.vars["voice_preset"].get() and not app.vars["reference"].get()
    checks["delete_preserves_original_and_other_voices"] = ref.exists() and (b / "voice-presets" / repeated).is_dir() and folder.is_dir()
    checks["delete_persisted"] = json.loads((b / "studio-settings.json").read_text(encoding="utf-8"))["voice_preset"] == ""
    checks["management_menu_selection_state"] = panel.menu.entrycget(0,"state") == "disabled" and panel.menu.entrycget(3,"state") == "normal"
    filedialog.askopenfilename = lambda **k: ""
    panel.import_voice()
    checks["cancel_import_no_job"] = not panel.managing and not app.busy
    errors = []
    messagebox.showerror = lambda *a, **k: errors.append(a)
    filedialog.askopenfilename = lambda **k: str(package)
    panel.import_voice()
    checks["import_disables_conflicting_actions"] = app.busy and panel.managing and app.gen.instate(["disabled"]) and app.cancel_btn.instate(["disabled"])
    def finish_ui_job():
        deadline = time.monotonic() + 20
        while panel.managing and time.monotonic() < deadline:
            win.update(); time.sleep(.01)
        assert not panel.managing and not errors, errors
    finish_ui_job()
    checks["import_ui_selects_new_voice"] = bool(app.vars["voice_preset"].get()) and app.vars["voice_preset"].get() != repeated
    export_ui = base / "ui-export.zip"
    filedialog.asksaveasfilename = lambda **k: str(export_ui)
    panel.export(); finish_ui_job()
    checks["export_ui_writes_complete_package"] = zipfile.is_zipfile(export_ui)
    checks["management_never_loads_model"] = app.proc is None and not app.busy
    app.close()
    # Deletion path must not be redirected outside the validated preset directory.
    try:
        vp.delete_preset(b, "../computer-a")
    except ValueError:
        checks["delete_rejects_foreign_paths"] = folder.exists()
(out / "transfer-report.json").write_text(json.dumps(checks, ensure_ascii=False, indent=2), encoding="utf-8")
print(json.dumps(checks, indent=2))
assert len(checks) == 22 and all(checks.values())
