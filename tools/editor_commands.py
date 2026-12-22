"""Query the editor's registered commands without opening an old GUI build."""
import hashlib
import json
import mmap
import subprocess


def command_index(rows):
    if not isinstance(rows, list):
        raise ValueError("--list-commands must return a JSON array")
    commands = {}
    for row in rows:
        if (not isinstance(row, dict) or not isinstance(row.get("name"), str)
                or not row["name"].startswith("--") or type(row.get("min_args")) is not int
                or row["min_args"] < 0 or type(row.get("exact")) is not bool):
            raise ValueError(f"Invalid --list-commands entry: {row!r}")
        if row["name"] in commands:
            raise ValueError(f"Duplicate command: {row['name']}")
        commands[row["name"]] = row
    return commands


def query_editor(exe, env, output, timeout=30):
    # Older builds can open a normal editor window for an unknown switch.
    with exe.open("rb") as f, mmap.mmap(f.fileno(), 0, access=mmap.ACCESS_READ) as image:
        if image.find(b"--list-commands\0") < 0:
            raise ValueError("Missing --list-commands marker. Use a newer editor build.")
        digest = hashlib.sha256(image).hexdigest()
    probe = subprocess.run([str(exe), "--list-commands"], cwd=exe.parent,
                           env=env,
                           capture_output=True, timeout=min(timeout, 30))
    (output / "stdout.json").write_bytes(probe.stdout)
    (output / "stderr.log").write_bytes(probe.stderr)
    if probe.returncode:
        raise ValueError(f"--list-commands exited {probe.returncode}. See {output}")
    rows = json.loads(probe.stdout)
    return command_index(rows), digest
