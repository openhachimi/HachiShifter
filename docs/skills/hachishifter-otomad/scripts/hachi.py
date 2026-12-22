"""Local HachiShifter Next: background project client, engine audition and bounce."""
import argparse
import json
import os
from pathlib import Path
import queue
import shutil
import subprocess
import sys
import tempfile
import threading
import wave

FLAGS = getattr(subprocess, "CREATE_NO_WINDOW", 0)


def find_exe(path=None):
    explicit = path or os.getenv("HACHI_EXE")
    if explicit:
        exe = Path(explicit).expanduser().resolve()
        if exe.is_file():
            return exe
        raise FileNotFoundError(f"Check --exe or HACHI_EXE. File not found: {exe}")
    skill = Path(__file__).resolve().parents[1]
    filename = "HachiShifter Next.exe"
    if (skill.parent.name.casefold(), skill.parent.parent.name.casefold()) == ("skills", "docs"):
        local = skill.parents[2] / filename
        if local.is_file():
            return local.resolve()
    match = shutil.which(filename)
    if match:
        return Path(match).resolve()
    raise FileNotFoundError("Set --exe or HACHI_EXE to the installed HachiShifter Next.exe, "
                            "or use the skill under the editor's docs/skills folder.")


def engines(tools):
    return (tools.get("set_track", {}).get("inputSchema", {}).get("properties", {})
            .get("pitch_algorithm", {}).get("enum", []))


def native_engine(key):
    return isinstance(key, str) and key.startswith(("mld","psola","nsf-hifigan","llsm2","world","wcsndm-"))


def probe(h):
    data = {"editor":str(h.exe), "server":h.server, "tools":list(h.tools),
            "engines":engines(h.tools), "native_engines":[k for k in engines(h.tools) if native_engine(k)]}
    required = ("project_new","project_save","project_open","project_snapshot","set_tempo",
                "add_track","set_track","import_audio")
    data["missing_for_phrase"] = [k for k in required if k not in h.tools]
    if "analysis_status" in h.tools:
        try:
            data["analysis"] = h.call("analysis_status", inference="cpu")
        except RuntimeError as exc:
            data["analysis_warning"] = str(exc)
    return data


def new_path(path, suffix):
    p = Path(path).expanduser().resolve()
    if p.suffix.lower() != suffix:
        raise ValueError(f"Expected {suffix}: {p}")
    if p.exists():
        raise FileExistsError(f"Choose a new output name: {p}")
    p.parent.mkdir(parents=True, exist_ok=True)
    return p


def dump(value):
    return json.dumps(value, ensure_ascii=False, indent=2, allow_nan=False)


class Hachi:
    """One isolated project session. Calls are serial."""
    def __init__(self, exe=None, timeout=240):
        self.exe = find_exe(exe)
        self.timeout = timeout
        self.seq = 0
        self.replies = queue.Queue()

    def __enter__(self):
        self.p = subprocess.Popen([str(self.exe), "--mcp"], cwd=self.exe.parent,
            stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=None,
            encoding="utf-8", creationflags=FLAGS)
        threading.Thread(target=self._drain, daemon=True).start()
        try:
            self.server = self.rpc("initialize", {
                "protocolVersion":"2025-06-18", "capabilities":{},
                "clientInfo":{"name":"hachishifter-otomad","version":"1.0"}
            }).get("serverInfo", {})
            self.send({"method":"notifications/initialized","params":{}})
            self.tools = {t["name"]:t for t in self.rpc("tools/list", {})["tools"]}
            return self
        except BaseException:
            self.close()
            raise

    def close(self):
        if self.p.stdin:
            try:
                self.p.stdin.close()
            except BrokenPipeError:
                pass
        try:
            self.p.wait(5)
        except subprocess.TimeoutExpired:
            self.p.kill()
            self.p.wait()

    def __exit__(self, *exc):
        self.close()

    def _drain(self):
        try:
            for line in self.p.stdout:
                if line.lstrip().startswith("{"):
                    self.replies.put(json.loads(line))
        finally:
            self.replies.put(None)

    def send(self, data):
        payload = json.dumps({"jsonrpc":"2.0", **data}, ensure_ascii=False, allow_nan=False)
        self.p.stdin.write(payload + "\n")
        self.p.stdin.flush()

    def rpc(self, method, args):
        self.seq += 1
        self.send({"id":self.seq, "method":method, "params":args})
        while True:
            try:
                msg = self.replies.get(timeout=self.timeout)
            except queue.Empty:
                raise TimeoutError(f"MCP timeout: {method}") from None
            if msg is None:
                raise RuntimeError("HachiShifter ended the MCP session")
            if msg.get("id") == self.seq:
                if "error" in msg:
                    raise RuntimeError(str(msg["error"]))
                return msg["result"]

    def call(self, name, /, **args):
        if name not in self.tools:
            raise RuntimeError(f"Tool unavailable in this build: {name}")
        result = self.rpc("tools/call", {"name":name, "arguments":args})
        msg = "\n".join(it.get("text","") for it in result.get("content",[]))
        if result.get("isError"):
            raise RuntimeError(f"{name}: {msg[:1000]}")
        if result.get("structuredContent") is not None:
            return result["structuredContent"]
        try:
            return json.loads(msg)
        except json.JSONDecodeError:
            return msg

    def open(self, path):
        self.call("project_open", path=str(Path(path).resolve(strict=True)))
        return self.call("project_snapshot")

    def save_check(self, path):
        out = new_path(path, ".hjpx")
        self.call("project_save", path=str(out))
        if not out.is_file() or out.stat().st_size < 20:
            raise RuntimeError("Project save failed")
        self.call("project_new")
        return self.open(out)


