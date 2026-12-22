"""Exercise all seven material tools on a disposable copy of a single-recording HJPX.

Usage: python mcp_material_smoke.py editor.exe empty-test-folder tuned.hjpx
The fixture must contain at least two selected-capable notes on its first native
track. No user session, settings, original recording or project is modified.
"""
import base64
import hashlib
import json
import os
from pathlib import Path
import queue
import re
import subprocess
import sys
import threading
import time
import wave


EXE, ROOT, SOURCE = [Path(arg).resolve(strict=True) if i != 1 else Path(arg).resolve()
                     for i, arg in enumerate(sys.argv[1:])]
ROOT.mkdir(parents=True, exist_ok=True)
if any(ROOT.iterdir()):
    raise RuntimeError("Provide a new or empty test directory")
TMP = ROOT / "temp"
TMP.mkdir()
SETTINGS = ROOT / "settings"
SETTINGS.mkdir()
ENV = dict(os.environ, TEMP=str(TMP), TMP=str(TMP), HACHI_TEST_SETTINGS_DIR=str(SETTINGS),
           APPDATA=str(ROOT), LOCALAPPDATA=str(ROOT), HACHI_MCP_TRACE="1")
REGISTRY = TMP / "HachiShifter-MCP"
SAMPLE = ROOT / "recording.wav"
PROJECT = ROOT / "fixture.hjpx"
checks = []


def check(condition, label):
    if not condition:
        raise AssertionError(label)
    print("PASS", label, flush=True)
    checks.append(label)


def copy_fixture():
    # Rebind the one absolute WAV in the little JUCE ValueTree fixture to a
    # local COPY. The compressed integer counts marker, string and terminator.
    data = SOURCE.read_bytes()
    matches = list(re.finditer(br"sourceFile\0(?:\x01.|\x02..)\x05([^\0]+\.wav)\0", data, re.I | re.S))
    if len(matches) != 1:
        raise ValueError("Expected a one-recording WAV project")
    match = matches[0]
    path = Path(match[1].decode("utf-8"))
    if not path.is_absolute() or not path.is_file():
        raise ValueError("Fixture must reference a readable local WAV")
    SAMPLE.write_bytes(path.read_bytes())
    field = b"\x05" + str(SAMPLE).encode("utf-8") + b"\0"
    width = 1 if len(field) < 256 else 2
    prefix = b"sourceFile\0" + bytes([width]) + len(field).to_bytes(width, "little")
    PROJECT.write_bytes(data[:match.start()] + prefix + field + data[match.end():])


def start(*params, **opts):
    return subprocess.Popen([str(EXE), *params], cwd=EXE.parent, env=ENV,
                            creationflags=subprocess.CREATE_NO_WINDOW, **opts)


def session(window):
    deadline = time.monotonic() + 75
    while time.monotonic() < deadline:
        if window.poll() is not None:
            raise RuntimeError(f"Editor exited with status {window.returncode}")
        for file in REGISTRY.glob("*/session.json"):
            try:
                meta = json.loads(file.read_text(encoding="utf-8-sig"))
                if (Path(meta["executable"]).resolve() == EXE and meta["session_id"] == file.parent.name
                        and abs(time.time() * 1000 - meta["heartbeat_ms"]) < 15000):
                    return meta["session_id"]
            except (OSError, KeyError, ValueError):
                pass
        time.sleep(.1)
    raise TimeoutError("No editor in isolated registry")


class Error(RuntimeError):
    """A real tool error, including async job failure."""


