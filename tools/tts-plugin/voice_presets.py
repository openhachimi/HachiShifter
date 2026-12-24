"""Local IndexTTS 2.5 conditioning presets; model weights are never duplicated."""
import hashlib
import json
from pathlib import Path
import shutil
import time
import uuid
import zipfile

FIELDS = ("cache_spk_cond", "cache_s2mel_style", "cache_s2mel_prompt", "cache_mel")
_CONTENT_HASHES = {}


def portable_signature(root, options):
    """Content identity, independent of drive letters and file modification times."""
    src = Path(root) / "source"
    files = [src / "indextts/infer_v2_5.py"]
    # Match the inference bundle, excluding the independent text-emotion model.
    files += [p for p in (src / "checkpoints").rglob("*") if p.is_file()
              and p.suffix in (".pth", ".pt", ".bin", ".safetensors", ".json", ".yaml")
              and p.name != "glossary.yaml" and not any("qwen" in part.lower() for part in p.relative_to(src).parts)]
    fingerprints = []
    for p in sorted(files):
        key = stamp(p)
        if key not in _CONTENT_HASHES:
            value = digest(p)
            if stamp(p) != key:
                raise ValueError("读取时模型文件发生变化，请稍后重试。")
            _CONTENT_HASHES[key] = value
        fingerprints.append((p.relative_to(src).as_posix(), _CONTENT_HASHES[key]))
    return hashlib.sha256(json.dumps([fingerprints, list(options)], sort_keys=True).encode()).hexdigest()


def compatible(root, meta, options):
    if "portable_signature" in meta:
        return meta["portable_signature"] == portable_signature(root, options)
    return meta["signature"] == signature(root, options)


def valid_name(name):
    name = str(name).strip()
    if not name or len(name) > 80 or any(ord(c) < 32 for c in name):
        raise ValueError("请输入 1–80 个字的音色名称，不包含换行等控制字符。")
    return name


def write_meta(folder, meta):
    temp = folder / (".preset-" + uuid.uuid4().hex + ".tmp")
    try:
        temp.write_text(json.dumps(meta, ensure_ascii=False, indent=2), encoding="utf-8")
        temp.replace(folder / "preset.json")
    finally:
        temp.unlink(missing_ok=True)


def verify_files(folder, meta):
    if digest(folder / meta["reference"]) != meta["reference_sha256"] or digest(folder / "features.safetensors") != meta["features_sha256"]:
        raise ValueError("音色预设文件已改变或损坏，请重新保存。")


def rename_preset(root, ident, name):
    folder, meta = read_preset(root, ident)
    meta["name"] = valid_name(name)
    write_meta(folder, meta)


def delete_preset(root, ident):
    folder, _ = read_preset(root, ident)
    # Only the validated UUID directory may be removed, never a redirected path.
    if folder.resolve() != folder.absolute() or folder.resolve().parent != (Path(root) / "voice-presets").resolve():
        raise ValueError("不能删除重定向到其他位置的音色目录。")
    shutil.rmtree(folder)


def export_preset(root, ident, destination):
    folder, meta = read_preset(root, ident)
    verify_files(folder, meta)
    if "portable_signature" not in meta:
        # A legacy preset can be upgraded only where its original model identity matches.
        if not compatible(root, meta, meta["options"]):
            raise ValueError("旧音色的本机模型已经变化，无法确认兼容性。请使用原模型导出，或重新合成后保存。")
        meta["portable_signature"] = portable_signature(root, meta["options"])
    exported = {k: v for k, v in meta.items() if k not in ("original_reference", "signature")}
    target = Path(destination).resolve()
    if target == folder.resolve() or folder.resolve() in target.parents:
        raise ValueError("请选择音色目录以外的位置导出。")
    temp = target.with_name("." + uuid.uuid4().hex + ".part")
    try:
        with zipfile.ZipFile(temp, "w", compression=zipfile.ZIP_DEFLATED, compresslevel=3) as archive:
            archive.writestr("preset.json", json.dumps(exported, ensure_ascii=False, indent=2))
            for name in (meta["reference"], "features.safetensors"):
                archive.write(folder / name, name)
        temp.replace(target)
    finally:
        temp.unlink(missing_ok=True)
    # Remember the verified portable identity for subsequent local use and exports.
    write_meta(folder, meta)
    return str(target)


