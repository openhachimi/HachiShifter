"""Exercise the live editor picker in a private test session with synthetic media.

Run with path to EXE, new test directory and optionally a native test project.
Add --background to exercise the silent proxy, checking the test editor
never activates or shows a second window while processing requests.
All credentials here are ephemeral local window and picker IDs.
"""
import json
import math
import os
from pathlib import Path
import queue
import struct
import subprocess
import sys
import threading
import time
import wave
from xml.etree import ElementTree as ET


def tone(path, hz):
    with wave.open(str(path), "wb") as f:
        rate = 44100
        f.setparams((1, 2, rate, 0, "NONE", "not compressed"))
        f.writeframes(b"".join(struct.pack("<h", round(14000 * math.sin(i * 2 * math.pi * hz / rate)))
                               for i in range(rate)))


def monitor_inactive_editor(editor, proxy_process):
    """Minimize only our test window without activation. Ignore unrelated apps."""
    import ctypes
    from ctypes import wintypes as w
    api = ctypes.WinDLL("user32", use_last_error=True)
    callback = ctypes.WINFUNCTYPE(w.BOOL, w.HWND, w.LPARAM)
    api.EnumWindows.argtypes = [callback, w.LPARAM]
    api.IsWindowVisible.argtypes = api.IsIconic.argtypes = [w.HWND]
    api.GetWindowThreadProcessId.argtypes = [w.HWND, ctypes.POINTER(w.DWORD)]
    api.ShowWindowAsync.argtypes = [w.HWND, ctypes.c_int]
    api.GetForegroundWindow.restype = w.HWND

    def owner(window):
        pid = w.DWORD()
        if window:
            api.GetWindowThreadProcessId(window, ctypes.byref(pid))
        return pid.value

    windows = set()

    def owned(window):
        pid = owner(window)
        proxy = proxy_process()
        return pid == editor.pid or (proxy is not None and pid == proxy.pid)

    @callback
    def collect(window, unused):
        if owned(window) and api.IsWindowVisible(window):
            windows.add(window)
        return True

    api.GetWindowTextW.argtypes = [w.HWND, w.LPWSTR, ctypes.c_int]
    api.EnumWindows(collect, 0)
    # JUCE adds four untitled peer windows for the shadow.
    visible = set(windows)
    mains = []
    for window in visible:
        title = ctypes.create_unicode_buffer(120)
        api.GetWindowTextW(window, title, len(title))
        if title.value.startswith("HachiShifter Next"):
            mains.append(window)
    assert len(mains) == 1, "Expected one isolated editor window"
    main = mains[0]
    api.ShowWindowAsync(main, 6)  # SW_MINIMIZE releases the foreground if held
    until = time.monotonic() + 5
    while not api.IsIconic(main) or owned(api.GetForegroundWindow()):
        assert time.monotonic() < until, "Could not leave the test window inactive"
        time.sleep(.04)
    violations = set()
    done = threading.Event()
    samples = 0

    def watch():
        nonlocal samples
        try:
            while not done.is_set():
                active = api.GetForegroundWindow()
                if owned(active):
                    violations.add("editor or proxy took foreground")
                elif active:
                    samples += 1
                if not api.IsIconic(main):
                    violations.add("editor restored itself")
                windows.clear()
                api.EnumWindows(collect, 0)
                if windows - visible:
                    violations.add("new visible window")
                done.wait(.025)
        except Exception as exc:
            violations.add(repr(exc))

    thread = threading.Thread(target=watch, daemon=True)
    thread.start()

    def finish():
        done.set()
        thread.join(timeout=2)
        assert not thread.is_alive()
        if not samples:
            violations.add("no other active foreground window observed")
        print("Samples with external foreground", samples, flush=True)
        return violations

    return finish


