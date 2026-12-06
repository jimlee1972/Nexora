#!/usr/bin/env python3
"""Real-process Shared DDC integration, persistence and failure acceptance."""

from concurrent.futures import ThreadPoolExecutor
from contextlib import closing, contextmanager
import hashlib
import http.client
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import json
from pathlib import Path
import queue
import secrets
import sqlite3
import subprocess
import sys
import tempfile
import threading
from unittest import mock

import NexoraTool as tool
from SharedDdc import ArtifactStore, DdcServer, HttpSharedDdc, MAX_ARTIFACT_BYTES, content_address


DIRECTORY = Path(__file__).resolve().parent


def stop_service(process):
    if process.poll() is None:
        process.terminate()
    try:
        process.wait(timeout=5)
    except subprocess.TimeoutExpired:
        process.kill()
        process.wait(timeout=5)


@contextmanager
def service(root, token_file, *extra, program="SharedDdc.py", prefix=(), after_stop=None):
    process = subprocess.Popen(
        [sys.executable, str(DIRECTORY / program), *prefix, "--root", str(root),
         "--token-file", str(token_file), *extra],
        stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
    ready = queue.Queue()
    threading.Thread(target=lambda: ready.put(process.stdout.readline()), daemon=True).start()
    try:
        try:
            line = ready.get(timeout=10)
        except queue.Empty as error:
            stop_service(process)
            raise RuntimeError(f"{program} readiness timed out; exit={process.returncode}; "
                               f"stderr={process.stderr.read(8192)!r}") from error
        if not line:
            stop_service(process)
            raise RuntimeError(f"{program} exited before readiness; exit={process.returncode}; "
                               f"stderr={process.stderr.read(8192)!r}")
        info = json.loads(line)
        yield f"http://127.0.0.1:{info['port']}", info["port"]
    finally:
        stop_service(process)
        if after_stop is not None and 'info' in locals():
            try:
                after_stop(program, token_file, process)
            except Exception:
                pass  # Diagnostics cannot replace the original assertion or teardown.
        process.stdout.close()
        process.stderr.close()


def key(data):
    return hashlib.sha256(data).hexdigest()


def expect_failure(call, exception=RuntimeError):
    try:
        call()
    except exception:
        return
    raise AssertionError("operation unexpectedly accepted")


def raw(port, token, method, target, body=None, headers=None):
    connection = http.client.HTTPConnection("127.0.0.1", port, timeout=5)
    try:
        connection.request(method, target, body, {"Authorization": "Bearer " + token,
                                                  **(headers or {})})
        response = connection.getresponse()
        result = response.status, response.read()
        return result
    finally:
        connection.close()


def import_command(source, local, url, token_file):
    result = subprocess.run(
        [sys.executable, str(DIRECTORY / "NexoraTool.py"), "cook", str(source),
         "--ddc", str(local), "--shared-ddc-url", url,
         "--shared-ddc-token-file", str(token_file)],
        capture_output=True, timeout=15, text=True)
    assert result.returncode == 0, "production command failed"
    return json.loads(result.stdout)["results"][0]


def no_redirect(token_file):
    class Redirect(BaseHTTPRequestHandler):
        calls = 0

        def do_GET(self):
            type(self).calls += 1
            self.send_response(302)
            self.send_header("Location", "/credential-sink")
            self.send_header("Content-Length", "0")
            self.end_headers()

        def log_message(self, *args):
            pass

    with ThreadingHTTPServer(("127.0.0.1", 0), Redirect) as server:
        thread = threading.Thread(target=server.serve_forever, daemon=True)
        thread.start()
        try:
            client = HttpSharedDdc(f"http://127.0.0.1:{server.server_port}", token_file)
            expect_failure(lambda: client.get(key(b"redirect")))
            assert Redirect.calls == 1, "redirect must not forward credentials"
        finally:
            server.shutdown()
            thread.join(timeout=5)


def main():
    with tempfile.TemporaryDirectory() as directory:
        root = Path(directory)
        token_file = root / "token"
        token = secrets.token_hex(32)
        token_file.write_text(token)
        token_file.chmod(0o600)
        # Numeric binding must not depend on ambient DNS availability or latency.
        with mock.patch("socket.getfqdn", side_effect=AssertionError("unexpected reverse DNS")):
            with DdcServer(("127.0.0.1", 0), ArtifactStore(root / "numeric-bind"), token) as server:
                assert server.server_name == "127.0.0.1" and server.server_port > 0
        no_redirect(token_file)
        payload, other = b"artifact-source", b"collision"
        identity = key(payload)
        source = root / "asset.json"
        source.write_text('{"value":7}\n')
        for bad in ("http://example.com", "http://localhost", "ftp://127.0.0.1",
                    "https://user:password@example.com", "https://example.com/path",
                    "https://example.com?token=not-allowed"):
            expect_failure(lambda: HttpSharedDdc(bad, token_file), ValueError)

        with service(root / "service", token_file) as (url, port):
            remote = HttpSharedDdc(url, token_file)
            assert remote.get(identity) is None
            assert raw(port, "wrong", "GET", "/v1/artifacts/" + identity)[0] == 401
            # Concurrent identical writers coalesce; conflicting writers cannot overwrite them.
            with ThreadPoolExecutor(max_workers=8) as pool:
                list(pool.map(lambda _: remote.put(identity, content_address(payload), payload), range(16)))
            expect_failure(lambda: remote.put(identity, content_address(other), other))
            assert remote.get(identity) == (content_address(payload), payload)
            assert raw(port, token, "GET", "/v1/artifacts/../escape")[0] == 400
            assert raw(port, token, "GET", "/v1/artifacts/" + identity + "?x=1")[0] == 400
            assert raw(port, token, "PUT", "/v1/artifacts/" + key(other), other,
                       {"X-Artifact-Address": content_address(payload)})[0] == 400
            # Reject declared oversize before reading/allocating its body.
            assert raw(port, token, "PUT", "/v1/artifacts/" + identity, None,
                       {"Content-Length": str(MAX_ARTIFACT_BYTES + 1),
                        "X-Artifact-Address": content_address(payload)})[0] == 413
            assert raw(port, token, "PUT", "/v1/artifacts/" + identity, b"",
                       {"Transfer-Encoding": "chunked"})[0] == 400
            for duplicate in ("Content-Length", "Authorization"):
                connection = http.client.HTTPConnection("127.0.0.1", port, timeout=5)
                try:
                    connection.putrequest("PUT", "/v1/artifacts/" + identity)
                    connection.putheader("Authorization", "Bearer " + token)
                    connection.putheader("Content-Length", "0")
                    connection.putheader("X-Artifact-Address", content_address(b""))
                    connection.putheader(duplicate, "0" if duplicate == "Content-Length" else "Bearer " + token)
                    connection.endheaders()
                    response = connection.getresponse()
                    assert response.status == (400 if duplicate == "Content-Length" else 401)
                    response.read()
                finally:
                    connection.close()
            expect_failure(lambda: remote.get("../bad"), ValueError)

            # Independent commandlets share the actual service and separate cold local caches.
            with ThreadPoolExecutor(max_workers=2) as pool:
                first, second = list(pool.map(
                    lambda name: import_command(source, root / name, url, token_file),
                    ("worker-a", "worker-b")))
            assert first["key"] == second["key"]
            assert first["artifact_sha256"] == second["artifact_sha256"]
            assert Path(first["artifact"]).read_bytes() == Path(second["artifact"]).read_bytes()
            artifact_key = first["key"]
            assert remote.get(artifact_key)[1] == Path(first["artifact"]).read_bytes()
            # A remote hit reaches the existing immutable local cache before import would run.
            cold = tool.SharedDerivedDataCache(tool.DerivedDataCache(root / "cold"), remote.get, remote.put)
            with mock.patch.object(tool.subprocess, "run", side_effect=AssertionError("cache hit spawned worker")):
                filled = tool.isolated_import(source, cold, {})
            assert filled["key"] == artifact_key
            assert Path(filled["artifact"]).read_bytes() == Path(first["artifact"]).read_bytes()

            # Conflicting concurrent local publishers retain exactly one complete artifact.
            local = tool.DerivedDataCache(root / "race")
            def publish(data):
                try:
                    local.store(identity, data)
                    return True
                except RuntimeError:
                    return False
            with ThreadPoolExecutor(max_workers=2) as pool:
                assert sum(pool.map(publish, (payload, other))) == 1
            assert local.load(identity) in (payload, other)
            assert not list((root / "race").rglob("*.tmp"))

        # Complete service restart must retain the committed mapping.
        with service(root / "service", token_file) as (url, _):
            restarted = HttpSharedDdc(url, token_file)
            assert restarted.get(identity) == (content_address(payload), payload)
            assert restarted.get(artifact_key)[1] == Path(first["artifact"]).read_bytes()
            offline_url = url
        # Outage must not stop either warm or cold local development.
        offline = HttpSharedDdc(offline_url, token_file, timeout=0.2)
        shared = tool.SharedDerivedDataCache(tool.DerivedDataCache(root / "cold"), offline.get, offline.put)
        assert shared.load(artifact_key) == Path(first["artifact"]).read_bytes()
        new_source = root / "offline.json"
        new_source.write_text('{"offline":true}\n')
        assert tool.isolated_import(new_source, shared, {})["ok"]

        with service(root / "quota", token_file, "--max-entries", "1", "--max-bytes", "4") as (url, port):
            limited = HttpSharedDdc(url, token_file)
            limited.put(key(b"one"), content_address(b"one"), b"one")
            limited.put(key(b"one"), content_address(b"one"), b"one")
            assert raw(port, token, "PUT", "/v1/artifacts/" + key(b"two"), b"two",
                       {"X-Artifact-Address": content_address(b"two")})[0] == 507
            assert limited.get(key(b"two")) is None
        # Disk corruption never becomes an authenticated remote fill.
        with closing(sqlite3.connect(root / "service" / "artifacts.sqlite3")) as db, db:
            db.execute("UPDATE artifacts SET payload=? WHERE key=?", (b"corrupt", identity))
        with service(root / "service", token_file) as (url, port):
            assert raw(port, token, "GET", "/v1/artifacts/" + identity)[0] == 500

    print("Shared DDC process, persistence, bounds, immutable collision and fallback acceptance passed")


if __name__ == "__main__":
    main()