def import_preset(root, source):
    parent = Path(root) / "voice-presets"
    parent.mkdir(parents=True, exist_ok=True)
    ident = uuid.uuid4().hex
    pending, final = parent / (".pending-" + ident), parent / ident
    pending.mkdir()
    try:
        with zipfile.ZipFile(source) as archive:
            members = archive.infolist()
            if len(members) != 3 or len({m.filename for m in members}) != 3:
                raise ValueError("音色包应仅包含音色清单、参考音频和分析特征。")
            if archive.getinfo("preset.json").file_size > 65536 or sum(m.file_size for m in members) > 2 * 1024**3:
                raise ValueError("音色包过大或清单无效。")
            meta = json.loads(archive.read("preset.json"))
            validate_meta(meta)
            if not isinstance(meta.get("portable_signature"), str) or len(meta["portable_signature"]) != 64:
                raise ValueError("此音色包不含跨电脑兼容信息，请在新版工作台中重新导出。")
            expected = {"preset.json", meta["reference"], "features.safetensors"}
            if {m.filename for m in members} != expected:
                raise ValueError("音色包文件列表无效。")
            for m in members:
                if m.flag_bits & 1 or ((m.external_attr >> 16) & 0o170000) == 0o120000:
                    raise ValueError("不支持加密或带符号链接的音色包。")
                with archive.open(m) as src, (pending / m.filename).open("xb") as dst:
                    shutil.copyfileobj(src, dst)
        verify_files(pending, meta)
        from safetensors import safe_open
        with safe_open(str(pending / "features.safetensors"), framework="pt", device="cpu") as tensors:
            if set(tensors.keys()) != set(FIELDS) | {"cache_emo_cond"}:
                raise ValueError("音色包缺少必要的分析特征。")
        # Import may run without the base model. Compatibility is checked before synthesis.
        meta.pop("original_reference", None)
        meta.pop("signature", None)
        write_meta(pending, meta)
        pending.rename(final)
    except Exception:
        shutil.rmtree(pending)
        raise
    return ident


def validate_meta(meta):
    if not isinstance(meta, dict) or meta.get("schema") != 1 or meta.get("engine") != "IndexTTS-2.5":
        raise ValueError("不支持的音色预设版本。")
    if not isinstance(meta.get("name"), str) or not isinstance(meta.get("created"), str):
        raise ValueError("音色预设的名称或保存时间无效。")
    valid_name(meta["name"])
    ref = meta["reference"]
    if not isinstance(ref, str) or not ref.startswith("reference.") or any(c in ref for c in '/\\:') or ref.endswith((".", " ")):
        raise ValueError("音色预设的参考文件无效。")
    if not isinstance(meta.get("options"), (list, tuple)) or len(meta["options"]) != 5:
        raise ValueError("音色预设的计算选项无效。")
    from studio_engine import DEVICES
    if meta["options"][0] not in DEVICES or any(type(v) is not bool for v in meta["options"][1:]):
        raise ValueError("音色预设的计算模式或加速选项无效。")


def digest(path):
    with Path(path).open("rb") as f:
        if hasattr(hashlib, "file_digest"):
            return hashlib.file_digest(f, "sha256").hexdigest()
        # Python 3.10 workbench maintenance tools lack file_digest.
        result = hashlib.sha256()
        for block in iter(lambda: f.read(1024 * 1024), b""):
            result.update(block)
        return result.hexdigest()


