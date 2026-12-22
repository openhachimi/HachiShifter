"""Install the bridge into the existing IndexTTS 2.5 workbench, without models.
Run with the workbench closed. Keeps timestamped backups before changing UI.
"""
import argparse
from datetime import datetime
import json
from pathlib import Path
import shutil

DISPLAY_NAME = "无中生有"


def replace_once(text, before, after):
    if before not in text:
        raise ValueError("Unsupported workbench revision, missing: " + before[:80])
    return text.replace(before, after, 1)


def upgrade_sentence_planner(text):
    if "from candidate_sentences import prepare_contexts" in text:
        return text
    text = replace_once(text, "def plan(cfg,pinyin,singles,contexts,head,tail,hz):",
                        "def plan(cfg,pinyin,singles,contexts,head,tail,hz,choose_sentences=None):")
    text = replace_once(text, "    name=time.strftime", '''    from candidate_sentences import prepare_contexts
    sentences = prepare_contexts(pinyin, char, reading, contexts, make_sentence, choose_sentences)
    if sentences is None:
        return []
    name=time.strftime''')
    text = replace_once(text,
        '        text,pos=(char+"。",0) if direct else make_sentence(char,i-singles)',
        '''        if direct:
            text, pos, spoken = char + "。", 0, reading
        else:
            text, pos, spoken = sentences[i-singles]
        target = text[pos]''')
    text = replace_once(text, 'f"<{char}|{reading.upper()}>"', 'f"<{target}|{spoken.upper()}>"')
    return replace_once(text, "input_pinyin=pinyin,reading=reading,char=char,",
                        "input_pinyin=pinyin,reading=spoken,char=target,")


def upgrade_sentence_panel(text):
    if "from candidate_sentences import edit_contexts" in text:
        return text
    return replace_once(text,
        '            jobs=plan(cfg,*(self.v[k].get() for k in ("pinyin","singles","contexts","head","tail","hz")))',
        '''            from candidate_sentences import edit_contexts
            jobs = plan(cfg, *(self.v[k].get() for k in ("pinyin","singles","contexts","head","tail","hz")),
                        choose_sentences=lambda defaults: edit_contexts(self.win, self.v["pinyin"].get(), defaults))
            if not jobs:
                return''')


