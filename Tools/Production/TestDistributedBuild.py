#!/usr/bin/env python3
"""Leases, transactional completion and actual independent raw-cook worker acceptance."""

from concurrent.futures import ThreadPoolExecutor
from contextlib import closing
import json
from pathlib import Path
import secrets
import subprocess
import sys
import tempfile
import threading
import time

from DistributedBuild import Fault, JobsClient, MAX_INPUT, WorkQueue
from NexoraTool import distributed_work_unit, worker_request
from SharedDdc import ArtifactStore, HttpSharedDdc, content_address
from TestSharedDdc import DIRECTORY, raw, service
from DistributedBuildFailureEvidence import FailureEvidence


_failure_evidence = None


def _retain_evidence(stage, *args):
    if _failure_evidence is None:
        return
    try:
        path = getattr(_failure_evidence, stage)(*args)
        print("Distributed " + stage + " failure evidence: " +
              (path.name if isinstance(path, Path) else "unavailable"), file=sys.stderr)
    except Exception:
        pass  # Postmortem failures cannot replace the original assertion/exception.


def rejected(call, status):
    try:
        call()
    except Fault as error:
        assert error.status == status, "unexpected rejection category"
        return
    raise AssertionError("invalid work operation accepted")


def descriptor(source, settings=None):
    return distributed_work_unit("cook", "raw", "1", [content_address(source)], settings or {})


def publish(store, source):
    address = content_address(source)
    assert store.put(address[7:], address, source) in (200, 201)


def completion(lease, payload=b"result"):
    return {**{name: lease[name] for name in ("worker", "attempt", "lease")},
            "payload_hex": payload.hex(), "address": content_address(payload)}