def stamp(path):
    p = Path(path).resolve()
    s = p.stat()
    return str(p), s.st_size, s.st_mtime_ns


def signature(root, options):
    """Local compatibility identity. Replaced weights invalidate saved features."""
    src = Path(root) / "source"
    files = []
    for p in sorted((src / "checkpoints").rglob("*")):
        if p.is_file() and p.suffix in (".pth", ".pt", ".bin", ".safetensors", ".json", ".yaml"):
            # Reading dictionaries is safe; no multi-GB weight hashing on each request.
            if p.name == "glossary.yaml":
                continue
            s = p.stat()
            files.append((str(p.relative_to(src)), s.st_size, s.st_mtime_ns))
    code = digest(src / "indextts/infer_v2_5.py")
    return hashlib.sha256(json.dumps([files, code, options], sort_keys=True).encode()).hexdigest()


def read_preset(root, ident):
    if not isinstance(ident, str) or len(ident) != 32 or any(c not in "0123456789abcdef" for c in ident):
        raise ValueError("音色预设编号无效。")
    folder = Path(root) / "voice-presets" / ident
    meta = json.loads((folder / "preset.json").read_text(encoding="utf-8"))
    validate_meta(meta)
    return folder, meta


def resolve_reference(root, args):
    if args.get("voice_preset"):
        folder, meta = read_preset(root, args["voice_preset"])
        args["reference"] = str((folder / meta["reference"]).resolve())


class VoiceSession:
    def __init__(self, root):
        self.root = Path(root)
        self.last = None
        self.prepared = None

    def prepare(self, model, args, options):
        ref = args["reference"]
        self.prepared = (stamp(ref), tuple(options))
        ident = args.get("voice_preset")
        if not ident:
            return
        folder, meta = read_preset(self.root, ident)
        if not compatible(self.root, meta, options):
            raise ValueError("音色预设与当前模型或计算模式不一致。请选择保存时的计算模式；若已更换模型，请用预设内的参考音频重新合成并保存。")
        verify_files(folder, meta)
        from safetensors.torch import load_file
        import torch
        tensors = load_file(str(folder / "features.safetensors"), device="cpu")
        if set(tensors) != set(FIELDS) | {"cache_emo_cond"}:
            raise ValueError("音色预设缺少必要的分析特征。")
        if any(t.ndim < 2 or not t.numel() or not torch.isfinite(t).all() for t in tensors.values()):
            raise ValueError("音色预设包含无效的分析特征。")
        ready = {k: t.to(model.device) for k, t in tensors.items()}
        for key, tensor in ready.items():
            setattr(model, key, tensor)
        model.cache_spk_audio_prompt = model.cache_emo_audio_prompt = ref

    def succeeded(self, model, args, options):
        ref = args["reference"]
        if self.prepared != (stamp(ref), tuple(options)):
            raise ValueError("合成期间参考音频发生变化，请重新合成后再保存音色。")
        self.last = {
            "reference": ref, "stamp": stamp(ref), "options": tuple(options),
            "signature": signature(self.root, options),
            "tensors": {k: getattr(model, k).detach().cpu().clone().contiguous() for k in FIELDS},
        }
        if model.cache_emo_audio_prompt == ref:
            self.last["tensors"]["cache_emo_cond"] = model.cache_emo_cond.detach().cpu().clone().contiguous()

    def save(self, model, name):
        name = valid_name(name)
        last = self.last
        if last is None:
            raise ValueError("请先完成一次合成，再保存该音色。")
        if stamp(last["reference"]) != last["stamp"]:
            raise ValueError("上次合成的参考文件已改变，请重新合成后再保存。")
        if last["signature"] != signature(self.root, last["options"]):
            raise ValueError("分析模型已改变，请重新合成后保存。")
        tensors = dict(last["tensors"])
        if "cache_emo_cond" not in tensors:
            # External emotion references must never become the saved voice's default emotion.
            audio, _ = model._load_and_cut_audio(last["reference"], 15, False, sr=16000)
            inputs = model.extract_features(audio, sampling_rate=16000, return_tensors="pt")
            import torch
            with torch.no_grad():
                emo = model.get_emb(inputs["input_features"].to(model.device), inputs["attention_mask"].to(model.device))
            tensors["cache_emo_cond"] = emo.detach().cpu().clone().contiguous()
        from safetensors.torch import save_file
        parent = self.root / "voice-presets"
        parent.mkdir(parents=True, exist_ok=True)
        ident = uuid.uuid4().hex
        pending, final = parent / (".pending-" + ident), parent / ident
        pending.mkdir()
        try:
            ref = "reference" + Path(last["reference"]).suffix.lower()
            shutil.copyfile(last["reference"], pending / ref)
            if stamp(last["reference"]) != last["stamp"] or digest(last["reference"]) != digest(pending / ref):
                raise ValueError("保存时参考文件发生变化，请重试。")
            save_file(tensors, str(pending / "features.safetensors"))
            meta = {"schema": 1, "engine": "IndexTTS-2.5", "name": name,
                    "created": time.strftime("%Y-%m-%d %H:%M:%S"), "reference": ref,
                    "original_reference": last["reference"], "options": last["options"],
                    "signature": last["signature"], "reference_sha256": digest(pending / ref),
                    "portable_signature": portable_signature(self.root, last["options"]),
                    "features_sha256": digest(pending / "features.safetensors")}
            (pending / "preset.json").write_text(json.dumps(meta, ensure_ascii=False, indent=2), encoding="utf-8")
            pending.rename(final)
        except Exception:
            shutil.rmtree(pending)
            raise
        return ident


