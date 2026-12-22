"""Render two aliases sharing a WAV and offset against isolated legacy references.

Usage: python oto_alias_render_smoke.py EDITOR WCSNDM
"""
import hashlib
import json
import math
import os
from pathlib import Path
import struct
import sys
import tempfile
import wave

from mcp_smoke import McpClient
from mou_oto_smoke import write_midi


ROWS = {
    "a": ("40,110,315", "CVVC", "1,2,3,4"),
    "b": ("115,210,510", "CCVV", "7,6,5,4"),
}


def make_bank(folder, aliases, tagged):
    folder.mkdir()
    rate = 44100
    with wave.open(str(folder / "one.wav"), "wb") as wav:
        wav.setparams((1, 2, rate, rate, "NONE", "not compressed"))
        pcm = bytearray()
        for index in range(rate):
            t = index / rate
            value = math.sin(2 * math.pi * (210 * t + 820 * t * t))
            pcm.extend(struct.pack("<h", round(value * (6000 + 3000 * math.sin(2 * math.pi * 4 * t)))))
        wav.writeframes(pcm)
    classic = "".join(f"one.wav={alias},0,34,-800,0,0\n" for alias in aliases)
    (folder / "oto.ini").write_text(classic, encoding="ascii")
    (folder / "oto.jie.ini").write_text(classic, encoding="ascii")
    for file, mou in (("oto4.ini", False), ("otomou.ini", True)):
        rows = []
        for alias in sorted(aliases):
            boundaries, classes, policy = ROWS[alias]
            if tagged:
                rows.append(f";@oto-alias 1={alias}")
            head = classes + "," if mou else ""
            rows.append(f"one.wav={head}0,{boundaries},{policy}")
        (folder / file).write_text("\n".join(rows) + "\n", encoding="ascii")
    if tagged:
        # An engine that only knows WAV/offset would use this ambiguous override.
        (folder / "one.wav.oto4").write_text("one.wav=0,10,20,30\n", encoding="ascii")


def render(client, engine, folder, mode, alias):
    client.call("project_new")
    client.call("import_midi", {"path": str(folder.parent / "one.mid")})
    track = next(track for track in json.loads(client.call("project_snapshot"))["tracks"]
                 if any(clip["notes"] for clip in track["clips"]))
    client.call("set_track", {"track_id": track["id"], "pitch_algorithm": mode,
                              "voicebank_directory": str(folder), "output_engine": "resampler",
                              "output_resampler": str(engine), "utau_global_flags": "K1"})
    client.call("set_note", {"note_id": track["clips"][0]["notes"][0]["id"], "label": alias})
    output = folder.parent / f"{folder.name}-{mode}-{alias}.wav"
    result = json.loads(client.call("export_wav", {"path": str(output), "channels": 1,
                                                    "bit_depth": 16}))
    assert "utau-resampler" in result["backend"], result
    with wave.open(str(output), "rb") as wav:
        pcm = wav.readframes(wav.getnframes())
    assert any(pcm), output
    return hashlib.sha256(pcm).hexdigest()


def main():
    if len(sys.argv) != 3:
        raise SystemExit(__doc__)
    editor, engine = (Path(arg).resolve(strict=True) for arg in sys.argv[1:])
    with tempfile.TemporaryDirectory(prefix="oto-alias-render-") as tmp:
        root = Path(tmp)
        os.environ["HACHISHIFTER_MCP_ROOTS"] = os.pathsep.join((str(root), str(engine.parent)))
        os.environ["HACHI_TEST_SETTINGS_DIR"] = str(root / "settings")
        write_midi(root / "one.mid")
        make_bank(root / "both", ("b", "a"), tagged=True)
        for alias in ROWS:
            make_bank(root / alias, (alias,), tagged=False)
        client = McpClient(editor)
        try:
            for mode in ("utau4", "utaumou"):
                combined = [render(client, engine, root / "both", mode, alias) for alias in ROWS]
                legacy = [render(client, engine, root / alias, mode, alias) for alias in ROWS]
                assert combined == legacy and combined[0] != combined[1], (mode, combined, legacy)
                print(mode, "both aliases match their independent references")
        finally:
            client.close()


if __name__ == "__main__":
    main()
