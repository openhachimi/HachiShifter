"""End-to-end bridge fixture, launched by the editor's real plugin launcher.
Uses an existing IndexTTS WAV, exercises replay and malformed/session requests.
"""
import hashlib
import json
from pathlib import Path
import time
import uuid
from unittest.mock import patch
from hachi_bridge import HachiBridge, atomic_json

client = HachiBridge.from_arguments()
source = Path(__file__).with_name("fixture.wav")
messages = []


def wait_for_file(path):
    for _ in range(300):
        if path.is_file():
            return
        time.sleep(.025)
    raise TimeoutError(str(path))

def receipt(request_id):
    path = client.directory / "responses" / (request_id + ".json")
    wait_for_file(path)
    return json.loads(path.read_text(encoding="utf-8-sig"))


def submit_with_blocked_receipt():
    request_id = uuid.uuid4()
    response = client.directory / "responses" / (request_id.hex + ".json")
    response.mkdir()
    (response / "busy").touch()
    with patch("hachi_bridge.uuid.uuid4", return_value=request_id):
        assert client.submit(source, messages.append) == request_id.hex
    return request_id.hex


def release_receipt(request_id):
    response = client.directory / "responses" / (request_id + ".json")
    (response / "busy").unlink()
    response.rmdir()
    return receipt(request_id)


def rejected_request(session, name):
    request_id = uuid.uuid4().hex
    atomic_json(client.directory / "requests" / (request_id + ".json"),
                {"schema": 1, "project_session": session, "filename": name})
    assert not receipt(request_id)["ok"]


try:
    target = client.directory.parent.parent / "无中生有"
    target.mkdir(exist_ok=True)
    bad_manifest = target / "otto.ini"
    bad_manifest.touch(exist_ok=False)
    failed = submit_with_blocked_receipt()
    # The editor finishes multiple separate polls while this receipt is unavailable.
    rejected_request("wrong-project", source.name)
    rejected_request("wrong-project", source.name)
    assert not list(target.glob("*.wav")), "Registration failed but left a copied WAV"
    bad_manifest.unlink()

    first = submit_with_blocked_receipt()
    wait_for_file(target / source.name)
    second = client.submit(source, messages.append)
    second_result = receipt(second)
    rejected_request(client.session, "../../outside.wav")
    first_result = release_receipt(first)
    failed_result = release_receipt(failed)
    assert not failed_result["ok"] and failed_result["error"]
    assert Path(first_result["file"]) == target / source.name
    assert len(list(target.glob("*.wav"))) == 2, "Retried receipt imported the same WAV again"
    results = [first_result, second_result]
    expected = hashlib.sha256(source.read_bytes()).hexdigest()
    assert all(r["ok"] and hashlib.sha256(Path(r["file"]).read_bytes()).hexdigest() == expected for r in results)
    assert results[0]["file"] != results[1]["file"]
    client.poll()
    # Replay must not create a third copy.
    atomic_json(client.directory / "requests" / (first + ".json"),
                {"schema": 1, "project_session": client.session, "filename": source.name})
    rejected_request("wrong-project", source.name)
    atomic_json(client.directory / "worker-done.json", {"ok": True, "messages": messages})
except Exception as exc:
    atomic_json(client.directory / "worker-done.json", {"ok": False, "error": repr(exc)})
for _ in range(500):
    if (client.directory / "worker-stop").exists():
        break
    time.sleep(.03)
