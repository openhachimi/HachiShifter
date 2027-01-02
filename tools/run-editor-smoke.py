#!/usr/bin/env python3
"""Run registered HachiShifter editor checks in a fresh results directory.

python tools/run-editor-smoke.py --exe path/to/editor.exe --output qa/run-1
python tools/run-editor-smoke.py --exe build/editor.exe --runtime install --output qa/run-2 --profile all --strict

Returns 1 for failed checks, strict skips, or no executed checks. Invalid
invocations and incompatible editor builds return 2 before running any checks.
"""
import argparse
import json
import os
from pathlib import Path
import subprocess
import sys
import wave

from editor_commands import query_editor


# Keys double as output subdirectories. Values are positional arguments, in
# the same order as each command handler. Never forward arbitrary names to an editor.
MAINTENANCE = {name: ('out',) for name in (
    'hamood','translation-file','track-views','ai-tool-contract','mcp-transport-guard',
    'material-owner','ds-scope','clip-length','project-safety','save-point')}
EXTENDED = {
    "native-virtual-handover-window": ("out",),
    "native-note-transition-menu": ("out",),
    "note-menu-split": (),
    "view-menu": (),
    "gui198-layout": ("out",),
    "track-area-menu": (),
    "gap-menu": ("gap_fixture",),
    "integrated-ui": ("out",),
    "unified-draw-action": ("out",),
    "draw-overlap": (),
    "draw-drag": (),
    "draw-unit": (),
    "single-entry-ui": ("out",),
    "analysis-delivery": ("out",),
    "native-edge-profile-gui": ("out",),
    "wrench-sync": ("out",),
    "splice-pitch": ("out",),
    "splice-editing": ("out",),
    "joined-vibrato": ("out",),
    "native-virtual-connection-ui": ("out",),
    "native-force-connection-ui": ("out",),
    "ds-jobs": ("out",),
    "native-separation-ui": ("seam_audio",),
    "native-note-copy-paste": ("out",),
    "native-partial-cut-move": ("out",),
    "native-partial-cut-drag-gesture": ("out",),
    "isolated-export": ("out",),
    "export-targets": (),
    "midi-export-scope": ("out",),
    "editing-mix-audio": ("out",),
    "native-virtual-export-parity": ("out",),
    "track-types": ("out",),
    "mld5-picker": ("out",),
    "splice-editor": ("out",),
    "project-voicebank-assets": ("out",),
    "asset-search": ("out",),
    "native-boundary-stretch": ("out",),
    "native-crossfade-handle": ("out",),
    "native-initial-pitch": ("out",),
    "native-reference-pitch": ("out",),
    "native-sparse-pitch": ("out",),
    "native-loudness": ("out",),
    "native-point-first": ("out",),
    "ai-sidebar": (),
    "model-self-check": (),
    "tts-plugin": ("out",),
    "legacy-native-source-usage": ("out",),
    "native-note-separation": ("out",),
    "native-time-handles": ("out",),
    "native-gap-stretch": ("out",),
    "native-unpitched-regions": ("out",),
    "native-auto-material": ("out",),
    "manual-material-join": ("out",),
    "material-collection": ("out",),
    "material-source-cache": ("out",),
    "asset-context": ("out",),
    "project-material-memory": ("out",),
    "material-asset-tree": ("out",),
    "material-language-ui": ("out",),
    "material-japanese-fixture": ("out",),
    "melodyne-japanese-slice-contract": ("out",),
    "material-language-fixture": ("out",),
    "otto-material": ("out",),
    "japanese-modes": ("out",),
    "japanese-pronunciation": ("out",),
    "output-selection": ("out",),
    "utau-resampler-settings": ("placeholder",),
    "voicebank-multiselect": ("out",),
    "selection-transport-fixture": ("out",),
    "ds-timing-fixture": ("out",),
    "utau-selection-scope": ("out",),
    "output-watch-fixture": ("out",),
    "ds-history-fixture": ("out",),
    "tts-transfer": ("out",),
    "project-sharing": ("out",),
    "track-editor-view": ("out",),
    "unsaved-project": ("out",),
    "track-reorder": ("out",),
    "decibel-input": ("out",),
    "diffsinger-pitch-reference": ("out",),
    "material-binding": ("out",),
    "material-insertion": ("out",),
    "material-format-auto": ("out",),
    "ust-pitch": (),
    "wav-export-options": ("out",),
    "auto-crossfade": ("out",),
    "diffsinger-pitch-handles": ("out",),
    "ust-import": (),
    "ust-vibrato": (),
}
WCSNDM = {
    "flag-curve-mode": ("engine",),
}
NSF = {
    "nsf-regions": ("out", "nsf"),
    "native-incremental": ("out", "nsf"),
    "chinese-cvvc": ("out", "nsf"),
}
CASES = {**MAINTENANCE, **EXTENDED, **WCSNDM, **NSF}
PROFILES = {"maintenance": MAINTENANCE, "extended": EXTENDED, "wcsndm": WCSNDM, "nsf": NSF, "all": CASES}