class Client:
    def __init__(self, process):
        self.process = process
        self.seq = 0
        self.replies = queue.Queue()
        threading.Thread(target=self.read, daemon=True).start()

    def read(self):
        for raw in self.process.stdout:
            self.replies.put(raw)

    def rpc(self, method, params=None):
        self.seq += 1
        packet = dict(jsonrpc="2.0", id=self.seq, method=method, params=params or {})
        self.process.stdin.write(json.dumps(packet, ensure_ascii=False) + "\n")
        self.process.stdin.flush()
        reply = json.loads(self.replies.get(timeout=45))
        assert reply.get("id") == self.seq and "result" in reply, reply
        return reply["result"]

    @staticmethod
    def unwrap(result):
        text = result["content"][0]["text"]
        if result.get("isError"):
            raise Error(text)
        try:
            return json.loads(text)
        except ValueError:
            return text

    def call(self, name, /, **kwargs):
        value = self.unwrap(self.rpc("tools/call", dict(name=name, arguments=kwargs)))
        if name == "editor_job_status" or not isinstance(value, dict) or not value.get("job_id"):
            return value
        deadline = time.monotonic() + 150
        while time.monotonic() < deadline:
            job = self.call("editor_job_status", job_id=value["job_id"])
            if job["state"] != "running":
                return self.unwrap(job["result"])
            time.sleep(.08)
        raise TimeoutError(name)

    def edit(self, name, /, **kwargs):
        status = self.call("editor_status")
        kwargs.setdefault("expected_revision", status["revision"])
        if name.startswith("material_"):
            kwargs.setdefault("document_id", status["document_id"])
        return self.call(name, **kwargs)

    def reject(self, name, contains, /, **kwargs):
        try:
            self.edit(name, **kwargs)
        except Error as error:
            check(contains in str(error), f"{name} refuses {contains}")
            return
        raise AssertionError(f"{name} should have rejected {kwargs}")


def check_wav(client, reply):
    file = Path(reply["wav"]).resolve()
    check(file.is_relative_to(TMP) and file.parent != TMP, "preview is in a private temporary folder")
    with wave.open(str(file)) as pcm:
        n = pcm.getnframes()
        check(n > 0 and any(pcm.readframes(n)), "preview contains non-silent PCM")
    raw = client.call("read_file", path=str(file), max_bytes=32)
    check(base64.b64decode(raw["base64"]) == file.read_bytes()[:32], "MCP can read the exported WAV")


