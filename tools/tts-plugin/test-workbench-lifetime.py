"""Windows regression for the editor-owned TTS workbench and its worker.

Run with Python 3.9+: python test-workbench-lifetime.py EDITOR.exe NEW_OUTPUT_DIR
Exercises the editor's real plugin launcher and WAV receipt/project-switch smoke.
"""
import argparse
import ctypes
from ctypes import wintypes
import json
import os
from pathlib import Path
import runpy
import shutil
import subprocess
import sys
import time
import wave


def wait_until(predicate, seconds):
    deadline = time.monotonic() + seconds
    while time.monotonic() < deadline:
        result = predicate()
        if result:
            return result
        time.sleep(.025)
    raise TimeoutError("Timed out waiting for " + predicate.__name__)


def workbench():
    from hachi_bridge import HachiBridge, atomic_json

    session = HachiBridge.from_arguments().directory
    # Both processes deliberately stay alive after the transfer session retires.
    # A bounded sleep lets the fixture recover even if its test driver is killed.
    with subprocess.Popen([sys.executable, "-c", "import time; time.sleep(60)"],
                          creationflags=subprocess.CREATE_NO_WINDOW) as worker:
        try:
            atomic_json(session / "processes.json", [os.getpid(), worker.pid])
            wait_until(lambda: (session.parent.parent / "run-transfer").is_file(), 20)
            fixture = Path(__file__).with_name("test-transfer-worker.py")
            runpy.run_path(str(fixture), run_name="__main__")
            time.sleep(30)
        finally:
            worker.terminate()


class ProcessHandle:
    """Hold a process handle so PID recycling cannot change the test target."""
    def __init__(self, pid):
        kernel = ctypes.WinDLL("kernel32", use_last_error=True)
        kernel.OpenProcess.argtypes = (wintypes.DWORD, wintypes.BOOL, wintypes.DWORD)
        kernel.OpenProcess.restype = wintypes.HANDLE
        kernel.WaitForSingleObject.argtypes = (wintypes.HANDLE, wintypes.DWORD)
        kernel.TerminateProcess.argtypes = (wintypes.HANDLE, wintypes.UINT)
        kernel.CloseHandle.argtypes = (wintypes.HANDLE,)
        self.kernel = kernel
        self.handle = kernel.OpenProcess(0x00100000 | 0x0001, False, pid)  # synchronize, terminate
        if not self.handle:
            raise ctypes.WinError(ctypes.get_last_error())

    def running(self):
        result = self.kernel.WaitForSingleObject(self.handle, 0)
        if result not in (0, 258):
            raise ctypes.WinError(ctypes.get_last_error())
        return result == 258

    def close(self):
        try:
            if self.running():
                self.kernel.TerminateProcess(self.handle, 1)
                self.kernel.WaitForSingleObject(self.handle, 2000)
        finally:
            self.kernel.CloseHandle(self.handle)


def launch_editor(executable, python, script, folder):
    folder.mkdir()
    manifest = folder / "manifest.json"
    manifest.write_text(json.dumps({"schema": 1, "protocol": "hachi-tts-files-v1",
                                    "executable": str(python), "script": str(script)}), encoding="utf8")
    settings = folder / "settings"
    settings.mkdir()
    with (folder / "editor.log").open("wb") as log:
        return subprocess.Popen([str(executable), "--smoke-tts-plugin", str(folder), str(manifest)],
                                env={**os.environ, "HACHI_TEST_SETTINGS_DIR": str(settings)},
                                stdout=log, stderr=log, creationflags=subprocess.CREATE_NO_WINDOW)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("editor", type=Path)
    parser.add_argument("output", type=Path, help="New directory for test projects and session logs")
    args = parser.parse_args()
    if os.name != "nt" or not args.editor.is_file():
        parser.error("Requires a Windows editor executable")
    root = args.output.resolve()
    root.mkdir(parents=True)
    # Exercise quoting in the real launcher, including non-ASCII paths.
    script = root / "拼音 工作台.py"
    shutil.copyfile(__file__, script)
    for name in ["hachi_bridge.py", "test-transfer-worker.py"]:
        shutil.copyfile(Path(__file__).with_name(name), root / name)
    with wave.open(str(root / "fixture.wav"), "wb") as audio:
        audio.setparams((1, 2, 22050, 0, "NONE", "not compressed"))
        audio.writeframes(b"\x00\x10" * 2205)

    python = Path(sys.base_prefix) / "python.exe"
    if not python.is_file():
        python = Path(sys.executable)
    directories = [root / "normal", root / "crash"]
    editors, handles, pairs = [], [], []
    with subprocess.Popen([str(python), "-c", "import time; time.sleep(60)"],
                          creationflags=subprocess.CREATE_NO_WINDOW) as standalone:
        try:
            for folder in directories:
                editors.append(launch_editor(args.editor.resolve(), python, script, folder))
            for folder in directories:
                record = wait_until(lambda: next(folder.glob("sessions/*/processes.json"), None), 7)
                pair = []
                for pid in json.loads(record.read_text(encoding="utf8")):
                    process = ProcessHandle(pid)
                    handles.append(process)
                    pair.append(process)
                pairs.append(pair)

            (directories[0] / "run-transfer").touch()
            checks = {}
            checks["real WAV transfer, replay, project switch and normal exit"] = editors[0].wait(15) == 0
            # Check each independently so failures on the old editor remain actionable.
            for process in pairs[0]:
                process.kernel.WaitForSingleObject(process.handle, 1000)
            checks["normal exit closes the retired workbench and its child"] = all(not p.running() for p in pairs[0])
            checks["second editor, workbench and child still running"] = editors[1].poll() is None and all(p.running() for p in pairs[1])
            checks["independently started process survives normal exit"] = standalone.poll() is None
            editors[1].kill()
            editors[1].wait(5)
            for process in pairs[1]:
                process.kernel.WaitForSingleObject(process.handle, 1000)
            checks["abrupt editor exit closes its workbench and child"] = all(not p.running() for p in pairs[1])
            checks["independently started process survives both exits"] = standalone.poll() is None
            for description, passed in checks.items():
                print(f"{'PASS' if passed else 'FAIL'}  {description}")
            return 0 if all(checks.values()) else 1
        finally:
            for editor in editors:
                if editor.poll() is None:
                    editor.kill()
                editor.wait()
            for process in handles:
                process.close()
            standalone.terminate()


if __name__ == "__main__":
    if "--hachi-session" in sys.argv:
        workbench()
    else:
        sys.exit(main())

