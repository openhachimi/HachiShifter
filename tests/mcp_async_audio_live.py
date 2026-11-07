"""Exercise async audio jobs and in-flight WAV cancellation in a private editor."""

import json
import math
import os
import pathlib
import queue
import struct
import subprocess
import sys
import time
import wave


EXE = pathlib.Path(sys.argv[1]).resolve()
WORK = pathlib.Path(sys.argv[2]).resolve()
WORK.mkdir(parents=True, exist_ok=True)
REGISTRY = pathlib.Path(os.environ["TEMP"]) / "HachiShifter-MCP"
owned = []
clients = []
checks = []


def check(message, value):
    assert value, message
    checks.append(message)
    print("PASS", message, flush=True)


def live_sessions():
    found = {}
    for path in REGISTRY.glob("*/session.json"):
        try:
            session = json.loads(path.read_text(encoding="utf-8-sig"))
            if time.time() * 1000 - session["heartbeat_ms"] < 15000:
                found[session["session_id"]] = session
        except (OSError, ValueError, KeyError):
            pass
    return found


class Client:
    def __init__(self, session):
        self.process = subprocess.Popen(
            [str(EXE), "--mcp-live", "--session=" + session],
            stdin=subprocess.PIPE,
            stdout=subprocess.PIPE,
            stderr=subprocess.DEVNULL,
            text=True,
            encoding="utf-8",
            creationflags=subprocess.CREATE_NO_WINDOW,
        )
        self.lines = queue.Queue()
        self.sequence = 0
        clients.append(self)

        def read_lines():
            for line in self.process.stdout:
                self.lines.put(line)

        import threading

        threading.Thread(target=read_lines, daemon=True).start()

    def rpc(self, method, params=None):
        self.sequence += 1
        request = {"jsonrpc": "2.0", "id": self.sequence, "method": method}
        if params is not None:
            request["params"] = params
        self.process.stdin.write(json.dumps(request, ensure_ascii=False) + "\n")
        self.process.stdin.flush()
        return json.loads(self.lines.get(timeout=45))

    def raw(self, name, arguments=None):
        response = self.rpc(
            "tools/call", {"name": name, "arguments": arguments or {}}
        )
        assert "result" in response, response
        return response["result"]

    def call(self, name, arguments=None):
        response = self.raw(name, arguments)
        if response.get("isError"):
            raise AssertionError((name, response))
        text = response["content"][0]["text"]
        try:
            return json.loads(text)
        except ValueError:
            return text

    def status(self):
        return self.call("editor_status")

    def edit(self, name, arguments=None):
        args = dict(arguments or {})
        args["expected_revision"] = self.status()["revision"]
        return self.call(name, args)

    def wait(self, accepted, timeout=90):
        assert isinstance(accepted, dict) and "job_id" in accepted, accepted
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline:
            job = self.call("editor_job_status", {"job_id": accepted["job_id"]})
            if job["state"] != "running":
                if job["state"] != "completed" or job["result"].get("isError"):
                    raise AssertionError(job)
                body = job["result"]["content"][0]["text"]
                try:
                    return json.loads(body)
                except ValueError:
                    return body
            time.sleep(0.05)
        raise AssertionError("Job timed out: " + str(accepted))


def launch_window():
    previous = set(live_sessions())
    log = open(WORK / "editor.log", "w", encoding="utf-8")
    process = subprocess.Popen(
        [str(EXE)],
        stdout=log,
        stderr=log,
        creationflags=subprocess.CREATE_NO_WINDOW,
        env=dict(
            os.environ,
            HACHI_MCP_TRACE="1",
            HACHI_TEST_SETTINGS_DIR="HachiShifterNext-mcp-async-" + str(os.getpid()),
            HACHISHIFTER_MCP_ROOTS=str(WORK),
        ),
    )
    owned.append((process, log))
    deadline = time.monotonic() + 50
    while time.monotonic() < deadline:
        new = set(live_sessions()) - previous
        if new:
            return new.pop()
        if process.poll() is not None:
            raise AssertionError("Editor exited: " + str(process.returncode))
        time.sleep(0.1)
    raise AssertionError("Editor did not publish a private MCP session")


try:
    session = launch_window()
    client = Client(session)
    client.rpc("initialize", {})

    source = WORK / "short-source.wav"
    sample_rate = 22050
    with wave.open(str(source), "wb") as output:
        output.setparams((1, 2, sample_rate, 0, "NONE", "not compressed"))
        frames = bytearray()
        for index in range(sample_rate):
            value = int(5000 * math.sin(index * 2 * math.pi * 220 / sample_rate))
            frames.extend(struct.pack("<h", value))
        output.writeframes(frames)

    imported = client.edit("import_audio", {"path": str(source)})
    client.wait(imported)
    clip = client.call("project_snapshot")["tracks"][0]["clips"][0]

    started = time.monotonic()
    prepare = client.edit("render_prepare")
    check(
        "render_prepare returns a job promptly",
        "job_id" in prepare and time.monotonic() - started < 2.0,
    )
    client.wait(prepare)

    started = time.monotonic()
    play = client.edit("transport_play", {"position_seconds": 0})
    check(
        "transport_play returns a job promptly",
        "job_id" in play and time.monotonic() - started < 2.0,
    )
    client.wait(play)
    client.call("transport_stop")
    check("transport_play job settles and transport_stop is responsive", not client.status()["playing"])

    # The short source is moved far out on the timeline to keep offline mixing
    # busy long enough to cancel after the temporary WAV writer has started.
    client.edit("move_clip", {"clip_id": clip["id"], "start_seconds": 600})
    target = WORK / "cancelled.wav"
    accepted = client.edit("export_wav", {"path": str(target)})
    check("export_wav returns a job promptly", "job_id" in accepted)

    temporary = None
    deadline = time.monotonic() + 30
    while time.monotonic() < deadline:
        if not client.status()["rendering"]:
            candidates = [
                path
                for path in WORK.glob(target.stem + "_temp*" + target.suffix)
                if path != target and path.is_file()
            ]
            if candidates:
                temporary = candidates[0]
                break
        time.sleep(0.05)
    check("WAV temporary output exists before cancellation", temporary is not None)
    cancelled = client.call("editor_cancel_job", {"job_id": accepted["job_id"]})
    deadline = time.monotonic() + 15
    while cancelled["state"] == "running" and time.monotonic() < deadline:
        time.sleep(0.05)
        cancelled = client.call("editor_job_status", {"job_id": accepted["job_id"]})
    check("in-flight export cancellation is accepted", cancelled["state"] == "cancelled")
    check("cancelled export does not publish a partial WAV", not target.exists())
    check("cancelled export removes its temporary WAV", not temporary.exists())

    (WORK / "report.json").write_text(
        json.dumps({"ok": True, "checks": checks}, ensure_ascii=False, indent=2),
        encoding="utf-8",
    )
    print("TOTAL", len(checks), flush=True)
finally:
    for client in clients:
        if client.process.poll() is None:
            client.process.terminate()
    for process, log in owned:
        if process.poll() is None:
            process.terminate()
        process.wait(15)
        log.close()
