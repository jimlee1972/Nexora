#!/usr/bin/env python3
"""Actual geometry/compiler artifacts through fixed, fingerprinted independent workers."""

from contextlib import closing
import copy
import json
import math
import os
from pathlib import Path
import secrets
import shutil
import struct
import subprocess
import sys
import tempfile
import time

from DistributedBuild import JobsClient, WorkQueue
from NexoraTool import canonical_bytes, distributed_work_unit
from ProductionExecutors import ExecutorRegistry, bounded_process, build_hlod, decode_json
from SharedDdc import ArtifactStore, content_address
from TestSharedDdc import DIRECTORY, service


def invalid(call):
    try:
        call()
    except (ValueError, RuntimeError, OSError):
        return
    raise AssertionError("unsupported executor operation accepted")


def geometry():
    first = {"id": "a", "material": "stone", "positions": [[0, 0, 0], [1, 0, 0], [0, 1, 0]],
             "normals": [[1, 0, 1]] * 3, "indices": [0, 1, 2],
             "transform": [2, 0, 0, 10, 0, 1, 0, 0, 0, 0, .5, 0, 0, 0, 0, 1]}
    mirrored = {"id": "b", "material": "stone", "positions": [[0, 0, 0], [1, 0, 0], [0, 1, 0]],
                "normals": [[0, 0, 1]] * 3, "indices": [0, 1, 2],
                "transform": [-1, 0, 0, 4, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1]}
    return {"schema_version": 1, "meshes": [mirrored, first]}


def worker(url, token_file, identity, compiler=None, expected_exit=0):
    command = [sys.executable, str(DIRECTORY / "DistributedBuild.py"), "worker", "--url", url,
               "--token-file", str(token_file), "--worker-id", identity, "--once"]
    if compiler:
        command.extend(["--slangc", compiler])
    result = subprocess.run(command, capture_output=True, text=True, timeout=20)
    assert result.returncode == expected_exit, "unexpected executor worker exit"
    return json.loads(result.stdout)


def mesh_acceptance(root):
    source = geometry()
    built = build_hlod(source, {})
    assert built["positions"][:3] == [[10, 0, 0], [12, 0, 0], [10, 1, 0]]
    assert built["positions"][3:] == [[4, 0, 0], [3, 0, 0], [4, 1, 0]]
    assert built["indices"] == [0, 1, 2, 3, 5, 4], "mirrored winding must preserve the outward face"
    assert built["submeshes"] == [{"material": "stone", "first_index": 0, "index_count": 6}]
    assert built["bounds"] == {"min": [3, 0, 0], "max": [12, 1, 0]}
    expected = [.5/math.sqrt(4.25), 0, 2/math.sqrt(4.25)]
    assert all(abs(a-b) < 1e-12 for a, b in zip(built["normals"][0], expected)), "inverse transpose under nonuniform scale"
    reordered = dict(source, meshes=list(reversed(source["meshes"])))
    assert canonical_bytes(build_hlod(reordered, {})) == canonical_bytes(built)
    separate = copy.deepcopy(source)
    separate["meshes"][0]["material"] = "wood"
    assert len(build_hlod(separate, {})["submeshes"]) == 2
    for change in ("singular", "nan", "index", "duplicate", "normal", "attribute", "degenerate", "oversized_integer"):
        bad = copy.deepcopy(source)
        mesh = bad["meshes"][0]
        if change == "singular": mesh["transform"][0] = 0
        if change == "nan": mesh["positions"][0][0] = float("nan")
        if change == "index": mesh["indices"] = [0, 1, 100]
        if change == "duplicate": mesh["id"] = "a"
        if change == "normal": mesh["normals"] = [[0, 0, 0]] * 3
        if change == "attribute": mesh["uv"] = [[0, 0]] * 3
        if change == "degenerate": mesh["indices"] = [0, 0, 1]
        if change == "oversized_integer": mesh["positions"][0][0] = 10**1000
        invalid(lambda: build_hlod(bad, {}))
    invalid(lambda: build_hlod(source, {"max_vertices": 5}))
    invalid(lambda: bounded_process([sys.executable, "-c", "import sys;sys.stdout.write('x'*10000)"], output_limit=100))
    invalid(lambda: bounded_process([sys.executable, "-c", "import sys;sys.stderr.write('x'*20000)" ]))
    invalid(lambda: bounded_process([sys.executable, "-c", "while True: pass"], timeout=.05))
    source_path, output = root / "mesh.json", root / "merged.json"
    source_path.write_bytes(canonical_bytes(source))
    process = subprocess.run([sys.executable, str(DIRECTORY / "NexoraTool.py"), "hlod", str(source_path),
                              "--output", str(output)], capture_output=True, timeout=10)
    assert process.returncode == 0 and output.read_bytes() == canonical_bytes(built)
    independent(root, "hlod", [canonical_bytes(source), canonical_bytes(reordered)], {}, None,
                expected_payload=canonical_bytes(built))
    migration(root)
    parent_death(root)