def unit(root):
    clock = [0.0]
    store = ArtifactStore(root / "unit")
    source = b"immutable-source"
    publish(store, source)
    first = descriptor(source)
    with closing(WorkQueue(store, lease_ms=200, max_attempts=2, clock=lambda: clock[0])) as queue:
        try:
            duplicate = WorkQueue(store)
        except OSError:
            pass
        else:
            duplicate.close()
            raise AssertionError("second coordinator admitted")
        with ThreadPoolExecutor(max_workers=8) as pool:
            rows = list(pool.map(lambda _: queue.submit(first), range(16)))
        assert all(row["id"] == first["work_id"] for row in rows)
        with ThreadPoolExecutor(max_workers=8) as pool:
            leases = list(pool.map(lambda i: queue.lease({"worker": f"worker-{i}"}), range(16)))
        leased = [value for value in leases if value is not None]
        assert len(leased) == 1, "one live lease per deterministic work identity"
        done = completion(leased[0])
        assert queue.complete(first["work_id"], done)["state"] == "complete"
        assert queue.complete(first["work_id"], done)["state"] == "complete", "completion response loss retry"
        assert store.get(first["work_id"])[1] == b"result"
        rejected(lambda: queue.cancel(first["work_id"], {}), 409)
        rejected(lambda: queue.complete(first["work_id"], completion(leased[0], b"different")), 409)

        second = descriptor(source, {"quality": "second"})
        queue.submit(second)
        old = queue.lease({"worker": "old"})
        clock[0] += 0.201
        fresh = queue.lease({"worker": "fresh"})
        assert fresh["attempt"] == 2 and fresh["lease"] != old["lease"]
        rejected(lambda: queue.complete(second["work_id"], completion(old, b"late")), 409)
        assert store.get(second["work_id"]) is None
        wrong = completion(fresh)
        wrong["address"] = content_address(b"wrong")
        rejected(lambda: queue.complete(second["work_id"], wrong), 400)
        assert queue.cancel(second["work_id"], {})["state"] == "cancelled"
        rejected(lambda: queue.complete(second["work_id"], completion(fresh)), 409)
        assert store.get(second["work_id"]) is None, "cancellation must prevent publication"

        third = descriptor(source, {"quality": "retry-limit"})
        queue.submit(third)
        for attempt in (1, 2):
            current = queue.lease({"worker": "failing"})
            report = {name: current[name] for name in ("worker", "attempt", "lease")}
            state = queue.fail(third["work_id"], {**report, "error": "execution_failed"})
            assert state["attempt"] == attempt
        assert state["state"] == "failed" and queue.lease({"worker": "idle"}) is None

        late_job = descriptor(source, {"deadline": True})
        queue.submit(late_job)
        late_lease = queue.lease({"worker": "late"})
        clock[0] += 0.201
        rejected(lambda: queue.complete(late_job["work_id"], completion(late_lease)), 409)
        assert store.get(late_job["work_id"]) is None, "expiry must precede result admission"
        queue.cancel(late_job["work_id"], {})

        for index in range(8):
            raced = descriptor(source, {"race": index})
            queue.submit(raced)
            race_lease = queue.lease({"worker": "race-worker"})
            barrier = threading.Barrier(2)
            def race(complete):
                barrier.wait(timeout=5)
                try:
                    if complete:
                        queue.complete(raced["work_id"], completion(race_lease, b"raced"))
                    else:
                        queue.cancel(raced["work_id"], {})
                    return True
                except Fault as error:
                    assert error.status == 409
                    return False
            with ThreadPoolExecutor(max_workers=2) as pool:
                assert sum(pool.map(race, (True, False))) == 1
            result = queue.status(raced["work_id"])
            artifact = store.get(raced["work_id"])
            assert (result["state"] == "complete" and artifact[1] == b"raced") or (
                result["state"] == "cancelled" and artifact is None)

        restart = descriptor(source, {"quality": "restart"})
        queue.submit(restart)
        before = queue.lease({"worker": "before-restart"})
    with closing(WorkQueue(store, lease_ms=200, max_attempts=2, clock=lambda: clock[0])) as restarted:
        assert restarted.status(first["work_id"])["state"] == "complete"
        assert restarted.status(second["work_id"])["state"] == "cancelled"
        after = restarted.lease({"worker": "after-restart"})
        assert after["attempt"] == 2
        rejected(lambda: restarted.complete(restart["work_id"], completion(before)), 409)
        clock[0] += 0.201
        assert restarted.status(restart["work_id"])["state"] == "failed"
        invalid = dict(first, work_id="0" * 64)
        rejected(lambda: restarted.submit(invalid), 400)
        rejected(lambda: restarted.submit(dict(first, command="untrusted-command")), 400)
        shader = distributed_work_unit("shader", "slang", "1", first["inputs"], {})
        rejected(lambda: restarted.submit(shader), 400)
        rejected(lambda: restarted.submit(descriptor(b"missing")), 400)
        rejected(lambda: restarted.submit(descriptor(source, {"bad": float("nan")})), 400)

    quota = ArtifactStore(root / "quota", max_entries=1)
    publish(quota, source)
    with closing(WorkQueue(quota, max_jobs=1)) as queue:
        queue.submit(first)
        lease = queue.lease({"worker": "quota-worker"})
        rejected(lambda: queue.complete(first["work_id"], completion(lease)), 507)
        assert queue.status(first["work_id"])["state"] == "running"
        assert quota.get(first["work_id"]) is None, "no partial terminal state on storage rejection"
        rejected(lambda: queue.submit(second), 507)
    large = ArtifactStore(root / "large")
    payload = b"x" * (MAX_INPUT + 1)
    publish(large, payload)
    with closing(WorkQueue(large)) as queue:
        rejected(lambda: queue.submit(descriptor(payload)), 400)

    collisions = ArtifactStore(root / "collision")
    publish(collisions, source)
    with closing(WorkQueue(collisions)) as queue:
        queue.submit(first)
        lease = queue.lease({"worker": "collision-worker"})
        collisions.put(first["work_id"], content_address(b"existing"), b"existing")
        rejected(lambda: queue.complete(first["work_id"], completion(lease)), 409)
        assert queue.status(first["work_id"])["state"] == "running"
        assert collisions.get(first["work_id"])[1] == b"existing"


def worker(url, token_file, identity, expected_exit=0):
    process = None
    try:
        process = subprocess.run([sys.executable, str(DIRECTORY / "DistributedBuild.py"), "worker",
            "--url", url, "--token-file", str(token_file), "--worker-id", identity, "--once"],
            capture_output=True, text=True, timeout=15)
        if _failure_evidence is not None:
            try:
                _failure_evidence.completed_worker(identity, expected_exit, process)
            except Exception:
                pass  # Observation cannot change the original exit/JSON/caller assertions.
        assert process.returncode == expected_exit, "unexpected independent worker exit"
        return json.loads(process.stdout)
    except Exception as error:
        _retain_evidence('worker', identity, expected_exit, process, error)
        raise


