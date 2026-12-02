#!/usr/bin/env python3
"""Authenticated leased raw-cook work using the production Shared DDC reference service."""

from __future__ import annotations

import argparse
from contextlib import closing, contextmanager
import hmac
import http.client
import json
import os
from pathlib import Path
import re
import secrets
import subprocess
import sys
import time
import urllib.error
import urllib.request

from NexoraTool import canonical_bytes, distributed_work_unit
from ProductionExecutors import ExecutorRegistry, MAX_RESULT, decode_json
from SharedDdc import (KEY, ArtifactStore, DdcServer, Handler, HttpSharedDdc,
                       content_address, read_token)


MAX_INPUT = 1024 * 1024
MAX_JSON = 128 * 1024
WORKER_ID = re.compile(r"[A-Za-z0-9_.-]{1,64}")
LEASE_ID = re.compile(r"[0-9a-f]{32}")


class Fault(RuntimeError):
    def __init__(self, status, message):
        super().__init__(message)
        self.status = status


def executor_key(job):
    return canonical_bytes([job[name] for name in ("kind", "tool", "tool_version")]).decode()


class WorkQueue:
    """Single-coordinator ownership, independent request transactions, no execution under DB locks."""

    def __init__(self, store, *, lease_ms=5000, max_attempts=3, max_jobs=128, clock=time.monotonic, executors=None):
        if not 100 <= lease_ms <= 60000 or not 1 <= max_attempts <= 16 or not 1 <= max_jobs <= 4096:
            raise ValueError("invalid work queue bounds")
        self.store, self.lease_ms = store, lease_ms
        self.max_attempts, self.max_jobs, self.clock = max_attempts, max_jobs, clock
        self.executors = executors or ExecutorRegistry()
        self.lock = open(store.path.with_suffix(".coordinator.lock"), "a+b")
        try:
            if self.lock.seek(0, 2) == 0:
                self.lock.write(b"0")
                self.lock.flush()
            self.lock.seek(0)
            if os.name == "nt":
                import msvcrt
                msvcrt.locking(self.lock.fileno(), msvcrt.LK_NBLCK, 1)
            else:
                import fcntl
                fcntl.flock(self.lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
            with self.store._open() as db:
                db.execute("BEGIN IMMEDIATE")
                db.execute("CREATE TABLE IF NOT EXISTS jobs (id TEXT PRIMARY KEY, request BLOB NOT NULL, "
                           "state TEXT NOT NULL, attempt INTEGER NOT NULL DEFAULT 0, lease TEXT NOT NULL DEFAULT '', "
                           "worker TEXT NOT NULL DEFAULT '', deadline INTEGER NOT NULL DEFAULT 0, "
                           "address TEXT NOT NULL DEFAULT '', error TEXT NOT NULL DEFAULT '', "
                           "executor TEXT NOT NULL DEFAULT '')")
                if "executor" not in {row[1] for row in db.execute("PRAGMA table_info(jobs)")}:
                    db.execute("ALTER TABLE jobs ADD COLUMN executor TEXT NOT NULL DEFAULT ''")
                    for identity, request in db.execute("SELECT id,request FROM jobs").fetchall():
                        db.execute("UPDATE jobs SET executor=? WHERE id=?", (executor_key(decode_json(request)), identity))
                db.execute("CREATE INDEX IF NOT EXISTS jobs_ready ON jobs(state,executor,id)")
                # Monotonic deadlines belong to one coordinator lifetime. No old worker survives restart admission.
                db.execute("UPDATE jobs SET state=CASE WHEN attempt>=? THEN 'failed' ELSE 'queued' END, "
                           "lease='',worker='',deadline=0,error='coordinator_restarted' WHERE state='running'",
                           (max_attempts,))
        except BaseException:
            self.close()
            raise

    def close(self):
        self.lock.close()

    @contextmanager
    def _transaction(self):
        with self.store._open() as db:
            import sqlite3
            db.row_factory = sqlite3.Row
            db.execute("BEGIN IMMEDIATE")
            now = int(self.clock() * 1000)
            db.execute("UPDATE jobs SET state=CASE WHEN attempt>=? THEN 'failed' ELSE 'queued' END, "
                       "lease='',worker='',deadline=0,error='lease_expired' "
                       "WHERE state='running' AND deadline<=?", (self.max_attempts, now))
            yield db, now

    @staticmethod
    def _view(row):
        return {name: row[name] for name in ("id", "state", "attempt", "address", "error")}

    @staticmethod
    def _row(db, identity):
        if not isinstance(identity, str) or not KEY.fullmatch(identity):
            raise Fault(400, "invalid work identity")
        row = db.execute("SELECT * FROM jobs WHERE id=?", (identity,)).fetchone()
        if row is None:
            raise Fault(404, "work not found")
        return row

    def submit(self, job):
        fields = {"schema_version", "work_id", "kind", "tool", "tool_version", "inputs", "settings"}
        if (not isinstance(job, dict) or set(job) != fields or type(job["schema_version"]) is not int or
                job["schema_version"] != 1 or not isinstance(job["settings"], dict) or
                not isinstance(job["inputs"], list) or len(job["inputs"]) != 1):
            raise Fault(400, "invalid work descriptor")
        if not self.executors.accepts(job):
            raise Fault(400, "unsupported executor")
        try:
            if len(json.dumps(job["settings"], allow_nan=False).encode()) > 16384:
                raise ValueError("settings limit")
            if decode_json(canonical_bytes(job["settings"])) != job["settings"]:
                raise ValueError("settings must preserve JSON identity")
            self.executors.validate_settings(job)
            expected = distributed_work_unit(job["kind"], job["tool"], job["tool_version"],
                                             job["inputs"], job["settings"])
        except (TypeError, ValueError, RecursionError):
            raise Fault(400, "invalid work identity") from None
        if job != expected:
            raise Fault(400, "work identity mismatch")
        encoded = canonical_bytes(expected)
        identity = expected["work_id"]
        with self._transaction() as (db, _):
            current = db.execute("SELECT * FROM jobs WHERE id=?", (identity,)).fetchone()
            if current is not None:
                if bytes(current["request"]) != encoded:
                    raise Fault(409, "work descriptor collision")
                return self._view(current)
            if db.execute("SELECT count(*) FROM jobs").fetchone()[0] >= self.max_jobs:
                raise Fault(507, "work queue full")
            address = job["inputs"][0]
            source = db.execute("SELECT address,payload FROM artifacts WHERE key=?", (address[7:],)).fetchone()
            if (source is None or source["address"] != address or len(source["payload"]) > MAX_INPUT or
                    content_address(source["payload"]) != address):
                raise Fault(400, "missing or invalid input snapshot")
            db.execute("INSERT INTO jobs(id,request,state,executor) VALUES (?,?,'queued',?)", (identity, encoded, executor_key(job)))
            return self._view(self._row(db, identity))

    def status(self, identity):
        with self._transaction() as (db, _):
            return self._view(self._row(db, identity))

    def lease(self, request):
        if (not isinstance(request, dict) or not {"worker"} <= set(request) or set(request) - {"worker", "executors"} or
                not isinstance(request["worker"], str) or not WORKER_ID.fullmatch(request["worker"])):
            raise Fault(400, "invalid worker identity")
        capabilities = request.get("executors", [{"kind": "cook", "tool": "raw", "tool_version": "1"}])
        if (not isinstance(capabilities, list) or not 1 <= len(capabilities) <= 8 or
                any(not isinstance(value, dict) or set(value) != {"kind", "tool", "tool_version"} or
                    any(not isinstance(v, str) or not 1 <= len(v) <= 128 for v in value.values()) for value in capabilities)):
            raise Fault(400, "invalid worker capabilities")
        keys = sorted({executor_key(value) for value in capabilities})
        with self._transaction() as (db, now):
            placeholders = ",".join("?" for _ in keys)
            row = db.execute("SELECT * FROM jobs WHERE state='queued' AND executor IN (" + placeholders + ") ORDER BY id LIMIT 1", keys).fetchone()
            if row is None:
                return None
            lease = secrets.token_hex(16)
            db.execute("UPDATE jobs SET state='running',attempt=attempt+1,lease=?,worker=?,deadline=?,error='' "
                       "WHERE id=?", (lease, request["worker"], now + self.lease_ms, row["id"]))
            return {"job": decode_json(row["request"]), "lease": lease, "worker": request["worker"],
                    "attempt": row["attempt"] + 1, "lease_milliseconds": self.lease_ms}

    @staticmethod
    def _matches(row, request):
        return (type(request.get("attempt")) is int and request["attempt"] == row["attempt"] and
                request.get("worker") == row["worker"] and isinstance(request.get("lease"), str) and
                LEASE_ID.fullmatch(request["lease"]) and hmac.compare_digest(request["lease"], row["lease"]))

    def complete(self, identity, request):
        if (not isinstance(request, dict) or set(request) != {"worker", "lease", "attempt", "address", "payload_hex"} or
                not isinstance(request["payload_hex"], str) or len(request["payload_hex"]) > 2 * MAX_RESULT or
                len(request["payload_hex"]) % 2 or not re.fullmatch(r"[0-9a-f]*", request["payload_hex"])):
            raise Fault(400, "invalid result")
        payload = bytes.fromhex(request["payload_hex"])
        if request["address"] != content_address(payload):
            raise Fault(400, "result digest mismatch")
        with self._transaction() as (db, _):
            row = self._row(db, identity)
            if not self._matches(row, request) or row["state"] not in {"running", "complete"}:
                raise Fault(409, "stale result")
            if row["state"] == "complete" and row["address"] != request["address"]:
                raise Fault(409, "completion collision")
            # Publication and terminal work state commit together, after lease/cancellation validation.
            code = self.store.put_transaction(db, identity, request["address"], payload)
            if code not in (200, 201):
                raise Fault(code, "artifact publication rejected")
            db.execute("UPDATE jobs SET state='complete',address=?,deadline=0,error='' WHERE id=?",
                       (request["address"], identity))
            return self._view(self._row(db, identity))

    def fail(self, identity, request):
        if (not isinstance(request, dict) or set(request) != {"worker", "lease", "attempt", "error"} or
                request["error"] not in ("execution_failed", "input_unavailable", "output_invalid")):
            raise Fault(400, "invalid failure report")
        with self._transaction() as (db, _):
            row = self._row(db, identity)
            if row["state"] != "running" or not self._matches(row, request):
                raise Fault(409, "stale failure")
            state = "failed" if row["attempt"] >= self.max_attempts else "queued"
            db.execute("UPDATE jobs SET state=?,lease='',worker='',deadline=0,error=? WHERE id=?",
                       (state, request["error"], identity))
            return self._view(self._row(db, identity))

    def cancel(self, identity, request):
        if request != {}:
            raise Fault(400, "invalid cancellation")
        with self._transaction() as (db, _):
            row = self._row(db, identity)
            if row["state"] not in {"queued", "running", "cancelled"}:
                raise Fault(409, "work already terminal")
            db.execute("UPDATE jobs SET state='cancelled',lease='',worker='',deadline=0 WHERE id=?", (identity,))
            return self._view(self._row(db, identity))


class WorkHandler(Handler):
    def _read_json(self):
        lengths = self.headers.get_all("Content-Length", [])
        if (self.headers.get_all("Transfer-Encoding") or len(lengths) != 1 or
                not re.fullmatch(r"[0-9]{1,10}", lengths[0])):
            raise Fault(400, "invalid request framing")
        size = int(lengths[0])
        limit = 2*MAX_RESULT + 4096 if re.fullmatch(r"/v1/jobs/[0-9a-f]{64}/complete", self.path) else MAX_JSON
        if size > limit:
            raise Fault(413, "request too large")
        data = self.rfile.read(size)
        if len(data) != size:
            raise Fault(400, "truncated request")
        try:
            return decode_json(data)
        except (ValueError, RecursionError):
            raise Fault(400, "invalid JSON") from None

    def do_GET(self):
        if self.path.startswith("/v1/artifacts/"):
            return super().do_GET()
        if not self._authenticated():
            return
        match = re.fullmatch(r"/v1/jobs/([0-9a-f]{64})", self.path)
        if not match or self.headers.get_all("Transfer-Encoding") or self.headers.get_all("Content-Length", []) not in ([], ["0"]):
            self._reply(400)
            return
        try:
            self._reply(200, canonical_bytes(self.server.queue.status(match[1])))
        except Fault as error:
            self._reply(error.status)

    def do_POST(self):
        if not self._authenticated():
            return
        try:
            request = self._read_json()
            if self.path == "/v1/jobs":
                result = self.server.queue.submit(request)
            elif self.path == "/v1/lease":
                result = self.server.queue.lease(request)
            else:
                match = re.fullmatch(r"/v1/jobs/([0-9a-f]{64})/(complete|fail|cancel)", self.path)
                if not match:
                    raise Fault(400, "invalid work route")
                result = getattr(self.server.queue, match[2])(match[1], request)
            self._reply(200, canonical_bytes(result))
        except Fault as error:
            self._reply(error.status)


class JobsClient:
    def __init__(self, url, token_file):
        self.artifacts = HttpSharedDdc(url, token_file, timeout=1, max_artifact_bytes=MAX_INPUT)

    def call(self, path, body=None):
        request = urllib.request.Request(self.artifacts.url + path,
            data=canonical_bytes(body) if body is not None else None,
            headers={"Authorization": "Bearer " + self.artifacts.token, "Content-Type": "application/json"},
            method="POST" if body is not None else "GET")
        try:
            with self.artifacts.opener.open(request, timeout=1) as response:
                data = response.read(MAX_JSON + 1)
                if len(data) > MAX_JSON:
                    raise Fault(502, "oversized coordinator response")
                return decode_json(data)
        except urllib.error.HTTPError as error:
            code = error.code
            error.close()
            raise Fault(code, "coordinator request rejected") from None
        except (OSError, urllib.error.URLError, http.client.HTTPException):
            raise Fault(503, "coordinator unavailable") from None
        except (ValueError, RecursionError):
            raise Fault(502, "invalid coordinator response") from None


def execute_once(client, worker, executors=None):
    executors = executors or ExecutorRegistry()
    leased = client.call("/v1/lease", {"worker": worker, "executors": executors.capabilities()})
    if leased is None:
        return {"state": "idle"}
    job = leased["job"]
    route = "/v1/jobs/" + job["work_id"]
    reply = {name: leased[name] for name in ("worker", "lease", "attempt")}
    try:
        source = client.artifacts.get(job["inputs"][0][7:])
        if source is None or source[0] != job["inputs"][0] or content_address(source[1]) != source[0]:
            raise RuntimeError("input unavailable")
    except RuntimeError:
        return client.call(route + "/fail", {**reply, "error": "input_unavailable"})
    try:
        payload = executors.execute(job, source[1])
    except (OSError, subprocess.TimeoutExpired, RuntimeError):
        return client.call(route + "/fail", {**reply, "error": "execution_failed"})
    except (ValueError, KeyError, TypeError, RecursionError):
        return client.call(route + "/fail", {**reply, "error": "output_invalid"})
    return client.call(route + "/complete", {**reply, "address": content_address(payload),
                                             "payload_hex": payload.hex()})


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest="command", required=True)
    server = commands.add_parser("serve")
    server.add_argument("--root", type=Path, required=True)
    server.add_argument("--token-file", type=Path, required=True)
    server.add_argument("--port", type=int, default=0)
    server.add_argument("--lease-ms", type=int)
    server.add_argument("--max-attempts", type=int, default=3)
    server.add_argument("--max-jobs", type=int, default=128)
    worker = commands.add_parser("worker")
    worker.add_argument("--url", required=True)
    worker.add_argument("--token-file", type=Path, required=True)
    worker.add_argument("--worker-id", required=True)
    worker.add_argument("--once", action="store_true")
    server.add_argument("--slangc", type=Path)
    worker.add_argument("--slangc", type=Path)
    args = parser.parse_args()
    try:
        executors = ExecutorRegistry(args.slangc)
        if args.command == "serve":
            store = ArtifactStore(args.root)
            lease_ms = args.lease_ms if args.lease_ms is not None else (15000 if args.slangc else 5000)
            with closing(WorkQueue(store, lease_ms=lease_ms, max_attempts=args.max_attempts,
                                   max_jobs=args.max_jobs, executors=executors)) as work:
                with DdcServer(("127.0.0.1", args.port), store, read_token(args.token_file), handler=WorkHandler) as http:
                    http.queue = work
                    print(json.dumps({"schema_version": 1, "port": http.server_port}), flush=True)
                    http.serve_forever(poll_interval=0.1)
        else:
            if not WORKER_ID.fullmatch(args.worker_id):
                raise ValueError("invalid worker identity")
            client = JobsClient(args.url, args.token_file)
            while True:
                try:
                    result = execute_once(client, args.worker_id, executors)
                except Fault as error:
                    result = {"state": "unavailable", "status": error.status}
                print(json.dumps(result, sort_keys=True), flush=True)
                if args.once:
                    return 0 if result["state"] in {"complete", "idle"} else 1
                time.sleep(0.1)
    except KeyboardInterrupt:
        return 0
    except (OSError, ValueError, RuntimeError):
        print("distributed build startup failed", file=sys.stderr)
        return 2


if __name__ == "__main__":
    raise SystemExit(main())
