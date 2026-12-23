"""Edit carrier sentences and keep the selected character aligned with the spoken text."""
from functools import lru_cache
import json
import math
import tkinter as tk
from tkinter import ttk

from candidate_audio import parse_pinyin


@lru_cache(maxsize=4096)
def readings(char):
    from pypinyin.constants import PINYIN_DICT
    from pypinyin.contrib.tone_convert import to_tone3

    entry = PINYIN_DICT.get(ord(char), "")
    return tuple(to_tone3(value, neutral_tone_with_five=True).replace("ü", "v")
                 for value in entry.split(",") if value)


def targets(text, syllable, preferred):
    base, tone = syllable
    matches = {}
    for pos, char in enumerate(text):
        options = [r for r in readings(char) if r[:-1] == base and (tone is None or r[-1] == tone)]
        if options:
            matches[pos] = preferred if preferred in options else options[0]
    return matches


def prepare_contexts(pinyin, char, reading, count, make_sentence, choose_sentences=None):
    defaults = [(*make_sentence(char, i), reading) for i in range(count)]
    if not defaults or choose_sentences is None:
        return defaults
    edited = choose_sentences(defaults)
    if edited is None:
        return None
    if len(edited) != count:
        raise ValueError("短句数量与候选设置不符。")
    syllable = parse_pinyin(pinyin)
    sentences = []
    for i, (text, pos) in enumerate(edited, 1):
        spoken = targets(text, syllable, reading).get(pos)
        if spoken is None:
            raise ValueError(f"请给短句 {i} 选择读作 {pinyin} 的目标字。")
        sentences.append((text, pos, spoken))
    return sentences


def previous_contexts(batches, syllable, defaults):
    """Reuse completed short sentences from the latest batch for this pinyin."""
    if not batches.is_dir():
        return defaults
    for folder in sorted(batches.glob(f"*-{syllable[0]}-*"), reverse=True):
        initial = list(defaults)
        first_index = None
        found = False
        rows = []
        for path in sorted(folder.glob("row-*.json")):
            try:
                row = json.loads(path.read_text(encoding="utf-8"))
                if row["kind"] != "短句" or parse_pinyin(row["input_pinyin"]) != syllable:
                    continue
                if type(row.get("index")) is int and row["index"] >= 0:
                    rows.append(row)
            except (OSError, KeyError, ValueError, TypeError, AttributeError):
                continue
        # File names may be unpadded (row-10 sorts before row-9). Preserve
        # holes for incomplete items rather than shifting the following ones.
        for row in sorted(rows, key=lambda item: item["index"]):
            if first_index is None:
                first_index = row["index"]
            group = row["index"] - first_index
            if group >= len(initial):
                break
            try:
                text, pos, reading = row["text"], row["target_index"], row["reading"]
                duration = row.get("duration")
                if (isinstance(text, str) and isinstance(reading, str) and type(pos) is int
                        and type(duration) in (int, float) and math.isfinite(duration) and duration > 0
                        and targets(text, syllable, reading).get(pos) == reading):
                    initial[group] = (text, pos, reading)
                    found = True
            except (OSError, KeyError, ValueError, TypeError, OverflowError):
                continue
        if found:
            return initial
    return defaults