def run(client, sid):
    client.rpc("initialize")
    expected = {"material_listen", "material_annotation_preview", "material_annotation_commit",
                "material_collection_save", "material_collection_list", "material_collection_place",
                "material_collection_audition"}
    check(expected <= {t["name"] for t in client.rpc("tools/list")["tools"]}, "all seven tools advertised")
    check(client.call("editor_status")["session_id"] == sid, "exact isolated session")
    client.edit("project_open", path=str(PROJECT))
    track = client.call("project_snapshot")["tracks"][0]
    note_ids = [n["id"] for n in track["clips"][0]["notes"]]
    check(len(note_ids) == 2, "two editable notes")
    client.edit("editor_select", track_id=track["id"], note_ids=[note_ids[0]])
    client.reject("material_listen", "STALE_DOCUMENT", note_id=note_ids[0], document_id="expired")
    client.reject("material_listen", "STALE_REVISION", note_id=note_ids[0], expected_revision=0)
    client.reject("material_listen", "exactly this one", note_id=note_ids[1])
    client.reject("material_listen", "30 seconds", note_id=note_ids[0], from_seconds=0., to_seconds=31.)
    heard = client.edit("material_listen", note_id=note_ids[0])
    original = SAMPLE.read_bytes()
    check(heard["source_sha256"] == hashlib.sha256(original).hexdigest(), "listen uses the copied physical source")
    check_wav(client, heard)
    begin, end = heard["from_seconds"], heard["to_seconds"]
    check(0. <= begin < end <= heard["duration_seconds"] and end - begin <= 30., "bounded original interval")
    regions = [{"label": "ma", "start": begin, "end": (begin + end) / 2},
               {"label": "mi", "start": (begin + end) / 2, "end": end}]
    key = heard["listen_id"]
    client.reject("material_annotation_preview", "STALE_LISTEN", listen_id="expired", regions=regions)
    client.reject("material_annotation_preview", "outside", listen_id=key, regions=[dict(regions[0], end=end+.2)])
    client.reject("material_collection_save", "Approval", kind="raw", confirmed=False, listen_id=key)
    raw = client.edit("material_collection_save", kind="raw", listen_id=key, name="Raw", managed=False, confirmed=True)
    check(raw["storage"] == "reference" and raw["notes"] == 1, "original range reference")
    seg = client.edit("material_collection_save", kind="segmented", listen_id=key, regions=regions,
                      name="分段", tags="check", confirmed=True)
    check(seg["storage"] == "managed" and seg["notes"] == 2, "managed segments")
    client.reject("material_collection_save", "ordered", kind="segmented", listen_id=key,
                  regions=list(reversed(regions)), confirmed=True)
    draft = client.edit("material_annotation_preview", listen_id=key, regions=regions)
    check(not draft["committed"] and not list(SETTINGS.rglob("otto.ini")), "preview does not publish")
    client.reject("material_annotation_commit", "Approval", confirmed=False, draft_id=draft["draft_id"])
    client.reject("material_annotation_commit", "STALE_DRAFT", confirmed=True, draft_id="other")
    published = client.edit("material_annotation_commit", confirmed=True, draft_id=draft["draft_id"])
    managed = Path(published["managed_file"]).resolve()
    check(published["registered"] and published["committed"] and published["regions"] == 2
          and managed.is_relative_to(SETTINGS) and managed.read_bytes() == original, "new managed variant registered")
    check((managed.parents[1] / "otto.ini").is_file() and not (ROOT / "otto.ini").exists()
          and SAMPLE.read_bytes() == original, "no changes beside or inside the recording")
    client.reject("material_annotation_commit", "STALE_DRAFT", confirmed=True, draft_id=draft["draft_id"])
    client.edit("editor_select", track_id=track["id"], note_ids=note_ids)
    tuned = client.edit("material_collection_save", kind="performance", name="Tuned", tags="check", confirmed=True)
    check(tuned["notes"] == 2 and tuned["storage"] == "managed", "saved tuned selection")
    page = client.call("material_collection_list", query="check", limit=1)
    check(page["total"] == 2 and len(page["items"]) == 1 and page["next_offset"] == 1, "search and pagination")
    before = client.call("editor_status")["revision"]
    audition = client.edit("material_collection_audition", collection_id=tuned["collection_id"])
    check_wav(client, audition)
    check(not audition["committed"] and client.call("editor_status")["revision"] == before,
          "offline rendering makes no live edit")
    placed = client.edit("material_collection_place", collection_id=tuned["collection_id"],
                         track_id=track["id"], at_seconds=3.)
    inserted = client.call("project_snapshot")["tracks"][0]["clips"]
    check(len(inserted) == 2 and placed["clip_id"] == inserted[1]["id"]
          and inserted[1]["notes"][0]["id"] not in note_ids, "placement has fresh identities")
    client.edit("undo")
    check(len(client.call("project_snapshot")["tracks"][0]["clips"]) == 1, "one undo reverts placement")
    client.edit("editor_select", track_id=track["id"], note_ids=[note_ids[0]])
    heard = client.edit("material_listen", note_id=note_ids[0])
    draft = client.edit("material_annotation_preview", listen_id=heard["listen_id"], regions=regions)
    try:
        SAMPLE.write_bytes(original + b"modified")
        client.reject("material_annotation_commit", "STALE_SOURCE", confirmed=True, draft_id=draft["draft_id"])
        client.reject("material_collection_place", "Missing or modified", collection_id=raw["collection_id"],
                      track_id=track["id"], at_seconds=3.)
    finally:
        SAMPLE.write_bytes(original)
    check(len(client.call("project_snapshot")["tracks"][0]["clips"]) == 1, "modified source rejected without edits")
    (ROOT / "report.json").write_text(json.dumps({"ok": True, "checks": checks}, indent=2), encoding="utf-8")
    print("TOTAL", len(checks), flush=True)


copy_fixture()
with (ROOT / "editor.log").open("w", encoding="utf-8") as log:
    editor = start(stdout=log, stderr=log)
    try:
        sid = session(editor)
        proxy = start("--mcp-live", "--session=" + sid, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                      stderr=log, text=True, encoding="utf-8")
        try:
            run(Client(proxy), sid)
        finally:
            if proxy.poll() is None:
                proxy.terminate()
            proxy.wait(timeout=20)
    finally:
        if editor.poll() is None:
            editor.terminate()
        editor.wait(timeout=20)
