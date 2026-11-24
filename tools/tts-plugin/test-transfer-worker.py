"""End-to-end bridge fixture, launched by the editor's real plugin launcher.
Uses an existing IndexTTS WAV, exercises replay and malformed/session requests.
"""
import hashlib
import json
from pathlib import Path
import time
import uuid
from hachi_bridge import HachiBridge, atomic_json

client = HachiBridge.from_arguments()
source = Path(__file__).with_name("fixture.wav")
messages = []


def wait(path):
    for _ in range(300):
        if path.exists():
            return json.loads(path.read_text(encoding="utf-8-sig"))
        time.sleep(.025)
    raise TimeoutError(str(path))


try:
    ids = [client.submit(source, messages.append) for _ in range(2)]
    results = [wait(client.directory / "responses" / (i + ".json")) for i in ids]
    expected = hashlib.sha256(source.read_bytes()).hexdigest()
    assert all(r["ok"] and hashlib.sha256(Path(r["file"]).read_bytes()).hexdigest() == expected for r in results)
    assert results[0]["file"] != results[1]["file"]
    client.poll()
    # Replay must not create a third copy.
    atomic_json(client.directory / "requests" / (ids[0] + ".json"),
                {"schema": 1, "project_session": client.session, "filename": source.name})
    for session, name in (("wrong-project", source.name), (client.session, "../../outside.wav")):
        request_id = uuid.uuid4().hex
        atomic_json(client.directory / "requests" / (request_id + ".json"),
                    {"schema": 1, "project_session": session, "filename": name})
        assert not wait(client.directory / "responses" / (request_id + ".json"))["ok"]
    atomic_json(client.directory / "worker-done.json", {"ok": True, "messages": messages})
except Exception as exc:
    atomic_json(client.directory / "worker-done.json", {"ok": False, "error": repr(exc)})
for _ in range(500):
    if (client.directory / "worker-stop").exists():
        break
    time.sleep(.03)
