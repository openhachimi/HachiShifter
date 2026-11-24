"""Install the voice preset hooks into the existing single worker/UI paths."""
from datetime import datetime
from pathlib import Path
import shutil


def upgrade(studio, engine):
    def replace(text, before, after):
        if before not in text:
            raise ValueError("Unsupported voice preset workbench revision: " + before[:80])
        return text.replace(before, after, 1)

    if "# Local voice presets v1" not in engine:
        engine = replace(engine, 'DEFAULT.update(text=', '# Local voice presets v1\nDEFAULT["voice_preset"] = ""\nDEFAULT.update(text=')
        engine = replace(engine, '    args = {**DEFAULT, **raw}', '    args = {**DEFAULT, **raw}\n    from voice_presets import resolve_reference\n    resolve_reference(ROOT, args)')
        engine = replace(engine, '    model=loaded=None', '    model=loaded=None\n    from voice_presets import VoiceSession\n    voices=VoiceSession(ROOT)')
        engine = replace(engine, '            args=validate(raw)', '''            if "_save_voice" in raw:
                if model is None or voices.last is None or voices.last["options"] != loaded:
                    raise ValueError("请先使用当前计算模式完成一次合成，再保存音色。")
                events.put(("voice_saved", voices.save(model, raw["_save_voice"])))
                continue
            args=validate(raw)''')
        engine = replace(engine, '            model._studio_ref_stamp=stamp', '            model._studio_ref_stamp=stamp\n            voices.prepare(model,args,options)')
        engine = replace(engine, '            tmp.replace(out)', '            tmp.replace(out)\n            voices.succeeded(model,args,options)\n            events.put(("voice_ready",args["reference"]))')
    if "# Local voice presets v1" not in studio:
        studio = replace(studio, '        tabs=ttk.Notebook(body)', '        # Local voice presets v1\n        from voice_presets import VoicePresetPanel\n        self.voices=VoicePresetPanel(self,body)\n        tabs=ttk.Notebook(body)')
        studio = replace(studio, '        if self.candidates:self.candidates.gen.state(["disabled" if busy else "!disabled"])', '        if self.candidates:self.candidates.gen.state(["disabled" if busy else "!disabled"])\n        self.voices.update_state()')
        studio = replace(studio, '                    if ev[0]=="progress":', '                    if ev[0] in ("voice_ready","voice_saved"):\n                        self.voices.event(ev)\n                    elif ev[0]=="progress":')
        studio = replace(studio, '            self.requests.close();self.events.close();self.proc=None', '            self.requests.close();self.events.close();self.proc=None\n        self.voices.update_state()')
        studio = replace(studio, '        self.update_states()\n    def snapshot(self):', '        self.update_states()\n        self.voices.refresh()\n    def snapshot(self):')
    return studio, engine


def install(root):
    root = Path(root)
    paths = [root / "studio.py", root / "studio_engine.py"]
    original = [p.read_text(encoding="utf-8") for p in paths]
    updated = upgrade(*original)
    for p, text in zip(paths, updated):
        compile(text, str(p), "exec")
    backup = root / "plugin-backups" / (datetime.now().strftime("%Y%m%d-%H%M%S") + "-voices")
    for p, old, new in zip(paths, original, updated):
        if old != new:
            backup.mkdir(parents=True, exist_ok=True)
            shutil.copy2(p, backup / p.name)
            p.write_text(new, encoding="utf-8")
    helper = Path(__file__).with_name("voice_presets.py")
    dst = root / helper.name
    if dst.exists() and dst.read_bytes() != helper.read_bytes():
        backup.mkdir(parents=True, exist_ok=True)
        shutil.copy2(dst, backup / dst.name)
    shutil.copy2(helper, dst)
