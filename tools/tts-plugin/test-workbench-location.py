"""Run the editor's WAV transfer regression from renamed and moved Windows installations."""
import argparse
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import wave
import xml.etree.ElementTree as ET


def install(editor, folder):
    folder.mkdir(parents=True)
    for source in [editor, *editor.parent.glob("*.dll")]:
        try:
            os.link(source, folder / source.name)
        except OSError:  # The test editor may be on another volume.
            shutil.copyfile(source, folder / source.name)
    return folder / editor.name


def make_worker(directory, filename):
    directory.mkdir(parents=True, exist_ok=True)
    tools = Path(__file__).resolve().parent
    for name in ("test-transfer-worker.py", "hachi_bridge.py"):
        shutil.copyfile(tools / name, directory / name)
    with wave.open(str(directory / "fixture.wav"), "wb") as wav:
        wav.setparams((1, 2, 22050, 0, "NONE", "not compressed"))
        wav.writeframes(b"\x00\x10" * 2205)
    manifest = directory / filename
    manifest.write_text(json.dumps(dict(schema=1, protocol="hachi-tts-files-v1",
        executable=sys.executable, script="test-transfer-worker.py")), encoding="utf-8")
    return manifest


def exercise(editor, output, expected, settings, supplied=None):
    output.mkdir()
    tree = ET.Element("PROPERTIES")
    for key, value in settings.items():
        ET.SubElement(tree, "VALUE", name=key, val=str(value))
    prefs = output / "test.settings"
    ET.ElementTree(tree).write(prefs, encoding="utf-8", xml_declaration=True)
    args = [str(editor), "--smoke-tts-plugin", str(output)]
    if supplied:
        args.append(str(supplied))
    completed = subprocess.run(args, cwd=output, capture_output=True, timeout=35,
        env={**os.environ, "HACHI_TEST_SETTINGS_DIR": str(output / "isolated-settings")},
        creationflags=subprocess.CREATE_NO_WINDOW)
    log = completed.stdout + completed.stderr
    (output / "editor.log").write_bytes(log)
    if expected is None:
        assert completed.returncode == 4 and b"No usable TTS plugin" in log, output
        return {}
    assert completed.returncode == 0, (output, log[-720:])
    chosen = next(line.removeprefix("tts_manifest=") for line in log.decode("utf-8").splitlines()
                  if line.startswith("tts_manifest="))
    assert Path(chosen) == expected, (chosen, expected)
    assert b"actual_WAV_transfer_collision_and_replay=1" in log
    values = {v.get("name"): v.get("val") for v in ET.parse(prefs).getroot().findall("VALUE")}
    assert "tts.pluginManifest" not in values
    return values


def main(editor, root):
    root.mkdir(parents=True, exist_ok=False)
    old = install(editor, root / "编辑器 0.28")
    local_name = "plugins/tts/index-tts.local.json"
    local = make_worker(old.parent / "plugins/tts", "index-tts.local.json")
    prefs = exercise(old, root / "旧设置", local, {"tts.pluginManifest": local})
    assert prefs["tts.pluginBinding"] == local_name

    renamed = root / "改名后的编辑器"
    old.parent.rename(renamed)
    current = renamed / old.name
    prefs = exercise(current, root / "目录改名", renamed / local_name, prefs)
    moved = root / "其他父目录" / "编辑器"
    moved.parent.mkdir()
    renamed.rename(moved)
    current = moved / old.name
    exercise(current, root / "移动目录", moved / local_name, prefs)
    make_worker(local.parent, local.name)  # A second installation still has a usable old manifest.
    exercise(current, root / "并存的旧版", moved / local_name, {"tts.pluginManifest": local})

    external = make_worker(root / "独立工作台", "hachi-tts-plugin.json")
    data = json.loads(external.read_text(encoding="utf-8"))
    data["script"] = str(external.parent / data["script"])
    current_local = moved / local_name
    current_local.write_text(json.dumps(data), encoding="utf-8")
    prefs = exercise(current, root / "独立部署", current_local, {"tts.pluginManifest": local})
    assert Path(prefs["tts.pluginBinding"]) == external
    current_local.unlink()
    exercise(current, root / "编辑器无本机清单", external, prefs)
    portable = make_worker(current_local.parent, "index-tts.json")
    prefs = exercise(current, root / "便携包优先", portable, prefs)
    assert Path(prefs["tts.pluginBinding"]) == external
    portable.write_text("{}", encoding="utf-8")
    exercise(current, root / "恢复独立工作台", external, prefs)

    custom = make_worker(moved / "自选插件", "custom.json")
    prefs = exercise(current, root / "手选安装内清单", custom, {}, supplied=custom)
    assert prefs["tts.pluginBinding"] == "自选插件/custom.json"
    exercise(current, root / "相对清单复用", custom, prefs)
    exercise(current, root / "无有效配置", None, {"tts.pluginBinding": "missing.json"})

    # Simulate the manifest written by the previous standalone installer.
    legacy = make_worker(root / "迁移后的工作台", "hachi-tts-plugin.json")
    env_dir = legacy.parent / "source/.venv"
    scripts = env_dir / "Scripts"
    scripts.mkdir(parents=True)
    launcher = Path(sys.base_prefix) / "Lib/venv/scripts/nt/pythonw.exe"
    shutil.copyfile(launcher, scripts / "pythonw.exe")
    (env_dir / "pyvenv.cfg").write_text(f"home = {sys.base_prefix}\n", encoding="utf-8")
    (legacy.parent / "test-transfer-worker.py").rename(legacy.parent / "studio.py")
    previous = root / "原工作台位置"
    data.update(executable=str(previous / "source/.venv/Scripts/pythonw.exe"), script=str(previous / "studio.py"))
    legacy.write_text(json.dumps(data), encoding="utf-8")
    exercise(current, root / "旧独立清单重新定位", legacy, {}, supplied=legacy)
    print("PASS: editor rename, move, coexistence, standalone, portable and custom bindings")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("editor", type=Path)
    parser.add_argument("new_test_folder", type=Path)
    args = parser.parse_args()
    main(args.editor.resolve(strict=True), args.new_test_folder.resolve())