def environment(folder, runtime):
    prefs = folder / "preferences"
    prefs.mkdir(parents=True)
    env = os.environ.copy()
    for key in ('HACHI_SPLICE_FIXTURE','HACHI_RE_TEST_ENGINE','HACHI_RE_TEST_SAMPLE'):
        env.pop(key,None)
    env["HACHI_TEST_SETTINGS_DIR"] = str(prefs)
    env['TMP'] = env['TEMP'] = str(folder)
    env["HACHI_COMPONENT_TEST_ENGINE"] = str(runtime / "engines/WCSNDM.exe")
    env["HACHISHIFTER_GAME_MODEL_DIR"] = str(runtime / "models/game/medium")
    env["HACHISHIFTER_FCPE_ONNX"] = str(runtime / "models/fcpe/fcpe.onnx")
    env["PATH"] = str(runtime) + os.pathsep + env.get("PATH", "")
    return env


def verify_index(commands, inventory):
    """Check all registered names and operand counts, not only selected cases."""
    def signature(row):
        return row["min_args"], row["exact"]
    changed = sorted(name for name in set(commands) | set(inventory)
                     if name not in commands or name not in inventory
                     or signature(commands[name]) != signature(inventory[name]))
    if changed:
        raise ValueError("Editor and source command catalog differ: " + ", ".join(changed))


def validate_cases(commands, names):
    for name in names:
        command = "--smoke-" + name
        if command not in commands:
            raise ValueError(f"Editor does not register {command}")
        spec = commands[command]
        count = len(CASES[name])
        minimum = spec["min_args"]
        if count < minimum or (spec["exact"] and count != minimum):
            qualifier = "exactly" if spec["exact"] else "at least"
            raise ValueError(f"{command} needs {qualifier} {minimum} argument(s), runner supplies {count}")


def preflight(exe, runtime, output, names, timeout, verify):
    target = output / "commands"
    commands, digest = query_editor(exe, environment(target, runtime), target, timeout)
    validate_cases(commands, names)
    if verify:
        inventory = Path(__file__).resolve().parents[1] / "docs/interface-audit-inventory.json"
        verify_index(commands, json.loads(inventory.read_bytes())["application_commands"])
    return digest


