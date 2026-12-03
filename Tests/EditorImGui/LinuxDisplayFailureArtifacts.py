#!/usr/bin/env python3
"""Verify a controlled real-Editor failure without accepting the failed fixture."""

import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tarfile
import tempfile


def require(condition, message):
    if not condition:
        raise RuntimeError(message)


def verify_failure(exit_code, searches, directory):
    require(exit_code == 1, "expected the original fixture to fail with exit 1")
    require(searches == 2, "both real selector window searches must complete first")
    outputs = list(Path(directory).glob("display-failure-*"))
    require(len(outputs) == 1, "expected exactly one retained failure archive")
    output = outputs[0]
    require(json.loads((output / "retention.json").read_text())["archive_complete"] is True,
            "failure archive is incomplete")
    path = output / "display-failure.tar.gz"
    with tarfile.open(path) as archive:
        require(all(row.isfile() or row.isdir() for row in archive.getmembers()),
                "failure archive contains a link or special entry")

        def read(name):
            return archive.extractfile(name).read()

        error = json.loads(read("user-state/failure.json"))
        require(error["exception"] == "Nexora Editor window did not appear",
                "unexpected original fixture failure")
        archive.getmember("project/.nexora/workspace")
        streams = {name: read(f"user-state/failed-editor.{name}.log")
                   for name in ("stdout", "stderr")}
        require(not re.search(r"Validation Error\b|(?:VUID-|SYNC-HAZARD-)[A-Za-z0-9_-]+",
                              b"\n".join(streams.values()).decode("utf-8", errors="replace")),
                "native validation error in the retained streams")
        snapshots = [row for row in archive.getnames()
                     if row.startswith("user-state/startup-failure-") and row.endswith(".json")
                     and not row.endswith("-windows.json")]
        require(len(snapshots) == 1, "original failed wait must retain one startup snapshot")
        snapshot_bytes = read(snapshots[0])
        snapshot = json.loads(snapshot_bytes)
        process = snapshot["process"]
        require(snapshot.get("observed_after_original_failure") is True
                and process.get("identity_still_matches") is True
                and process.get("pid", 0) > 0 and process.get("start_ticks", 0) > 0
                and process.get("uid") == os.getuid()
                and "exit_before_cleanup" in process and process["exit_before_cleanup"] is None,
                "missing live owning process identity before cleanup")
        x11 = snapshot.get("x11", {})
        require(snapshot.get("x11_returncode") == 0 and x11.get("display_opened") is True
                and any(row.get("map_state") == 2 and "Nexora Editor" in row.get("name", "")
                        for row in x11.get("windows", [])),
                "the after-failure observer must see the real mapped Editor window")
    return {"original_fixture_exit": exit_code, "original_fixture_accepted": False,
            "successful_selector_searches": searches, "mapped_window_after_failure": True,
            "process_identity": {key: process[key] for key in ("pid", "start_ticks", "uid")},
            "archive_relative_to_fixture": str(path.relative_to(directory)),
            "archive_sha256": hashlib.sha256(path.read_bytes()).hexdigest(),
            "startup_snapshot_sha256": hashlib.sha256(snapshot_bytes).hexdigest(),
            "raw_stream_sha256": {name: hashlib.sha256(data).hexdigest()
                                  for name, data in streams.items()}}


def make_xdotool_wrapper(output, xdotool):
    counter = output / "successful-searches"
    counter.write_text("0\n")
    wrapper = output / "controlled-xdotool"
    wrapper.write_text(f'''#!{sys.executable}
from pathlib import Path
import subprocess
import sys
counter = Path({str(counter)!r})
arguments = sys.argv[1:]
search = arguments == ["search", "--onlyvisible", "--name", "Nexora Editor"]
count = int(counter.read_text())
if search and count >= 2:
    raise SystemExit(1)
result = subprocess.run([{xdotool!r}, *arguments], capture_output=True)
if search and result.returncode == 0 and result.stdout.strip():
    counter.write_text(str(count + 1) + "\\n")
sys.stdout.buffer.write(result.stdout)
sys.stderr.buffer.write(result.stderr)
raise SystemExit(result.returncode)
''')
    wrapper.chmod(0o700)
    return wrapper, counter


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--editor", required=True)
    parser.add_argument("--xvfb", required=True)
    parser.add_argument("--xdotool", required=True)
    parser.add_argument("--evidence-dir", required=True, type=Path)
    args = parser.parse_args()
    xdotool = shutil.which(args.xdotool)
    require(xdotool is not None, "real xdotool is required")
    args.evidence_dir.mkdir(parents=True, exist_ok=True)
    output = Path(tempfile.mkdtemp(prefix="controlled-negative-", dir=args.evidence_dir))
    wrapper, counter = make_xdotool_wrapper(output, xdotool)
    command = [sys.executable, str(Path(__file__).with_name("LinuxDisplayAcceptance.py")),
               "--editor", args.editor, "--xvfb", args.xvfb, "--xdotool", str(wrapper),
               "--evidence-dir", str(output / "fixture")]
    try:
        result = subprocess.run(command, capture_output=True, timeout=90)
    except subprocess.TimeoutExpired as error:
        (output / "fixture.stdout.log").write_bytes(error.stdout or b"")
        (output / "fixture.stderr.log").write_bytes(error.stderr or b"")
        raise
    (output / "fixture.stdout.log").write_bytes(result.stdout)
    (output / "fixture.stderr.log").write_bytes(result.stderr)
    proof = verify_failure(result.returncode, int(counter.read_text()), output / "fixture")
    proof.update(editor=str(Path(args.editor).resolve()), source_sha=os.environ.get("GITHUB_SHA"),
                 controlled_condition="xdotool denies window searches after the two selectors",
                 original_fixture_timeout_seconds=90)
    (output / "controlled-negative-result.json").write_text(json.dumps(proof, indent=2) + "\n")
    print(f"Controlled native failure verified; original fixture remains failed: {output}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
