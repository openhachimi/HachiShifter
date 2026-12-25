"""Build the offline Windows IndexTTS add-on from a deployed workbench."""
import argparse
import json
import os
from pathlib import Path
import shutil
import tempfile
import zipfile


def portable_overrides(work):
    packages = Path("runtime/Lib/site-packages")
    deployed = work/"source/.venv/Lib/site-packages"
    def rewrite(file, old, new):
        text = file.read_text(encoding="utf-8")
        if text.count(old) != 1:
            raise ValueError(f"Check the portable adaptation for {file.name}")
        return text.replace(old, new)
    # These native readers use narrow Windows paths. The worker's current
    # directory is the bundled source directory on the same volume.
    return {
        Path("studio_engine.py"): rewrite(work/"studio_engine.py", 'reference=str(ROOT/"reference.wav")', 'reference=""'),
        Path("candidate_audio.py"): rewrite(work/"candidate_audio.py",
            "WhisperModel(str(ROOT/'test-tools/asr-base')",
            "WhisperModel(os.path.relpath(ROOT/'test-tools/asr-base')").replace("import hashlib", "import os\nimport hashlib"),
        packages/"wetext/constants.py": rewrite(deployed/"wetext/constants.py",
            "return normalizer(str(fst_path))", "import os\n    return normalizer(os.path.relpath(fst_path))"),
        packages/"unidic_lite/unidic.py": rewrite(deployed/"unidic_lite/unidic.py",
            "DICDIR = os.path.join(_curdir, 'dicdir')", "DICDIR = os.path.relpath(os.path.join(_curdir, 'dicdir'))"),
        Path("runtime/Lib/sitecustomize.py"): (
            "import os\nfrom pathlib import Path\n"
            "editor = Path(__file__).resolve().parents[4]\n"
            "_editor_dlls = os.add_dll_directory(str(editor))\n"
            "os.environ['PATH'] = str(editor) + os.pathsep + os.environ.get('PATH', '')\n"
            "os.environ['HF_HUB_OFFLINE'] = '1'\nos.environ['TRANSFORMERS_OFFLINE'] = '1'\n"),
    }


def build_payload(stage, work, editor, notices):
    plugin = stage / "plugins/tts"
    plugin.mkdir(parents=True)

    def copy(src, dest):
        dest.parent.mkdir(parents=True, exist_ok=True)
        try:
            os.link(src, dest)
        except OSError:
            shutil.copyfile(src, dest)

    def tree(root, dest, skip=()):
        if not root.is_dir():
            raise FileNotFoundError(root)
        for base, dirs, files in os.walk(root):
            dirs[:] = [d for d in dirs if d not in ("__pycache__", ".git") and d not in skip]
            for name in files:
                src = Path(base) / name
                if name in skip or src.suffix.lower() in (".pyc", ".pdb", ".lib", ".exp"):
                    continue
                copy(src, dest / src.relative_to(root))

    copy(editor, stage / "HachiShifter Next.exe")
    for name in ("studio.py", "studio_candidates.py", "candidate_audio.py", "candidate_panel.py", "candidate_sentences.py",
                 "hachi_bridge.py", "voice_presets.py", "wuzhongshengyou.ico", "wuzhongshengyou.png"):
        copy(work/name, plugin/name)
    for name in ("indextts", "backends", "checkpoints"):
        tree(work/"source"/name, plugin/"source"/name)
    for name in ("LICENSE", "LICENSE_ZH.txt", "DISCLAIMER", "pyproject.toml"):
        copy(work/"source"/name, plugin/"source"/name)
    tree(work/"test-tools/asr-base", plugin/"test-tools/asr-base")
    tree(notices, plugin/"licenses")

    base = next((work/"python").glob("cpython-3.11.*-windows-x86_64-none"))
    runtime = plugin/"runtime"
    for name in ("DLLs", "tcl", "Lib"):
        tree(base/name, runtime/name, {"site-packages"})
    for src in base.iterdir():
        if src.is_file() and (src.suffix.lower() in (".dll", ".exe") or src.name=="LICENSE.txt"):
            copy(src, runtime/src.name)
    packages = runtime/"Lib/site-packages"
    tree(work/"source/.venv/Lib/site-packages", packages,
         {"_editable_impl_indextts.pth", "direct_url.json", "numpy-2.2.6-cp311-cp311-win_amd64.whl",
          "scipy-1.16.2-cp311-cp311-win_amd64.whl"})
    for path, content in portable_overrides(work).items():
        dest = plugin/path
        # Replace the private staging link, never write through it.
        dest.unlink(missing_ok=True)
        dest.write_text(content, encoding="utf-8")
    # Both pythonw and multiprocessing children use the relocated base interpreter.
    (runtime/"python311._pth").write_text(".\nLib\nDLLs\nLib/site-packages\n../source\n..\nimport site\n", encoding="ascii")
    manifest = dict(schema=1, name="无中生有", protocol="hachi-tts-files-v1",
                    executable="runtime/pythonw.exe", script="studio.py")
    (plugin/"index-tts.json").write_text(json.dumps(manifest, ensure_ascii=False, indent=2), encoding="utf-8")
    copy(Path(__file__).with_name("便携插件说明.txt"), stage/"无中生有-使用说明.txt")