class VoicePresetPanel:
    """UI stays model-free. Save requests use the existing synthesis worker."""
    def __init__(self, app, parent):
        import tkinter as tk
        from tkinter import ttk
        self.app = app
        self.root = Path(__file__).resolve().parent
        self.updating = False
        self.ready_ref = None
        self.managing = False
        row = ttk.Frame(parent)
        row.pack(fill="x", pady=(0, 5))
        ttk.Label(row, text="历史音色", width=12).pack(side="left")
        self.choice = ttk.Combobox(row, state="readonly")
        self.choice.pack(side="left", fill="x", expand=True)
        self.choice.bind("<<ComboboxSelected>>", self.choose)
        self.save_button = ttk.Button(row, text="保存上次合成音色…", command=self.save, state="disabled")
        self.save_button.pack(side="left", padx=5)
        self.manage_button = ttk.Menubutton(row, text="管理音色 ▾")
        self.menu = tk.Menu(self.manage_button, tearoff=False)
        for title, action in (("重命名…", self.rename), ("删除…", self.delete),
                              ("导出音色包…", self.export), ("导入音色包…", self.import_voice)):
            self.menu.add_command(label=title, command=action)
        self.manage_button["menu"] = self.menu
        self.manage_button.pack(side="left", padx=(0, 5))
        ttk.Button(row, text="音色文件夹", command=self.open_folder).pack(side="left")
        self.note = tk.StringVar(value="完成合成后可命名保存；历史音色可用于整句和拼音候选。")
        ttk.Label(parent, textvariable=self.note, style="Hint.TLabel").pack(anchor="w", pady=(0, 4))
        self.refresh()
        app.vars["reference"].trace_add("write", self.reference_changed)

    def refresh(self):
        self.entries = [("使用上方参考音频", "")]
        for p in sorted((self.root / "voice-presets").glob("*/preset.json")):
            try:
                _, m = read_preset(self.root, p.parent.name)
                self.entries.append((f'{m["name"]} · {m["created"]} · {p.parent.name[:6]}', p.parent.name))
            except (OSError, ValueError, KeyError, TypeError):
                continue
        self.choice["values"] = [label for label, _ in self.entries]
        ident = self.app.vars["voice_preset"].get()
        self.choice.current(next((i for i, (_, k) in enumerate(self.entries) if k == ident), 0))
        if ident and self.choice.current() == 0:
            self.app.vars["voice_preset"].set("")
        self.update_state()

    def reference_changed(self, *_):
        if not self.updating:
            self.app.vars["voice_preset"].set("")
            self.choice.current(0)
            self.note.set("已更换参考音频，下次合成使用新音色。")
        self.update_state()

    def choose(self, _=None):
        from tkinter import messagebox
        ident = self.entries[self.choice.current()][1]
        try:
            if ident:
                folder, meta = read_preset(self.root, ident)
                self.updating = True
                try:
                    self.app.vars["reference"].set(str((folder / meta["reference"]).resolve()))
                    self.app.vars["device"].set(meta["options"][0])
                    from studio_engine import ACCEL
                    for key, value in zip(ACCEL, meta["options"][1:]):
                        self.app.vars[key].set(value)
                finally:
                    self.updating = False
                self.note.set(f'已选音色「{meta["name"]}」，下次合成直接读取已保存特征。')
            else:
                self.note.set("使用上方参考音频合成。")
            self.app.vars["voice_preset"].set(ident)
            self.persist()
        except (OSError, ValueError, KeyError, TypeError) as exc:
            messagebox.showerror("读取音色失败", str(exc), parent=self.app.win)
        self.update_state()

    def persist(self):
        p = self.root / "studio-settings.json"
        try:
            cfg = json.loads(p.read_text(encoding="utf-8")) if p.exists() else {}
        except (ValueError, OSError):
            cfg = {}
        for k in ("reference", "voice_preset", "device"):
            cfg[k] = self.app.vars[k].get()
        from studio_engine import ACCEL
        cfg.update({k: self.app.vars[k].get() for k in ACCEL})
        tmp = p.with_suffix(".tmp")
        tmp.write_text(json.dumps(cfg, ensure_ascii=False, indent=2), encoding="utf-8")
        tmp.replace(p)

    def update_state(self):
        alive = self.app.proc is not None and self.app.proc.is_alive()
        same = self.ready_ref and Path(self.ready_ref) == Path(self.app.vars["reference"].get())
        self.save_button.state(["!disabled" if alive and same and not self.app.busy else "disabled"])
        selected = bool(self.app.vars["voice_preset"].get())
        for i in range(4):
            self.menu.entryconfigure(i, state="normal" if not self.app.busy and (selected or i == 3) else "disabled")
        self.choice.configure(state="disabled" if self.app.busy else "readonly")

    def selected(self):
        if self.app.busy:
            raise ValueError("请等待当前操作完成。")
        ident = self.app.vars["voice_preset"].get()
        if not ident:
            raise ValueError("请先选择一个历史音色。")
        return ident, read_preset(self.root, ident)[1]

    def run_management(self, work, done):
        """Hashing/copying stays off the Tk thread; completion returns via the event loop."""
        import threading
        import queue
        from tkinter import messagebox
        if self.app.busy:
            return
        if self.app.proc and not self.app.proc.is_alive():
            self.app.shutdown_worker()
        self.managing = True
        self.app.set_busy(True)
        self.app.cancel_btn.state(["disabled"])
        self.app.status.set("正在处理音色包…首次校验模型内容可能需要一些时间。")
        replies = queue.Queue()
        def job():
            try:
                replies.put((True, work()))
            except Exception as exc:
                replies.put((False, str(exc)))
        def poll():
            try:
                ok, value = replies.get_nowait()
            except queue.Empty:
                self.app.win.after(100, poll)
                return
            self.managing = False
            self.app.set_busy(False)
            if not ok:
                self.app.status.set("音色操作未完成。")
                messagebox.showerror("音色操作失败", value, parent=self.app.win)
                return
            try:
                done(value)
            except Exception as exc:
                messagebox.showerror("更新音色列表失败", str(exc), parent=self.app.win)
        threading.Thread(target=job, daemon=True).start()
        self.app.win.after(100, poll)

    def rename(self):
        from tkinter import simpledialog, messagebox
        try:
            ident, meta = self.selected()
            name = simpledialog.askstring("重命名音色", "新的音色名称：", initialvalue=meta["name"], parent=self.app.win)
            if name is None:
                return
            rename_preset(self.root, ident, name)
            self.refresh()
            self.note.set(f'已重命名为「{valid_name(name)}」。')
        except Exception as exc:
            messagebox.showerror("重命名失败", str(exc), parent=self.app.win)

    def delete(self):
        from tkinter import messagebox
        try:
            ident, meta = self.selected()
            if not messagebox.askyesno("删除音色", f'删除「{meta["name"]}」及其保存的分析特征和参考副本？\n原始素材和已生成的声音不会删除。', parent=self.app.win):
                return
            delete_preset(self.root, ident)
            self.app.vars["reference"].set("")
            self.app.vars["voice_preset"].set("")
            self.ready_ref = None
            self.refresh()
            self.persist()
            self.note.set("已删除音色，请选择其他音色或参考音频。")
        except Exception as exc:
            messagebox.showerror("删除失败", str(exc), parent=self.app.win)

    def export(self):
        from tkinter import filedialog, messagebox
        try:
            ident, meta = self.selected()
            safe = "".join(c if c not in '<>:"/\\|?*' else "_" for c in meta["name"]).strip(". ") or "voice"
            dst = filedialog.asksaveasfilename(parent=self.app.win, title="导出音色包", initialfile=safe + ".voice.zip",
                                             defaultextension=".zip", filetypes=[("音色包", "*.zip")])
            if dst:
                self.run_management(lambda: export_preset(self.root, ident, dst),
                                    lambda path: self.app.status.set("音色包已导出：" + path))
        except Exception as exc:
            messagebox.showerror("导出失败", str(exc), parent=self.app.win)

    def import_voice(self):
        from tkinter import filedialog
        if self.app.busy:
            return
        src = filedialog.askopenfilename(parent=self.app.win, title="导入音色包", filetypes=[("音色包", "*.zip")])
        if not src:
            return
        def done(ident):
            self.app.vars["voice_preset"].set(ident)
            self.refresh()
            self.choose()
            self.note.set("音色已导入并选中；首次合成将检查本机模型是否兼容。")
            self.app.status.set("导入完成，原有同名音色已保留。")
        self.run_management(lambda: import_preset(self.root, src), done)

    def save(self):
        from tkinter import simpledialog, messagebox
        if self.app.busy or not self.ready_ref:
            return
        name = simpledialog.askstring("保存音色", "为上次成功合成的音色取一个名字：", initialvalue=Path(self.ready_ref).stem, parent=self.app.win)
        if name is None:
            return
        try:
            if not name.strip() or len(name.strip()) > 80:
                raise ValueError("请输入 1–80 个字的音色名称。")
            self.app.start_requests([{"_save_voice": name}])
            self.app.status.set("正在保存音色分析特征…")
        except Exception as exc:
            messagebox.showerror("保存音色失败", str(exc), parent=self.app.win)

    def event(self, ev):
        if ev[0] == "voice_ready":
            self.ready_ref = ev[1]
            self.update_state()
        elif ev[0] == "voice_saved":
            self.app.set_busy(False)
            self.app.bar["value"] = 1
            self.app.vars["voice_preset"].set(ev[1])
            self.refresh()
            self.choose()
            self.app.status.set("音色已保存到本地，下次可从历史音色中选择。")

    def open_folder(self):
        import os
        folder = self.root / "voice-presets"
        folder.mkdir(parents=True, exist_ok=True)
        os.startfile(folder)
