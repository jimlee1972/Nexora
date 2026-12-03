#!/usr/bin/env python3
"""Process-level regression tests for false-success native validation output."""

import contextlib
import io
import json
import os
from pathlib import Path
import subprocess
import sys
import tarfile
import tempfile
import time
import unittest
from unittest.mock import patch

from LinuxDisplayAcceptance import collect_output, retain_failure_artifacts
from LinuxDisplayFailureArtifacts import make_xdotool_wrapper, verify_failure
from LinuxPrefabIsolation import send_input


class FailureArtifactTests(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.root = Path(temporary.name)
        self.project = self.root / "project"
        self.state = self.root / "state"
        self.evidence = self.root / "artifacts"
        (self.project / ".nexora").mkdir(parents=True)
        self.state.mkdir()
        (self.project / ".nexora/workspace").write_bytes(b"schema=1\n")
        (self.state / "startup-failure.json").write_bytes(b'{"pid":123}\n')
        (self.state / "failed-editor.stdout.log").write_bytes(b"raw\x00stdout\n")

    def test_regular_and_hidden_files_survive_without_overwriting_prior_run(self):
        first = retain_failure_artifacts(self.project, self.state, self.evidence)
        second = retain_failure_artifacts(self.project, self.state, self.evidence)
        self.assertNotEqual(first, second)
        for output in (first, second):
            record = json.loads((output / "retention.json").read_text())
            self.assertTrue(record["archive_complete"])
            with tarfile.open(output / "display-failure.tar.gz") as archive:
                self.assertEqual(archive.extractfile("project/.nexora/workspace").read(), b"schema=1\n")
                self.assertEqual(archive.extractfile("user-state/startup-failure.json").read(),
                                 b'{"pid":123}\n')
                self.assertEqual(archive.extractfile("user-state/failed-editor.stdout.log").read(),
                                 b"raw\x00stdout\n")

    def test_links_and_special_files_do_not_enter_uploaded_archive(self):
        outside = self.root / "outside"
        outside.mkdir()
        (outside / "private.txt").write_text("outside fixture")
        (self.project / "linked-directory").symlink_to(outside, target_is_directory=True)
        (self.state / "linked-file").symlink_to(outside / "private.txt")
        os.mkfifo(self.state / "fifo")
        output = retain_failure_artifacts(self.project, self.state, self.evidence)
        record = json.loads((output / "retention.json").read_text())
        self.assertEqual(set(record["omitted_entries"]),
                         {"project/linked-directory", "user-state/linked-file", "user-state/fifo"})
        with tarfile.open(output / "display-failure.tar.gz") as archive:
            self.assertTrue(all(row.isfile() or row.isdir() for row in archive.getmembers()))
            self.assertFalse(any("private.txt" in row.name for row in archive.getmembers()))

    def test_unrequested_staging_creates_nothing(self):
        self.assertIsNone(retain_failure_artifacts(self.project, self.state, None))
        self.assertFalse(self.evidence.exists())

    def test_archive_and_diagnostic_errors_do_not_replace_primary_failure(self):
        with patch("tarfile.open", side_effect=OSError("archive unavailable")), \
                patch("builtins.print", side_effect=OSError("diagnostic unavailable")):
            with self.assertRaisesRegex(RuntimeError, "original window failure"):
                try:
                    raise RuntimeError("original window failure")
                finally:
                    retain_failure_artifacts(self.project, self.state, self.evidence)
        records = list(self.evidence.glob("*/retention.json"))
        self.assertEqual(len(records), 1)
        self.assertFalse(json.loads(records[0].read_text())["archive_complete"])
        self.assertFalse(list(self.evidence.glob("*/display-failure.tar.gz")))

    def test_evidence_inside_fixture_is_rejected_before_archive_creation(self):
        with contextlib.redirect_stderr(io.StringIO()):
            self.assertIsNone(retain_failure_artifacts(
                self.project, self.state, self.project / "evidence"))
        self.assertFalse((self.project / "evidence").exists())


class ControlledFailureEvidenceTests(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.root = Path(temporary.name)

    def archive(self, *, error="Nexora Editor window did not appear", identity=True, mapped=2):
        # Deliberately synthetic records exercise rejection rules, never native acceptance.
        output = self.root / "display-failure-test"
        output.mkdir(exist_ok=True)
        (output / "retention.json").write_text('{"archive_complete":true}\n')
        snapshot = {"observed_after_original_failure": True, "x11_returncode": 0,
                    "process": {"pid": 123, "uid": os.getuid(), "start_ticks": 1,
                                "identity_still_matches": identity, "exit_before_cleanup": None},
                    "x11": {"display_opened": True,
                            "windows": [{"name": "Nexora Editor", "map_state": mapped}]}}
        entries = {"user-state/failure.json": json.dumps({"exception": error}).encode(),
                   "project/.nexora/workspace": b"schema=1\n",
                   "user-state/failed-editor.stdout.log": b"",
                   "user-state/failed-editor.stderr.log": b"",
                   "user-state/startup-failure-test.json": json.dumps(snapshot).encode()}
        with tarfile.open(output / "display-failure.tar.gz", "w:gz") as archive:
            for name, data in entries.items():
                info = tarfile.TarInfo(name)
                info.size = len(data)
                archive.addfile(info, io.BytesIO(data))

    def test_original_success_is_not_negative_acceptance(self):
        with self.assertRaisesRegex(RuntimeError, "original fixture to fail"):
            verify_failure(0, 2, self.root)

    def test_search_denial_preserves_other_commands_streams_and_errors(self):
        calls = self.root / "tool-calls.jsonl"
        tool = self.root / "fake-xdotool"
        tool.write_text(f'''#!{sys.executable}
import json
from pathlib import Path
import sys
with Path({str(calls)!r}).open("a") as stream:
    stream.write(json.dumps(sys.argv[1:]) + "\\n")
sys.stdout.buffer.write(b"123\\n")
sys.stderr.buffer.write(b"tool trace\\n")
raise SystemExit(7 if sys.argv[1:] == ["key", "Return"] else 0)
''')
        tool.chmod(0o700)
        wrapper, counter = make_xdotool_wrapper(self.root, str(tool))
        search = ["search", "--onlyvisible", "--name", "Nexora Editor"]
        for _ in range(2):
            result = subprocess.run([sys.executable, str(wrapper), *search], capture_output=True)
            self.assertEqual((result.returncode, result.stdout, result.stderr),
                             (0, b"123\n", b"tool trace\n"))
        result = subprocess.run([sys.executable, str(wrapper), *search], capture_output=True)
        self.assertEqual((result.returncode, result.stdout, result.stderr), (1, b"", b""))
        result = subprocess.run([sys.executable, str(wrapper), "key", "Return"], capture_output=True)
        self.assertEqual((result.returncode, result.stdout, result.stderr),
                         (7, b"123\n", b"tool trace\n"))
        self.assertEqual(counter.read_text(), "2\n")
        self.assertEqual([json.loads(line) for line in calls.read_text().splitlines()],
                         [search, search, ["key", "Return"]])

    def test_different_failure_is_not_negative_acceptance(self):
        self.archive(error="unrelated error")
        with self.assertRaisesRegex(RuntimeError, "unexpected original fixture failure"):
            verify_failure(1, 2, self.root)

    def test_unowned_or_unmapped_snapshot_does_not_qualify(self):
        for identity, mapped, message in [(False, 2, "owning process identity"),
                                          (True, 0, "real mapped Editor window")]:
            with self.subTest(identity=identity, mapped=mapped):
                self.archive(identity=identity, mapped=mapped)
                with self.assertRaisesRegex(RuntimeError, message):
                    verify_failure(1, 2, self.root)


class PrefabInputTransportTests(unittest.TestCase):
    def test_ack_bound_input_preserves_trace_without_blind_settle(self):
        actions = io.StringIO()
        send_input(sys.executable, ['-c', 'pass'], os.environ.copy(), actions,
                   lambda _: self.fail('ACK-bound input added a fixed settle'),
                   deadline=time.monotonic() + 8, awaiting_ack=True)
        records = [json.loads(line) for line in actions.getvalue().splitlines()]
        self.assertTrue(records[0]['awaiting_gui_ack'])
        self.assertGreater(records[0]['timeout_seconds'], 0)
        self.assertLessEqual(records[0]['timeout_seconds'], 8)
        self.assertEqual(records[1]['returncode'], 0)
        self.assertFalse(records[1]['timed_out'])

    def test_unobserved_input_retains_native_frame_settle(self):
        drains = []
        def drain(timeout):
            drains.append(timeout)
            time.sleep(timeout)
        send_input(sys.executable, ['-c', 'pass'], os.environ.copy(), io.StringIO(), drain)
        self.assertTrue(drains)
        self.assertTrue(all(0 <= timeout <= .2 for timeout in drains))

    def test_failed_command_retains_error_and_stays_failed(self):
        actions = io.StringIO()
        with self.assertRaises(subprocess.CalledProcessError) as caught:
            send_input(sys.executable, ['-c', 'import sys; sys.stderr.write("input failed"); sys.exit(7)'],
                       os.environ.copy(), actions, lambda _: self.fail('Settled after failure'))
        self.assertEqual(caught.exception.returncode, 7)
        result = json.loads(actions.getvalue().splitlines()[-1])
        self.assertEqual(result['returncode'], 7)
        self.assertEqual(result['stderr'], 'input failed')

    def test_transport_timeout_uses_remaining_phase_and_stays_failed(self):
        actions = io.StringIO()
        with self.assertRaises(subprocess.TimeoutExpired):
            send_input(sys.executable, ['-c', 'import time; time.sleep(10)'], os.environ.copy(),
                       actions, lambda _: self.fail('Settled after timeout'),
                       deadline=time.monotonic() + .2, awaiting_ack=True)
        records = [json.loads(line) for line in actions.getvalue().splitlines()]
        self.assertLessEqual(records[0]['timeout_seconds'], .2)
        self.assertTrue(records[1]['timed_out'])
        self.assertIsNone(records[1]['returncode'])


class ValidationOutputTests(unittest.TestCase):
    def launch(self, stdout: str, stderr: str, code: int = 0):
        return subprocess.Popen(
            [sys.executable, "-c",
             "import sys; sys.stdout.write(sys.argv[1]); sys.stderr.write(sys.argv[2]); "
             "sys.exit(int(sys.argv[3]))", stdout, stderr, str(code)],
            stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True,
        )

    def test_success_retains_both_streams(self):
        stdout = "ordinary output\n"
        stderr = "graphical evidence: presented=240 ui_rejected=0\n"
        evidence = io.StringIO()
        with self.launch(stdout, stderr) as editor, contextlib.redirect_stdout(evidence):
            self.assertEqual(collect_output(editor, 5), (stdout, stderr))
            self.assertEqual(editor.returncode, 0)
        self.assertIn(stdout, evidence.getvalue())
        self.assertIn(stderr, evidence.getvalue())

    def test_exit_zero_validation_error_fails_on_either_stream(self):
        for message in [
            "Validation Error: [ VUID-vkDestroyBuffer-buffer-00922 ] Object still in use\n",
            "ERROR: VUID-vkCmdDrawIndexed-None-08114 invalid descriptor\n",
            "SYNC-HAZARD-WRITE-AFTER-READ missing dependency\n",
        ]:
            for stream in ["stdout", "stderr"]:
                with self.subTest(message=message, stream=stream):
                    evidence = io.StringIO()
                    stdout = message if stream == "stdout" else ""
                    stderr = message if stream == "stderr" else ""
                    with self.launch(stdout, stderr) as editor, contextlib.redirect_stdout(evidence):
                        with self.assertRaisesRegex(RuntimeError, "Vulkan validation failed"):
                            collect_output(editor, 5)
                        self.assertEqual(editor.returncode, 0)
                    self.assertIn(message, evidence.getvalue())

    def test_nonzero_exit_remains_available_to_scenario_policy(self):
        with self.launch("", "project is already open for writing\n", 1) as editor:
            with contextlib.redirect_stdout(io.StringIO()):
                collect_output(editor, 5)
            self.assertEqual(editor.returncode, 1)

    def test_already_drained_validation_error_fails_on_either_stream(self):
        for stream in ['stdout', 'stderr']:
            for message in ['Validation Error: invalid native operation\n',
                            'VUID-vkCmdDrawIndexed-None-08114 invalid descriptor\n',
                            'SYNC-HAZARD-WRITE-AFTER-READ missing dependency\n']:
                with self.subTest(stream=stream, message=message):
                    with self.launch(message if stream == 'stdout' else '',
                                     message if stream == 'stderr' else '') as editor:
                        prefix = getattr(editor, stream).read(len(message))
                        self.assertEqual(prefix, message)
                        with contextlib.redirect_stdout(io.StringIO()):
                            with self.assertRaisesRegex(RuntimeError, 'Vulkan validation failed'):
                                collect_output(editor, 5, **{stream + '_prefix': prefix})

    def test_warning_does_not_fail(self):
        with self.launch("", "WARNING: optional native capability unavailable\n") as editor:
            with contextlib.redirect_stdout(io.StringIO()):
                collect_output(editor, 5)
            self.assertEqual(editor.returncode, 0)

    def test_binary_prefix_reassembles_split_unicode_and_error_marker(self):
        for stream in ['stdout', 'stderr']:
            for message, prefix_size, fails in [
                ('原生畫面\n', 1, False),
                ('Validation Error: native operation\n', 4, True),
            ]:
                with self.subTest(stream=stream, message=message):
                    command = [sys.executable, '-c',
                               'import sys; getattr(sys, sys.argv[1]).buffer.write('
                               'sys.argv[2].encode("utf-8"))', stream, message]
                    with subprocess.Popen(command, stdout=subprocess.PIPE,
                                          stderr=subprocess.PIPE) as editor:
                        # Match the live selector's raw reads; BufferedReader.read may prefetch
                        # the tail into a buffer that subprocess.communicate does not consume.
                        prefix = os.read(getattr(editor, stream).fileno(), prefix_size)
                        with contextlib.redirect_stdout(io.StringIO()):
                            if fails:
                                with self.assertRaisesRegex(RuntimeError, 'Vulkan validation failed'):
                                    collect_output(editor, 5, **{stream + '_prefix': prefix})
                            else:
                                output = collect_output(editor, 5, **{stream + '_prefix': prefix})
                                self.assertEqual(output[0 if stream == 'stdout' else 1], message)


if __name__ == "__main__":
    unittest.main()