def run_case(name, exe, runtime, output, timeout):
    target = output / name
    engine = runtime / "engines/WCSNDM.exe"
    nsf = runtime / "models/nsf_hifigan"
    # Some dev diagnostics require an absent destination. Keep preferences
    # and logs in its parent, never pre-create the requested output folder.
    values = {"out": target / 'result', "engine": engine, "nsf": nsf, "K2": "K2"}
    values['gap_fixture'] = '--fixture'
    if name == 'utau-resampler-settings':
        values['placeholder'] = target / 'settings-only.exe'
    if name == 'native-separation-ui':
        values['seam_audio'] = target / 'local-seam.wav'
    args = [str(exe), "--smoke-" + name] + [str(values[key]) for key in CASES[name]]
    required = []
    if name in WCSNDM or name == "wav-export-options":
        # ComponentExportSmoke also exercises real K2 and PK output.
        required.append(engine)
    if name in NSF:
        required.extend([nsf / "pc_nsf_hifigan.onnx", nsf / "config.json"])
    if name == "chinese-cvvc":
        # This test additionally invokes the versioned resampler directly.
        required.append(runtime / "engines/WCSNDM-0.0803.exe")
    missing = [str(path) for path in required if not path.is_file()]
    result = {"name": name, "args": args, "exit_code": None}
    if missing:
        return dict(result, status="skipped", reason="Missing " + ", ".join(missing))

    try:
        env = environment(target, runtime)
        if 'seam_audio' in values:
            # The UI check supplies two explicit pitch contours on one source.
            with wave.open(str(values['seam_audio']), 'wb') as audio:
                audio.setparams((1, 2, 48000, 0, 'NONE', 'not compressed'))
                audio.writeframes(bytes(48000 * 2 * 2))
        if 'placeholder' in values:
            with values['placeholder'].open('xb') as file:
                file.write(b'Path selection only; not an executable.')
        process = subprocess.run(args, cwd=exe.parent, env=env,
                                 capture_output=True, timeout=timeout)
        log = process.stdout + process.stderr
        result["exit_code"] = process.returncode
        result["status"] = "failed" if process.returncode else "passed"
        if process.returncode:
            result["reason"] = f"Exit {process.returncode}"
    except subprocess.TimeoutExpired as error:
        log = (error.stdout or b"") + (error.stderr or b"")
        result.update(status="failed", reason=f"Timeout after {timeout}s")
    except OSError as error:
        log = str(error).encode("utf-8")
        result.update(status="failed", reason=str(error))
    (target / "process.log").write_bytes(log)
    return result


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--exe", required=True, type=Path)
    parser.add_argument("--runtime", type=Path, help="Installation with models/ and engines/ (default: EXE parent)")
    parser.add_argument("--output", required=True, type=Path, help="New directory outside the program tree")
    selection = parser.add_mutually_exclusive_group()
    selection.add_argument("--profile", choices=PROFILES, default="maintenance")
    selection.add_argument("--only", nargs="+", help="Space- or comma-separated names: " + ", ".join(CASES))
    parser.add_argument("--verify-index", action="store_true", help="Compare all commands with the generated source index")
    parser.add_argument("--strict", action="store_true", help="Fail if any requested check is skipped")
    parser.add_argument("--timeout", type=int, default=240, help="Seconds per check (default: 240)")
    options = parser.parse_args(argv)
    names = list(PROFILES[options.profile])
    if options.only:
        names = list(dict.fromkeys(part.strip() for item in options.only for part in item.split(",")))
        unknown = [name for name in names if name not in CASES]
        if unknown:
            parser.error(f"Unknown check(s): {unknown}")
    if options.timeout < 1:
        parser.error("--timeout must be positive")

    exe = options.exe.resolve()
    runtime = (options.runtime or exe.parent).resolve()
    output = options.output.resolve()
    try:
        if output.is_relative_to(exe.parent) or output.is_relative_to(runtime):
            raise ValueError('Use a separate results directory')
        output.mkdir(parents=True, exist_ok=False)
        digest = preflight(exe, runtime, output, names, options.timeout, options.verify_index)
        results = []
        for name in names:
            result = run_case(name, exe, runtime, output, options.timeout)
            results.append(result)
            print(f"{result['status']:7} {name} {result.get('reason', '')}", flush=True)
        counts = {s: sum(row["status"] == s for row in results) for s in ("passed", "failed", "skipped")}
        report = {"exe": str(exe), "sha256": digest, "runtime": str(runtime),
                  "strict": options.strict, "counts": counts, "results": results}
        (output / "results.json").write_text(json.dumps(report, indent=2, ensure_ascii=False), encoding="utf-8")
        print("  ".join(f"{k}={v}" for k, v in counts.items()))
        return int(not counts["passed"] or counts["failed"] > 0 or (options.strict and counts["skipped"] > 0))
    except (ValueError, KeyError, OSError, subprocess.TimeoutExpired) as error:
        print(f"Editor smoke error: {error}", file=sys.stderr)
        return 2


if __name__ == "__main__":
    sys.exit(main())