def parent_death(root):
    if sys.platform != "linux":
        return
    pid_file = root / "guarded-child.pid"
    child_code = "import os,sys,time\nfrom pathlib import Path\nPath(sys.argv[1]).write_text(str(os.getpid()))\nwhile True: time.sleep(1)\n"
    command = "import sys; from ProductionExecutors import bounded_process; bounded_process([sys.executable,'-c',sys.argv[2],sys.argv[1]],timeout=20)"
    process = subprocess.Popen([sys.executable, "-c", command, str(pid_file), child_code],
                               cwd=DIRECTORY, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    child_pid = None
    def running():
        if child_pid is None:
            return False
        try:
            return Path(f"/proc/{child_pid}/stat").read_text().split()[2] not in {"Z", "X"}
        except (FileNotFoundError, ProcessLookupError):
            # procfs can lose the task after open but before read during actual exit.
            return False
    try:
        deadline = time.monotonic() + 5
        while not pid_file.exists() and process.poll() is None and time.monotonic() < deadline:
            time.sleep(.01)
        assert pid_file.exists(), "guarded execution did not start"
        child_pid = int(pid_file.read_text())
        process.kill()
        process.wait(timeout=2)
        deadline = time.monotonic() + 2
        while running() and time.monotonic() < deadline:
            time.sleep(.01)
        assert not running(), "Linux worker death must terminate its actual child"
    finally:
        if process.poll() is None:
            process.kill()
        process.wait(timeout=2)
        process.stdout.close()
        process.stderr.close()
        if running():
            # The PID belongs to the child that just wrote this unique fixture path.
            try:
                if str(pid_file).encode() in Path(f"/proc/{child_pid}/cmdline").read_bytes():
                    import signal
                    os.kill(child_pid, signal.SIGKILL)
            except ProcessLookupError:
                pass


def migration(root):
    store = ArtifactStore(root / "legacy")
    source = b"old-queue-input"
    address = content_address(source)
    store.put(address[7:], address, source)
    job = distributed_work_unit("cook", "raw", "1", [address], {})
    with store._open() as db:
        db.execute("CREATE TABLE jobs (id TEXT PRIMARY KEY, request BLOB NOT NULL, state TEXT NOT NULL, "
                   "attempt INTEGER NOT NULL DEFAULT 0, lease TEXT NOT NULL DEFAULT '', worker TEXT NOT NULL DEFAULT '', "
                   "deadline INTEGER NOT NULL DEFAULT 0, address TEXT NOT NULL DEFAULT '', error TEXT NOT NULL DEFAULT '')")
        db.execute("INSERT INTO jobs(id,request,state) VALUES (?,?,'queued')", (job["work_id"], canonical_bytes(job)))
    with closing(WorkQueue(store)) as queue:
        lease = queue.lease({"worker": "legacy-client"})
        assert lease["job"] == job and lease["attempt"] == 1
        queue.cancel(job["work_id"], {})


def independent(root, kind, inputs, settings, compiler, expected_payload=None):
    registry = ExecutorRegistry(compiler)
    capability = next(c for c in registry.capabilities() if c["kind"] == kind)
    token_file = root / (kind + ".token")
    token_file.write_text(secrets.token_hex(32))
    token_file.chmod(0o600)
    artifacts = []
    options = ["--slangc", compiler] if compiler else []
    # Independent coordinator roots ensure both actual workers execute, rather than deduplicating execution.
    for index, source in enumerate(inputs):
        with service(root / f"{kind}-service-{index}", token_file, *options,
                     program="DistributedBuild.py", prefix=("serve",)) as (url, _):
            client = JobsClient(url, token_file)
            address = content_address(source)
            client.artifacts.put(address[7:], address, source)
            job = distributed_work_unit(kind, capability["tool"], capability["tool_version"], [address], settings)
            client.call("/v1/jobs", job)
            assert client.call("/v1/lease", {"worker": "legacy-raw"}) is None
            mismatch = dict(capability, tool_version=capability["tool_version"] + "wrong")
            assert client.call("/v1/lease", {"worker": "wrong-version", "executors": [mismatch]}) is None
            assert client.call("/v1/jobs/" + job["work_id"])["attempt"] == 0
            state = worker(url, token_file, f"real-{kind}-{index}", compiler)
            assert state["state"] == "complete" and state["attempt"] == 1
            artifact = client.artifacts.get(job["work_id"])
            assert artifact[0] == content_address(artifact[1])
            if expected_payload is not None:
                assert artifact[1] == expected_payload
            artifacts.append(artifact[1])
            assert client.call("/v1/jobs", job)["state"] == "complete"
            assert worker(url, token_file, "deduplicated", compiler)["state"] == "idle"
    assert artifacts[0] == artifacts[1], "independent executors must produce identical bytes"
    return artifacts[0]


def shader_acceptance(root):
    compiler = shutil.which("slangc")
    if compiler is None:
        print("Slang executor unavailable: no compiler on PATH")
        return 77
    invalid(lambda: ExecutorRegistry(root / "missing-slangc"))
    shader = b'RWStructuredBuffer<uint> result; [shader("compute")] [numthreads(1,1,1)] void main(uint3 id : SV_DispatchThreadID) { result[id.x] = id.x + 7; }'
    settings = {"entry": "main", "target": "spirv", "stage": "compute", "profile": "sm_6_0"}
    payload = independent(root, "shader", [shader, shader], settings, compiler)
    words = struct.unpack("<" + "I" * (len(payload)//4), payload)
    assert words[0] == 0x07230203 and len(words) >= 5
    at, operations, compute = 5, set(), False
    while at < len(words):
        count, opcode = words[at] >> 16, words[at] & 65535
        assert count > 0 and at + count <= len(words), "well-framed SPIR-V instructions"
        operations.add(opcode)
        if opcode == 15:
            compute = words[at+1] == 5
        at += count
    assert at == len(words) and compute and {15, 21, 54, 71} <= operations
    if validator := shutil.which("spirv-val"):
        output = root / "actual.spv"
        output.write_bytes(payload)
        result = subprocess.run([validator, str(output)], capture_output=True, timeout=5)
        assert result.returncode == 0, "real compiler SPIR-V validation"
        print("External spirv-val acceptance passed")
    registry = ExecutorRegistry(compiler)
    capability = next(c for c in registry.capabilities() if c["kind"] == "shader")
    job = {**capability, "settings": settings}
    invalid(lambda: registry.execute(job, b'#include "/external.slang"\n' + shader))
    invalid(lambda: registry.execute(job, b'import unexpected;\n' + shader))
    invalid(lambda: registry.execute(job, b"this is not a valid compute shader"))
    invalid(lambda: registry.execute(dict(job, settings=dict(settings, command="untrusted")), shader))
    print("Actual Slang SPIR-V workers, fingerprint admission and deterministic binary acceptance passed")
    return 0


def main():
    with tempfile.TemporaryDirectory() as directory:
        root = Path(directory)
        if len(sys.argv) > 1 and sys.argv[1] == "shader":
            return shader_acceptance(root)
        mesh_acceptance(root)
    print("CPU merged geometry, inverse normals, mirrored winding, migration and worker acceptance passed")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
