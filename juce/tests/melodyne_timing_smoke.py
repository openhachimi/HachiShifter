"""Generate an owned MPD with independently known timing, then exercise the importer.

Usage: python melodyne_timing_smoke.py EXE OUTPUT_DIRECTORY
The binary graph/container layout follows the Melodyne importer, while expected
alignment values are independently asserted by --smoke-melodyne-timing.
"""
from pathlib import Path
import math
import hashlib
import json
import os
import struct
import subprocess
import sys
import wave


def fixture(folder: Path) -> Path:
    folder.mkdir(parents=True, exist_ok=True)
    media = folder / "source.wav"
    with wave.open(str(media), "wb") as wav:
        wav.setparams((1, 2, 48000, 0, "NONE", "not compressed"))
        wav.writeframes(b"".join(struct.pack("<h", round(6000 * math.sin(i * 2 * math.pi * 261.625565 / 48000)))
                                for i in range(3 * 48000)))
    u32 = lambda value: struct.pack("<I", value)
    objects = []

    def obj(name, fields=(), custom=None):
        objects.append((name, list(fields), custom))
        return len(objects) - 1

    def ref(key, value):
        return key, 0x85E, struct.pack("<II", value, 0)

    def num(key, value):
        return key, 0x864, struct.pack("<d", value)

    def seq(values):
        return obj("GNList", custom=bytes(25) + u32(len(values)) + b"".join(map(u32, values)))

    def string(value):
        data = value.encode("utf-8")
        return obj("GNString", custom=u32(0) + bytes(12) + u32(len(data)) + bytes(4) + data)

    path = obj("MUFilePath", [ref("posixPath", string(str(media.resolve())))])
    source = obj("MUAudioFileSource", [ref("filePath", path), num("sampleRate", 48000)])
    description = obj("MUDescription", [ref("audioSource", source)])
    source_element = obj("MUSourceElement", [ref("audioSourceDescription", description)])
    points = seq([obj("MUPitchPoint", [num("timeSliceIndex", i), num("pitchCent", 6000),
                                     num("pitchWithoutVibrato", 6000)]) for i in range(150)])
    item = obj("MUItem", [num("startSampleIndex", 14400), num("pitchCenter", 6000), ref("propertyPoints", points)])
    source_component = obj("MUSourceComponent", [ref("audioSourceItem", item), ref("audioSourceElement", source_element)])
    component = obj("MUComponent", [ref("audioSourceComponent", source_component)])
    mapping = obj("MULinearDataPointFunction", [ref("points", seq([
        obj("MUPoint", [num("x", x), num("y", y)]) for x, y in [(0, .2), (.5, .4), (1, 1.2)]]))])
    elements = []
    for i, anchor in enumerate([0, .5, 1, -.1, 1.5, float("nan"), None, .25, .25]):
        fields = [ref("principalAudioComponent", component), num("startTime", i), num("duration", 1),
                  num("pitchCenter", 6000), num("attackDuration", .8),
                  num("sourceTimeForElementTimeFunctionAttackSlope", 1.7)]
        if i < 7:
            fields.append(ref("sourceTimeForElementTimeFunction", mapping))
        if anchor is not None:
            fields.append(num("anchorPoint", anchor))
        elements.append(obj("MUElement", fields))
    track = obj("MUTrack", [ref("elements", seq(elements)), ref("title", string("Timing fixture"))])
    obj("MUPerformance", [ref("rootTrack", track), ref("audioSources", seq([source]))])
    keys = list(dict.fromkeys(key for _, fields, _ in objects for key, _, _ in fields))
    schemas = list(dict.fromkeys((name, tuple((k, t) for k, t, _ in fields)) for name, fields, _ in objects))
    graph = u32(len(keys)) + b"".join(u32(len(k)) + k.encode() for k in keys) + u32(len(schemas))
    for name, fields in schemas:
        graph += u32(len(name)) + name.encode() + u32(1) + u32(len(fields))
        for key, kind in fields:
            graph += u32(keys.index(key)) + u32(1) + u32(kind) + b"\0"
    graph += u32(len(objects))
    graph += b"".join(u32(schemas.index((name, tuple((k, t) for k, t, _ in fields)))) for name, fields, _ in objects)
    graph += u32(len(objects)) + b"".join(map(u32, range(len(objects))))
    for name, fields, custom in objects:
        data = b"".join(value for _, _, value in fields)
        body = custom if custom is not None else u32(len(data)) + data
        graph += u32(len(body)) + body
    name = b"melodyne.graph"
    container = b"GNBCFA\0\0" + u32(len(name)) + u32(0) + name
    container += bytes(-len(container) % 8)
    container += struct.pack("<Q", len(graph)) + graph
    project = folder / "timing.mpd"
    project.write_bytes(container)
    return project


if __name__ == "__main__":
    exe, output = Path(sys.argv[1]).resolve(), Path(sys.argv[2]).resolve()
    mpd = fixture(output / "fixture")
    env = dict(os.environ, HACHI_TEST_SETTINGS_DIR=str(output / "settings"), HACHI_SOFTWARE_RENDERING="1")
    result = subprocess.run([str(exe), "--smoke-melodyne-timing", str(mpd), str(output)],
                            env=env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=240)
    (output / "verification.txt").write_bytes(result.stdout)
    print(result.stdout.decode("utf-8", errors="replace"))
    if result.returncode:
        raise SystemExit(result.returncode)
    # Exercise both public import routes, not just the converter in isolation.
    from mcp_smoke import McpClient
    os.environ["HACHI_TEST_SETTINGS_DIR"] = str(output / "mcp-settings")
    hashes = {p: hashlib.sha256(p.read_bytes()).hexdigest() for p in mpd.parent.iterdir() if p.is_file()}
    results = []
    client = McpClient(exe)
    try:
        for method, extra in [("project_open", {}), ("import_melodyne", {"preserve_edits": True}),
                              ("import_melodyne", {"preserve_edits": False})]:
            client.call(method, dict(path=str(mpd), recursive_media=False, **extra))
            project = json.loads(client.call("project_snapshot"))
            clips = project["tracks"][0]["clips"]
            assert len(clips) == 9
            for i, target in enumerate([0, .5, 1, 0, 0, 0, 0, .25, .25]):
                assert abs(clips[i]["notes"][0]["consonant_seconds"] - target) < 2e-6
            assert all(hashlib.sha256(p.read_bytes()).hexdigest() == digest for p, digest in hashes.items())
            results.append({"entry": method, **extra, "timing_and_source_files_preserved": True})
    finally:
        client.close()
    (output / "mcp-entry-verification.json").write_text(json.dumps(results, indent=2), encoding="utf-8")
    print("MCP project_open / import_melodyne (preserve edits on/off): PASS")