def install(root):
    root = Path(root).resolve()
    studio = (root / "studio.py").read_text(encoding="utf-8")
    panel = (root / "candidate_panel.py").read_text(encoding="utf-8")
    executable = root / "source/.venv/Scripts/pythonw.exe"
    if not executable.is_file():
        raise ValueError("IndexTTS Python runtime is missing.")
    if "# HachiShifter TTS plugin v1" not in studio:
        studio = replace_once(studio, "        self.win=win", '''        # HachiShifter TTS plugin v1
        from hachi_bridge import HachiBridge
        self.hachi_bridge = HachiBridge.from_arguments()
        if self.hachi_bridge: self.hachi_bridge.attach(win)
        self.win=win''')
        studio = replace_once(studio, '        OUT.mkdir(exist_ok=True,parents=True)', '''        if self.hachi_bridge:
            transfer = self.row(body)
            ttk.Button(transfer, text="发送所选 WAV 到素材管理器",
                       command=lambda: self.send_to_hachi(self.outputs.get(self.history.get()))).pack(side="left")
            ttk.Label(transfer, text="仅发送到启动工作台时的工程", style="Hint.TLabel").pack(side="left", padx=8)
        OUT.mkdir(exist_ok=True,parents=True)''')
        studio = replace_once(studio, "    def open_file(self,path):", '''    def send_to_hachi(self, path, status=None):
        try:
            if not self.hachi_bridge: raise ValueError("请从素材管理器打开生成器。")
            if not path: raise ValueError("请先选择一个生成结果。")
            self.hachi_bridge.submit(path, status or self.status.set)
        except (OSError, ValueError, TypeError, KeyError) as exc:
            messagebox.showerror("发送到素材管理器", str(exc), parent=self.win)
    def open_file(self,path):''')
        panel = replace_once(panel, '        self.status=tk.StringVar(value="就绪");', '''        # HachiShifter TTS plugin v1
        if app.hachi_bridge:
            r=line()
            button(r,"发送平调到素材",lambda:self.action("send_flat"))
            button(r,"发送裁剪到素材",lambda:self.action("send_raw"))
            button(r,"发送原句到素材",lambda:self.action("send_source"))
        self.status=tk.StringVar(value="就绪");''')
        panel = replace_once(panel, '            if what=="source":self.perform(r,what);return',
                             '            if what in ("source","send_source"):self.perform(r,what);return')
        panel = replace_once(panel, '        if what=="apply":self.status.set("裁剪已保存。");return', '''        if what.startswith("send_"):
            self.app.send_to_hachi(r[what[5:]], self.status.set)
            return
        if what=="apply":self.status.set("裁剪已保存。");return''')
        # Validate both complete edits before touching either original.
        compile(studio, "studio.py", "exec")
        compile(panel, "candidate_panel.py", "exec")
        backup = root / "plugin-backups" / datetime.now().strftime("%Y%m%d-%H%M%S")
        backup.mkdir(parents=True)
        for name in ("studio.py", "candidate_panel.py"):
            shutil.copy2(root / name, backup / name)
        (root / "studio.py").write_text(studio, encoding="utf-8")
        (root / "candidate_panel.py").write_text(panel, encoding="utf-8")
    elif "# HachiShifter TTS plugin v1" not in panel:
        raise ValueError("Incomplete previous installation, restore the workbench backup first.")
    from candidate_layout import upgrade
    from candidate_export import upgrade as upgrade_export
    titles = {
        "studio.py": [('"IndexTTS 2.5 · 语音合成工作台"', f'"{DISPLAY_NAME}"'),
                      ('"IndexTTS 2.5   /   语音合成"', f'"{DISPLAY_NAME}"')],
        "candidate_panel.py": [('"发送裁剪到素材"', '"发送单音节 WAV 到素材管理器"'),
                               ('"IndexTTS 2.5 · 拼音单字候选"', f'"{DISPLAY_NAME} · 拼音单字候选"'),
                               ('text="拼音单字候选",style="Title.TLabel"',
                                f'text="{DISPLAY_NAME} · 拼音单字候选",style="Title.TLabel"')],
        "studio_candidates.py": [],
    }
    updates = {}
    for name, replacements in titles.items():
        path = root / name
        current = path.read_text(encoding="utf-8")
        fixed = current
        if name == "candidate_panel.py":
            fixed = upgrade_sentence_panel(upgrade_export(upgrade(current)))
        elif name == "studio_candidates.py":
            fixed = upgrade_sentence_planner(current)
        elif name == "studio.py":
            icon_setup = '        win.iconbitmap(default=str(ROOT / "wuzhongshengyou.ico"))'
            if icon_setup not in fixed:
                fixed = replace_once(fixed, "        self.win=win\n", "        self.win=win\n" + icon_setup + "\n")
        for old, new in replacements:
            fixed = fixed.replace(old, new)
        if fixed != current:
            compile(fixed, str(path), "exec")
            updates[path] = fixed
    support = Path(__file__).with_name("candidate_sentences.py")
    helper = root / support.name
    helper_text = support.read_text(encoding="utf-8")
    compile(helper_text, str(helper), "exec")
    backup = root / "plugin-backups" / (datetime.now().strftime("%Y%m%d-%H%M%S-%f") + "-ui")
    if not helper.is_file() or helper.read_bytes() != support.read_bytes():
        if helper.is_file():
            backup.mkdir(parents=True, exist_ok=True)
            shutil.copy2(helper, backup / helper.name)
        shutil.copy2(support, helper)
    for name in ("wuzhongshengyou.ico", "wuzhongshengyou.png"):
        source_icon = Path(__file__).with_name(name)
        target_icon = root / name
        if not target_icon.exists() or target_icon.read_bytes() != source_icon.read_bytes():
            shutil.copy2(source_icon, target_icon)
    # Install the planner before enabling its new argument in the panel.
    for name in ("studio.py", "studio_candidates.py", "candidate_panel.py"):
        path = root / name
        if path in updates:
            backup.mkdir(parents=True, exist_ok=True)
            shutil.copy2(path, backup / name)
            path.write_text(updates[path], encoding="utf-8")
    from voice_preset_install import install as install_voices
    install_voices(root)
    shutil.copy2(Path(__file__).with_name("hachi_bridge.py"), root / "hachi_bridge.py")
    manifest = root / "hachi-tts-plugin.json"
    manifest.write_text(json.dumps({"schema": 1, "name": DISPLAY_NAME,
        "protocol": "hachi-tts-files-v1", "executable": executable.relative_to(root).as_posix(),
        "script": "studio.py"}, ensure_ascii=False, indent=2), encoding="utf-8")
    print(manifest)
    return manifest


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("root", type=Path)
    install(parser.parse_args().root)
