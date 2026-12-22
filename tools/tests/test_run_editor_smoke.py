"""Exercise the runner without launching an editor, a model or an audio device."""
import contextlib
import importlib.util
import io
import json
import os
import sys
from pathlib import Path
import subprocess
import tempfile
import unittest
from unittest.mock import patch


sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
spec = importlib.util.spec_from_file_location("runner", Path(__file__).resolve().parents[1] / "run-editor-smoke.py")
runner = importlib.util.module_from_spec(spec)
spec.loader.exec_module(runner)
from editor_commands import command_index


class RunnerTests(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.root = Path(temporary.name)
        self.exe = self.root / "编辑器 mock.exe"
        self.exe.write_bytes(b"fixture--list-commands\0")
        self.output = self.root / "results"
        self.runtime = self.root / "runtime"
        self.runtime.mkdir()
        self.rows = [{"name": "--smoke-" + name, "min_args": len(args), "exact": True}
                     for name, args in runner.CASES.items()]

    def invoke(self, *args, run=None):
        def mock_command(cmd, **options):
            if cmd[1] == "--list-commands":
                return subprocess.CompletedProcess(cmd, 0, json.dumps(self.rows).encode(), b"")
            return run(cmd) if run else subprocess.CompletedProcess(cmd, 0, b"ok", b"")

        with patch.object(subprocess, "run", side_effect=mock_command) as self.calls, \
                contextlib.redirect_stdout(io.StringIO()), contextlib.redirect_stderr(io.StringIO()):
            return runner.main(["--exe", str(self.exe), "--runtime", str(self.runtime),
                                "--output", str(self.output), *args])

    def report(self):
        return json.loads((self.output / "results.json").read_text(encoding="utf-8"))

    def test_full_index_includes_unselected_commands(self):
        current = command_index(self.rows)
        runner.verify_index(current, current)
        with self.assertRaisesRegex(ValueError, "differ"):
            runner.verify_index(current, command_index(self.rows[:-1]))
        with self.assertRaisesRegex(ValueError, "differ"):
            runner.verify_index(current, command_index(self.rows[:-1] + [dict(self.rows[-1], exact=False)]))
        with self.assertRaisesRegex(ValueError, "Duplicate"):
            command_index([self.rows[0], self.rows[0]])

    def test_old_binary_is_never_started(self):
        self.exe.write_bytes(b"--list-commands-extra\0")
        self.assertEqual(self.invoke(), 2)
        self.calls.assert_not_called()

    def test_unknown_test_name_does_not_launch(self):
        with self.assertRaises(SystemExit) as exit_status:
            self.invoke("--only", "misspelled")
        self.assertEqual(exit_status.exception.code, 2)
        self.calls.assert_not_called()

    def test_unregistered_command_aborts_entire_plan_before_dependency_checks(self):
        self.rows = [row for row in self.rows if row["name"] != "--smoke-wav-export-options"]
        self.assertEqual(self.invoke("--only", "project-sharing", "wav-export-options"), 2)
        self.assertEqual(self.calls.call_count, 1)

    def test_exact_minimum_and_malformed_command_metadata(self):
        row = dict(name="--smoke-flag-curve-mode", min_args=0, exact=False)
        runner.validate_cases(command_index([row]), ["flag-curve-mode"])
        for bad in [dict(row, exact=True), dict(row, min_args=2), dict(row, exact="false")]:
            with self.assertRaises(ValueError):
                runner.validate_cases(command_index([bad]), ["flag-curve-mode"])

    def test_isolated_preferences_and_arguments(self):
        before = os.environ.get("HACHI_TEST_SETTINGS_DIR")
        self.assertEqual(self.invoke("--only", "ust-pitch,project-sharing", "ust-pitch"), 0)
        self.assertEqual(self.calls.call_count, 3)
        for call, name in zip(self.calls.call_args_list, ["commands", "ust-pitch", "project-sharing"]):
            self.assertEqual(Path(call.kwargs["env"]["HACHI_TEST_SETTINGS_DIR"]),
                             self.output / name / "preferences")
        self.assertEqual(os.environ.get("HACHI_TEST_SETTINGS_DIR"), before)
        self.assertEqual(self.calls.call_args_list[1].args[0][2:], [])
        self.assertEqual(self.calls.call_args_list[2].args[0][2:], [str(self.output / "project-sharing")])

    def test_skips_report_exact_missing_dependencies(self):
        self.assertEqual(self.invoke("--only", "project-sharing", "wav-export-options", "nsf-regions"), 0)
        report = self.report()
        self.assertEqual(report["counts"], {"passed": 1, "skipped": 2, "failed": 0})
        self.assertIn("WCSNDM.exe", report["results"][1]["reason"])
        self.assertIn("pc_nsf_hifigan.onnx", report["results"][2]["reason"])
        self.assertEqual(self.calls.call_count, 2)

    def test_strict_and_all_skipped_fail(self):
        self.assertEqual(self.invoke("--strict", "--only", "ust-pitch", "nsf-regions"), 1)
        self.output = self.root / "second"
        self.assertEqual(self.invoke("--profile", "wcsndm"), 1)
        self.assertEqual(self.report()["counts"]["passed"], 0)

    def test_process_failure_and_timeout_keep_logs(self):
        def run(cmd):
            if cmd[1] == "--smoke-ust-pitch":
                raise subprocess.TimeoutExpired(cmd, 2, output=b"partial")
            return subprocess.CompletedProcess(cmd, 4, b"", b"failed")

        self.assertEqual(self.invoke("--only", "ust-pitch", "project-safety", run=run), 1)
        self.assertEqual(self.report()["counts"]["failed"], 2)
        self.assertEqual((self.output / "ust-pitch/process.log").read_bytes(), b"partial")
        self.assertEqual((self.output / "project-safety/process.log").read_bytes(), b"failed")


if __name__ == "__main__":
    unittest.main()