def processes(root):
    token_file = root / "token"
    token_file.write_text(secrets.token_hex(32))
    token_file.chmod(0o600)
    server_root = root / "service"
    extra = {"program": "DistributedBuild.py", "prefix": ("serve",)}
    with service(server_root, token_file, "--lease-ms", "3000",
                 after_stop=_failure_evidence.stopped_service if _failure_evidence is not None else None,
                 **extra) as (url, port):
        client = JobsClient(url, token_file)
        token = token_file.read_text()
        assert raw(port, "invalid", "POST", "/v1/lease", b'{"worker":"bad"}')[0] == 401
        assert raw(port, token, "POST", "/v1/lease", b'{"worker":"one","worker":"two"}')[0] == 400
        assert raw(port, token, "POST", "/v1/lease", b"", {"Transfer-Encoding": "chunked"})[0] == 400
        assert raw(port, token, "POST", "/v1/lease", None, {"Content-Length": "131073"})[0] == 413
        jobs = []
        for index in range(2):
            source = f"source-{index}".encode()
            address = content_address(source)
            client.artifacts.put(address[7:], address, source)
            job = descriptor(source, {"quality": "high"})
            client.call("/v1/jobs", job)
            jobs.append((job, source))
        with ThreadPoolExecutor(max_workers=2) as pool:
            states = list(pool.map(lambda i: worker(url, token_file, f"process-{i}"), range(2)))
        assert all(state["state"] == "complete" and state["attempt"] == 1 for state in states)
        for job, source in jobs:
            actual = client.artifacts.get(job["work_id"])
            expected = bytes.fromhex(worker_request({"source_hex": source.hex(), "settings": job["settings"]})["artifact_hex"])
            assert actual == (content_address(expected), expected)
            assert client.call("/v1/jobs", job)["attempt"] == 1

        source = b"crash-and-recover"
        address = content_address(source)
        client.artifacts.put(address[7:], address, source)
        crashed_job = descriptor(source)
        client.call("/v1/jobs", crashed_job)
        crash = subprocess.run([sys.executable, "-c",
            "import json,os,sys; from DistributedBuild import JobsClient; "
            "from pathlib import Path; c=JobsClient(sys.argv[1],Path(sys.argv[2])); "
            "print(json.dumps(c.call('/v1/lease',{'worker':'crashed'})),flush=True); os._exit(70)",
            url, str(token_file)], cwd=DIRECTORY, capture_output=True, text=True, timeout=10)
        assert crash.returncode == 70
        old = json.loads(crash.stdout)
        assert old["job"]["work_id"] == crashed_job["work_id"]
        time.sleep(3.05)
        assert worker(url, token_file, "recovery")["attempt"] == 2
        rejected(lambda: client.call("/v1/jobs/" + crashed_job["work_id"] + "/complete", completion(old)), 409)
        # Leave one active lease to exercise a genuine coordinator process restart.
        restart_job = descriptor(source, {"restart": True})
        client.call("/v1/jobs", restart_job)
        prior = client.call("/v1/lease", {"worker": "previous-lifetime"})
    with service(server_root, token_file,
                 after_stop=_failure_evidence.stopped_service if _failure_evidence is not None else None,
                 **extra) as (url, _):
        client = JobsClient(url, token_file)
        rejected(lambda: client.call("/v1/jobs/" + restart_job["work_id"] + "/complete", completion(prior)), 409)
        state = worker(url, token_file, "after-server-restart")
        assert state["state"] == "complete" and state["attempt"] == 2
        failing = descriptor(source, {"simulate_crash": True})
        client.call("/v1/jobs", failing)
        for attempt in (1, 2, 3):
            state = worker(url, token_file, "failing-importer", expected_exit=1)
            assert state["attempt"] == attempt and state["error"] == "execution_failed"
        assert state["state"] == "failed"


def main():
    global _failure_evidence
    previous = _failure_evidence
    try:
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            _failure_evidence = FailureEvidence(root)
            try:
                unit(root)
                processes(root)
            except Exception as error:
                _retain_evidence('fixture', error)
                raise
    finally:
        _failure_evidence = previous
    print("Distributed cook leases, restart, cancellation, atomic publication and worker processes passed")


if __name__ == "__main__":
    main()
