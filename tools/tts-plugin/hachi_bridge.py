"""Local file-transfer client for an explicitly launched HachiShifter session.

No model imports. The workbench owns generation, crop and pitch conversion;
the editor owns persistent material registration and project isolation.
"""
import json
import os
from pathlib import Path
import shutil
import sys
import time
import uuid


def atomic_json(path, value):
    path = Path(path)
    temporary = path.with_name(path.name + ".tmp")
    temporary.write_text(json.dumps(value, ensure_ascii=False), encoding="utf-8")
    os.replace(temporary, path)


class HachiBridge:
    def __init__(self, directory):
        self.directory = Path(directory).resolve()
        self.session = self.read_state()["project_session"]
        self.pending = {}

    @classmethod
    def from_arguments(cls):
        if "--hachi-session" not in sys.argv:
            return None
        index = sys.argv.index("--hachi-session")
        if index + 1 >= len(sys.argv):
            raise ValueError("缺少素材管理器会话路径。")
        return cls(sys.argv[index + 1])

    def read_state(self):
        path = self.directory / "session.json"
        for attempt in range(4):
            try:
                state = json.loads(path.read_text(encoding="utf-8-sig"))
                break
            except PermissionError:
                # Windows can briefly lock the heartbeat while the editor replaces it.
                if attempt == 3:
                    raise
                time.sleep(.025)
        if (state.get("schema") != 1 or not state.get("active")
                or not isinstance(state.get("project_session"), str)
                or not state["project_session"]
                or abs(time.time() * 1000 - state.get("heartbeat_ms", 0)) > 15000):
            raise ValueError("素材管理器连接已结束，请从目标工程重新打开 TTS 生成器。")
        return state

    def submit(self, source, callback):
        state = self.read_state()
        if state["project_session"] != self.session:
            raise ValueError("工程已切换，请从目标工程重新打开生成器。")
        source = Path(source).resolve()
        if source.suffix.lower() != ".wav" or not source.is_file():
            raise ValueError("请先生成或应用裁剪，选择一个 WAV 结果。")
        if not 0 < source.stat().st_size <= 100 * 1024 * 1024:
            raise ValueError("每次发送的 WAV 需要小于 100 MB。")
        request_id = uuid.uuid4().hex
        staged = self.directory / "requests" / request_id / source.name
        staged.parent.mkdir(parents=True)
        # Snapshot before publishing: subsequent recropping cannot race import.
        shutil.copyfile(source, staged)
        atomic_json(self.directory / "requests" / (request_id + ".json"), {
            "schema": 1, "project_session": self.session, "filename": source.name})
        self.pending[request_id] = (callback, staged)
        callback("正在发送到素材管理器…")
        return request_id

    def attach(self, window):
        def poll():
            focus = self.directory / "focus.request"
            if focus.exists():
                focus.unlink(missing_ok=True)
                window.deiconify()
                window.lift()
                window.focus_force()
            self.poll()
            window.after(500, poll)
        window.after(500, poll)

    def poll(self):
        try:
            self.read_state()
            issue = None
        except (OSError, ValueError, TypeError, KeyError) as exc:
            issue = str(exc)
        for request_id, (callback, staged) in list(self.pending.items()):
            response = self.directory / "responses" / (request_id + ".json")
            if response.exists():
                try:
                    result = json.loads(response.read_text(encoding="utf-8-sig"))
                    callback("已加入素材管理器：" + result["file"] if result.get("ok")
                             else "导入失败：" + result.get("error", "未知错误"))
                    # Delete only our snapshot; original sentence/crops stay intact.
                    staged.unlink(missing_ok=True)
                    staged.parent.rmdir()
                    del self.pending[request_id]
                except (OSError, ValueError, KeyError):
                    continue
            elif issue:
                # A stalled editor may still commit this request on recovery.
                # Keep waiting for its acknowledgement instead of claiming loss.
                callback("等待编辑器确认：" + issue)