def edit_contexts(parent, pinyin, defaults):
    from studio_candidates import BATCHES

    dialog = tk.Toplevel(parent)
    dialog.withdraw()
    dialog.title("确认截取用的完整句子")
    dialog.transient(parent)
    dialog.columnconfigure(0, weight=1)
    dialog.rowconfigure(1, weight=1)
    ttk.Label(dialog, text=f"每组会朗读一条完整句子，再截取读作 {pinyin} 的目标字。",
              padding=10).grid(row=0, column=0, sticky="w")
    body = ttk.Frame(dialog, padding=(10, 0))
    body.grid(row=1, column=0, sticky="nsew")
    body.columnconfigure(0, weight=1)
    body.rowconfigure(0, weight=1)
    canvas = tk.Canvas(body, highlightthickness=0, width=610)
    canvas.grid(row=0, column=0, sticky="nsew")
    bar = ttk.Scrollbar(body, command=canvas.yview)
    bar.grid(row=0, column=1, sticky="ns")
    canvas.configure(yscrollcommand=bar.set)
    rows = ttk.Frame(canvas)
    rows.columnconfigure(1, weight=1)
    inner = canvas.create_window(0, 0, anchor="nw", window=rows)
    canvas.bind("<Configure>", lambda e: canvas.itemconfigure(inner, width=e.width))
    rows.bind("<Configure>", lambda _: canvas.configure(scrollregion=canvas.bbox("all")))
    dialog.bind("<MouseWheel>", lambda e: canvas.yview_scroll(-int(e.delta / 120), "units"))
    ttk.Label(rows, text="完整句子").grid(row=0, column=1, sticky="w")
    ttk.Label(rows, text="截取目标").grid(row=0, column=2, sticky="w")
    syllable = parse_pinyin(pinyin)
    fields = []
    status = tk.StringVar(dialog)

    def add_row(i, original, original_pos, reading):
        sentence = tk.StringVar(dialog, value=original)
        ttk.Label(rows, text=str(i)).grid(row=i, column=0, padx=(0, 6))
        entry = ttk.Entry(rows, textvariable=sentence)
        entry.grid(row=i, column=1, sticky="ew", pady=3, padx=(0, 8))
        picker = ttk.Combobox(rows, width=23, state="readonly")
        picker.grid(row=i, column=2, pady=3)
        positions = []

        def refresh(*_):
            text = sentence.get()
            matches = targets(text, syllable, reading)
            positions[:] = matches
            picker["values"] = [f"{text[p]} · {r} · 第 {p+1} 字符" for p, r in matches.items()]
            if text == original:
                picker.current(positions.index(original_pos))
            elif len(positions) == 1:
                picker.current(0)
            else:
                picker.set("请选择截取位置" if positions else "没有匹配的字")
            status.set("")

        sentence.trace_add("write", refresh)
        refresh()
        fields.append((sentence, entry, picker, positions))

    initial = previous_contexts(BATCHES, syllable, defaults)
    for i, (original, pos, reading) in enumerate(initial, 1):
        add_row(i, original, pos, reading)
    rows.update_idletasks()
    canvas.configure(height=min(rows.winfo_reqheight(), dialog.winfo_screenheight() // 2))
    result = None

    def confirm():
        nonlocal result
        selected = []
        for i, (sentence, entry, picker, positions) in enumerate(fields, 1):
            choice = picker.current()
            if choice < 0:
                status.set(f"第 {i} 组有多个匹配，请选择截取位置。" if positions
                           else f"请在第 {i} 组输入含有 {pinyin} 读音的句子。")
                canvas.yview_moveto(entry.winfo_y() / max(1, rows.winfo_height()))
                (picker if positions else entry).focus_set()
                return
            selected.append((sentence.get(), positions[choice]))
        result = selected
        dialog.destroy()

    footer = ttk.Frame(dialog, padding=10)
    footer.grid(row=2, column=0, sticky="ew")
    ttk.Label(footer, textvariable=status).pack(side="left")
    def restore_defaults():
        for (sentence, _, picker, positions), (text, pos, _) in zip(fields, defaults):
            sentence.set(text)
            picker.current(positions.index(pos))
    if initial != defaults:
        ttk.Button(footer, text="恢复默认句", command=restore_defaults).pack(side="left", padx=4)
    ttk.Button(footer, text="开始生成", command=confirm).pack(side="right")
    ttk.Button(footer, text="取消", command=dialog.destroy).pack(side="right", padx=6)
    dialog.bind("<Escape>", lambda _: dialog.destroy())
    dialog.bind("<Control-Return>", lambda _: confirm())
    dialog.deiconify()
    dialog.wait_visibility()
    dialog.grab_set()
    fields[0][1].focus_set()
    parent.wait_window(dialog)
    return result