def run(exe, root, fixture=None, background=False):
    checks = []

    def check(condition, text):
        assert condition, text
        checks.append(text)
        print("PASS", text, flush=True)

    root.mkdir(parents=True, exist_ok=True)
    if any(root.iterdir()):
        raise RuntimeError("Use a new empty test directory")
    settings = root / "settings"
    settings.mkdir()
    voice = root / "samples"
    voice.mkdir()
    tone(voice / "sample.wav", 265)
    (voice / "otto.ini").write_text(
        "[otto]\nversion=1\nunit=ms\n\n[voice:sample.wav]\n"
        "ma=ma|0,500|0,0,0|V:500\nmi=mi|500,1000|0,0,0|V:1000\n", encoding="utf-8")
    props = ET.Element("PROPERTIES")
    ET.SubElement(props, "VALUE", name="assets.materialFolders", val=str(voice))
    ET.ElementTree(props).write(settings / "HachiShifterNext.settings", encoding="utf-8", xml_declaration=True)
    env = dict(os.environ, HACHI_TEST_SETTINGS_DIR=str(settings), TMP=str(root), TEMP=str(root),
               APPDATA=str(root), LOCALAPPDATA=str(root))
    redirect = dict(cwd=exe.parent, env=env, creationflags=subprocess.CREATE_NO_WINDOW)
    editor = proxy = finish_watch = None
    log = (root / "window.log").open("wb")
    try:
        startup = None
        if background:
            startup = subprocess.STARTUPINFO()
            startup.dwFlags |= subprocess.STARTF_USESHOWWINDOW
            startup.wShowWindow = 7  # SW_SHOWMINNOACTIVE
        editor = subprocess.Popen([str(exe)], stdout=log, stderr=log, startupinfo=startup, **redirect)
        deadline = time.monotonic() + 55
        while True:
            assert editor.poll() is None and time.monotonic() < deadline, "Editor did not register"
            sessions = list((root / "HachiShifter-MCP").glob("*/session.json"))
            if len(sessions) == 1:
                try:
                    session = json.loads(sessions[0].read_text(encoding="utf-8-sig"))["session_id"]
                    break
                except (OSError, KeyError, ValueError):
                    pass
            time.sleep(.1)
        if background:
            finish_watch = monitor_inactive_editor(editor, lambda: proxy)
        command = "--mcp-live-background" if background else "--mcp-live"
        proxy = subprocess.Popen([str(exe), command, "--session=" + session],
                                 stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=log,
                                 text=True, encoding="utf-8", **redirect)
        output = queue.Queue()

        def read():
            for line in proxy.stdout:
                output.put(line)

        threading.Thread(target=read, daemon=True).start()
        seq = 0

        def rpc(method, params):
            nonlocal seq
            seq += 1
            request = dict(jsonrpc="2.0", method=method, id=seq, params=params)
            if background:
                request["background"] = False  # the silent launcher must force this on
            proxy.stdin.write(json.dumps(request) + "\n")
            proxy.stdin.flush()
            response = json.loads(output.get(timeout=60))
            assert response["id"] == seq and "result" in response, response
            return response["result"]

        def decode(result):
            text = result["content"][0]["text"]
            assert not result.get("isError"), text
            try:
                return json.loads(text)
            except ValueError:
                return text

        def call(name, *, reject=None, **args):
            result = rpc("tools/call", dict(name=name, arguments=args))
            if reject:
                check(result.get("isError") and reject in result["content"][0]["text"],
                      name + " rejects " + reject + " " + result["content"][0]["text"][:100])
                return
            return decode(result)

        def edit(name, **args):
            return call(name, expected_revision=call("editor_status")["revision"], **args)

        def wait(job):
            if not isinstance(job, dict) or "job_id" not in job:
                return job
            deadline = time.monotonic() + 110
            while time.monotonic() < deadline:
                status = call("editor_job_status", job_id=job["job_id"])
                if status["state"] != "running":
                    assert status["state"] == "completed", status
                    return decode(status["result"])
                time.sleep(.1)
            raise TimeoutError("Import timed out")

        rpc("initialize", {})
        tools = {t["name"] for t in rpc("tools/list", {})["tools"]}
        check({"native_material_picker", "native_material_candidates", "native_material_action",
               "editor_review_material"} <= tools, "four picker tools published")
        check(call("editor_status")["session_id"] == session, "private session")
        if fixture:
            wait(edit("project_open", path=str(fixture)))
        else:
            tone(root / "source.wav", 220)
            wait(edit("import_audio", path=str(root / "source.wav")))
        status = call("editor_status")
        document = status["document_id"]
        notes = call("editor_query", scope="project")["notes"]
        check(bool(notes), "native test project has notes")
        note = notes[0]["id"]
        target = dict(document_id=document, note_id=note)
        edit("editor_select", note_ids=[note])
        previous = call("editor_selection")["notes"][0]
        rev = call("editor_status")["revision"]
        edit("native_material_picker", note_id=note, document_id="invalid", reject="STALE_DOCUMENT")
        edit("native_material_picker", **target, query="ma", browse_all=True, reject="Choose either")
        edit("editor_review_material", **target, material_audio_id="stale", material_region_id="stale",
             reject="STALE_BINDING")

        def poll(picker, expected):
            deadline = time.monotonic() + 45
            while time.monotonic() < deadline:
                result = call("native_material_candidates", **picker, limit=1)
                if result["state"] not in ("loading", "applying"):
                    assert result["state"] == expected, result
                    return result
                time.sleep(.06)
            raise TimeoutError(expected)

        def open_picker(**query):
            initial = edit("native_material_picker", **target, **query)
            picker = dict(document_id=document, picker_id=initial["picker_id"])
            return picker, poll(picker, "ready")

        if background:
            abandoned, _ = open_picker(query="ma")
        first, page = open_picker(browse_all=True)
        if background:
            call("native_material_candidates", **abandoned, reject="STALE_PICKER")
            check(page["background"] and not call("editor_status")["modal"], "silent search without modal picker")
        check(page["total"] == 2 and page["next_offset"] == 1, "first browse page")
        last = call("native_material_candidates", **first, offset=1, limit=1)
        check(len(last["candidates"]) == 1 and last["next_offset"] is None, "last browse page")
        old = page["candidates"][0]["candidate_id"]
        edit("native_material_action", **first, action="close")
        poll(first, "closed")
        check(call("editor_status")["revision"] == rev, "closing leaves project unchanged")

        picker, page = open_picker(query="mi")
        check(page["total"] == 1 and page["candidates"][0]["alias"] == "mi", "alternate alias projected")
        candidate = page["candidates"][0]
        check((candidate["source_start"], candidate["source_end"]) == (.5, 1.), "exact recording interval")
        call("native_material_candidates", **first, reject="STALE_PICKER")
        edit("native_material_action", **picker, action="choose", candidate_id=old, reject="STALE_CANDIDATE")
        choice = dict(picker, candidate_id=candidate["candidate_id"])
        # Cross the standard JUCE callout foreground-loss timer before acting.
        time.sleep(.7)
        check(poll(picker, "ready")["candidates"][0]["candidate_id"] == candidate["candidate_id"],
              "idle live picker preserved the candidate token")
        call("native_material_action", **choice, expected_revision=rev + 1, action="choose", reject="STALE_REVISION")
        preview = edit("native_material_action", **choice, action="audition")
        check(preview["state"] == "preview_started" and call("editor_status")["revision"] == rev,
              "source audition accepted without project writes")
        result = edit("native_material_action", **choice, action="choose")
        check(result["state"] == "applying" and not result["committed"], "choice accepted asynchronously")
        commit = poll(picker, "committed")
        check(commit["committed"] and commit["revision"] > rev, "manual replacement committed")
        updated = call("editor_query", scope="project")["notes"]
        bound = next(n for n in updated if n["id"] == note)
        check(bound["material_audio_id"] == "voice" and bound["material_region_id"] == "mi",
              "verified selected region binding")
        edit("undo")
        undone = next(n for n in call("editor_query", scope="project")["notes"] if n["id"] == note)
        check(all(undone.get(k, "") == previous.get(k, "") for k in ("material_audio_id", "material_region_id")),
              "undo restored original binding")
        edit("redo")
        edit("editor_select", note_ids=[note])
        default, result = open_picker()
        check(result["query"] == "mi" and result["candidates"][0]["alias"] == "mi",
              "reopened picker prefers the verified binding")
        edit("native_material_action", **default, action="close")
        if background:
            edit("editor_review_material", **target, material_audio_id="voice", material_region_id="mi",
                 reject="FOREGROUND_REQUIRED")
            check(not call("editor_status")["modal"], "background requests did not enter modal state")
            time.sleep(.3)
            violations = finish_watch()
            finish_watch = None
            assert not violations, violations
            check(True, "test editor remained minimized without activation or popups")
        else:
            review = edit("editor_review_material", **target, material_audio_id="voice", material_region_id="mi")
            check(review["state"] == "review_requested" and not review["committed"], "manual review only")
        (root / "report.json").write_text(json.dumps(dict(ok=True, checks=checks), indent=2), encoding="utf-8")
        print("PASS total", len(checks), flush=True)
    finally:
        if finish_watch:
            finish_watch()
        for process in (proxy, editor):
            if process and process.poll() is None:
                process.terminate()
                process.wait(timeout=12)
        log.close()


if __name__ == "__main__":
    argv = [arg for arg in sys.argv[1:] if arg != "--background"]
    run(Path(argv[0]).resolve(), Path(argv[1]).resolve(),
        Path(argv[2]).resolve() if len(argv) > 2 else None, background="--background" in sys.argv)