def archive_payload(stage, out):
    if out == stage or stage in out.parents:
        raise ValueError("The ZIP output must be outside the payload directory.")
    if out.exists():
        raise FileExistsError(out)
    out.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="tts-archive-", dir=out.parent) as tmp:
        archive = Path(tmp)/out.name
        with zipfile.ZipFile(archive, "x", compression=zipfile.ZIP_DEFLATED, compresslevel=1) as bundle:
            for base, dirs, names in os.walk(stage):
                dirs.sort()
                for name in sorted(names):
                    src = Path(base)/name
                    # Large neural weights gain little from deflate. Stream them
                    # directly, retaining ZIP64 support for the offline bundle.
                    stored = src.suffix.lower() in (".safetensors", ".pt", ".pth", ".bin") and src.stat().st_size > 8*1024**2
                    bundle.write(src, src.relative_to(stage), compress_type=zipfile.ZIP_STORED if stored else zipfile.ZIP_DEFLATED,
                                 compresslevel=None if stored else 1)
        archive.rename(out)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("workbench", "editor", "notices"):
        parser.add_argument("--" + key, type=Path)
    dest = parser.add_mutually_exclusive_group(required=True)
    dest.add_argument("--stage-only", type=Path, help="Prepare the distributable files in a new folder for testing.")
    dest.add_argument("--output", type=Path, help="Write the distributable ZIP.")
    parser.add_argument("--from-stage", type=Path, help="Archive a previously prepared payload without rebuilding it.")
    args = parser.parse_args()
    if args.from_stage:
        if not args.output or any((args.workbench, args.editor, args.notices)):
            parser.error("--from-stage is used with --output only")
        stage = args.from_stage.resolve()
        for name in ("plugins/tts/index-tts.json", "HachiShifter Next.exe", "无中生有-使用说明.txt"):
            if not (stage / name).is_file():
                raise FileNotFoundError(stage / name)
        archive_payload(stage, args.output.resolve())
        return
    if not all((args.workbench, args.editor, args.notices)):
        parser.error("--workbench, --editor and --notices are required to build the payload")
    target = (args.stage_only or args.output).resolve()
    if target.exists():
        raise FileExistsError(target)
    target.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="tts-build-", dir=target.parent) as tmp:
        stage = Path(tmp) / "payload"
        build_payload(stage, args.workbench.resolve(), args.editor.resolve(), args.notices.resolve())
        if args.stage_only:
            stage.rename(target)
        else:
            archive_payload(stage, target)


if __name__ == "__main__":
    main()