def summary(snap):
    tracks = []
    for idx,t in enumerate(snap["tracks"]):
        clips = t["clips"]
        notes = [n for c in clips for n in c["notes"]]
        tracks.append(dict(index=idx, name=t["name"], id=t["id"], engine=t["pitch_algorithm"],
            compose=t.get("compose"), accompaniment=t.get("accompaniment"),
            clips=len(clips), notes=len(notes),
            voiced=sum(not n.get("native_unpitched", False) for n in notes),
            missing=sorted({c["source_file"] for c in clips if c.get("source_file")
                            and not Path(c["source_file"]).is_file()})))
    return {"name":snap.get("name"),"bpm":snap.get("bpm"),"tracks":tracks}


def render(exe, project, dest, timeout=360):
    app = find_exe(exe)
    src = Path(project).resolve(strict=True)
    out = new_path(dest, ".wav")
    if src.suffix.lower() != ".hjpx":
        raise ValueError("Expected an HJPX project")
    with tempfile.TemporaryDirectory(prefix="hachi-", dir=out.parent) as d:
        wav = Path(d)/"bounce.wav"
        p = subprocess.run([str(app), "--render-project", str(src), str(wav)],
            cwd=app.parent, capture_output=True, timeout=timeout, creationflags=FLAGS)
        log = (p.stdout + p.stderr).decode("utf-8", errors="replace")
        if p.returncode or "rendered=1" not in log or not wav.is_file():
            raise RuntimeError(log[-1600:] or f"Exit code {p.returncode}")
        with wave.open(str(wav),"rb") as f:
            info = dict(seconds=f.getnframes()/f.getframerate(), channels=f.getnchannels(),
                        sample_rate=f.getframerate(), bits=f.getsampwidth()*8)
            if not f.getnframes() or f.getsampwidth() not in (2,3,4):
                raise ValueError("Empty or unexpected PCM output")
            if not any(any(b) for b in iter(lambda:f.readframes(4096), b"")):
                raise ValueError("Silent render")
        with wav.open("rb") as fi, out.open("xb") as fo:
            shutil.copyfileobj(fi, fo)
        return {**info, "path":str(out), "render_log":log.strip()[-1400:]}


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("--exe", help="Default: HACHI_EXE, the enclosing editor under docs/skills, then PATH")
    cli.add_argument("--timeout", type=int, default=360, help="Seconds per operation")
    sub = cli.add_subparsers(dest="op", required=True)
    sub.add_parser("probe").add_argument("--schema", help="Print schema for one tool")
    inspect = sub.add_parser("inspect")
    inspect.add_argument("project")
    inspect.add_argument("--snapshot", help="New JSON file")
    imp = sub.add_parser("analyse")
    imp.add_argument("recording")
    imp.add_argument("output", help="New HJPX")
    imp.add_argument("--bpm", type=float, required=True)
    var = sub.add_parser("variant")
    var.add_argument("project")
    var.add_argument("output", help="New HJPX next to the source project")
    var.add_argument("--track", required=True, help="Exact track ID from inspect")
    var.add_argument("--engine", required=True)
    rnd = sub.add_parser("render")
    rnd.add_argument("project")
    rnd.add_argument("output", help="New WAV")
    args = cli.parse_args()
    if args.op == "render":
        print(dump(render(args.exe,args.project,args.output,args.timeout)))
        return
    with Hachi(args.exe, args.timeout) as h:
        if args.op == "probe":
            if args.schema:
                if args.schema not in h.tools:
                    cli.error(f"Tool unavailable in this build: {args.schema}")
                print(dump(h.tools[args.schema]))
            else:
                print(dump(probe(h)))
            return
        if args.op == "analyse":
            path = Path(args.recording).resolve(strict=True)
            new_path(args.output,".hjpx")
            h.call("project_new")
            h.call("set_tempo", bpm=args.bpm, numerator=4, denominator=4)
            print(h.call("import_audio",path=str(path), start_seconds=0, inference="cpu"))
            snap = h.save_check(args.output)
        else:
            snap = h.open(args.project)
            if args.op == "inspect" and args.snapshot:
                new_path(args.snapshot,".json").write_text(dump(snap), encoding="utf-8")
            if args.op == "variant":
                if Path(args.project).resolve().parent != Path(args.output).resolve().parent:
                    raise ValueError("Save the variant next to the source")
                t = next((t for t in snap["tracks"] if t["id"] == args.track),None)
                supported = engines(h.tools)
                def native(x):
                    return x in supported and native_engine(x)
                if (not t or t.get("diffsinger") or t.get("accompaniment") or not t.get("compose")
                        or t.get("voicebank_directory") or not native(t["pitch_algorithm"]) or not native(args.engine)):
                    raise ValueError("Expected a native audio track and a supported native engine")
                h.call("set_track",track_id=t["id"],pitch_algorithm=args.engine)
                snap = h.save_check(args.output)
                if not any(u["id"] == args.track and u["pitch_algorithm"] == args.engine for u in snap["tracks"]):
                    raise RuntimeError("Saved engine does not match")
        print(dump(summary(snap)))

if __name__ == "__main__":
    if hasattr(sys.stdout, "reconfigure"):
        sys.stdout.reconfigure(encoding="utf-8")
    main()
