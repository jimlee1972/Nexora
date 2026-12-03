#!/usr/bin/env python3
"""Bounded authenticated Shared DDC reference service and client (standard library only)."""

from __future__ import annotations

import argparse
from contextlib import contextmanager
import hashlib
import hmac
import http.client
import ipaddress
import json
import re
import sqlite3
import socketserver
import threading
import urllib.error
import urllib.parse
import urllib.request
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path


MAX_ARTIFACT_BYTES = 8 * 1024 * 1024
KEY = re.compile(r"[0-9a-f]{64}")
ADDRESS = re.compile(r"sha256:[0-9a-f]{64}")


def content_address(data: bytes) -> str:
    return "sha256:" + hashlib.sha256(data).hexdigest()


def read_token(path: Path) -> str:
    # Credentials never belong in URLs, process arguments, reports or service logs.
    if path.stat().st_size > 256:
        raise ValueError("invalid DDC token file")
    token = path.read_text(encoding="ascii").strip()
    if not re.fullmatch(r"[0-9a-fA-F]{64}", token):
        raise ValueError("DDC token must contain 32 random bytes encoded as hex")
    return token


def loopback(host: str) -> bool:
    try:
        return ipaddress.ip_address(host).is_loopback
    except ValueError:
        return False


class NoRedirect(urllib.request.HTTPRedirectHandler):
    def redirect_request(self, req, fp, code, msg, headers, newurl):
        return None


class HttpSharedDdc:
    """Synchronous callbacks for NexoraTool.SharedDerivedDataCache; no ambient proxy/redirects."""

    def __init__(self, url: str, token_file: Path, *, timeout: float = 5.0,
                 max_artifact_bytes: int = MAX_ARTIFACT_BYTES):
        parsed = urllib.parse.urlsplit(url)
        if (parsed.scheme not in {"https", "http"} or not parsed.hostname or
                parsed.username is not None or parsed.password is not None or
                parsed.path not in {"", "/"} or parsed.query or parsed.fragment or
                (parsed.scheme == "http" and not loopback(parsed.hostname))):
            raise ValueError("DDC URL requires HTTPS or numeric loopback HTTP with no credentials/path")
        if not 0 < timeout <= 60 or not 0 < max_artifact_bytes <= MAX_ARTIFACT_BYTES:
            raise ValueError("invalid DDC client bounds")
        self.url = url.rstrip("/")
        self.token = read_token(token_file)
        self.timeout = timeout
        self.max_bytes = max_artifact_bytes
        self.opener = urllib.request.build_opener(urllib.request.ProxyHandler({}), NoRedirect())

    def _request(self, key: str, payload: bytes | None = None, address: str | None = None):
        if not KEY.fullmatch(key):
            raise ValueError("invalid DDC derivation key")
        headers = {"Authorization": "Bearer " + self.token}
        if payload is not None:
            if len(payload) > self.max_bytes or address != content_address(payload):
                raise ValueError("invalid DDC artifact")
            headers.update({"Content-Type": "application/octet-stream", "X-Artifact-Address": address})
        request = urllib.request.Request(self.url + "/v1/artifacts/" + key, data=payload,
                                         headers=headers, method="GET" if payload is None else "PUT")
        try:
            with self.opener.open(request, timeout=self.timeout) as response:
                if payload is not None:
                    return None
                data = response.read(self.max_bytes + 1)
                if len(data) > self.max_bytes:
                    raise RuntimeError("DDC response exceeds artifact limit")
                # The SharedDerivedDataCache caller independently checks this digest before fill.
                return response.headers.get("X-Artifact-Address", ""), data
        except urllib.error.HTTPError as error:
            missing = payload is None and error.code == 404
            error.close()
            if missing:
                return None
            raise RuntimeError("DDC HTTP request rejected") from None
        except (OSError, urllib.error.URLError, http.client.HTTPException):
            raise RuntimeError("DDC service unavailable") from None

    def get(self, key: str):
        return self._request(key)

    def put(self, key: str, address: str, payload: bytes):
        return self._request(key, payload, address)


class ArtifactStore:
    """Immutable transactional SQLite mapping, with one bounded connection per operation."""

    def __init__(self, root: Path, *, max_bytes: int = 256 * 1024 * 1024,
                 max_entries: int = 4096):
        if max_bytes <= 0 or max_entries <= 0:
            raise ValueError("invalid DDC storage bounds")
        root.mkdir(parents=True, exist_ok=True)
        self.path = root / "artifacts.sqlite3"
        self.max_bytes, self.max_entries = max_bytes, max_entries
        with self._open() as db:
            db.execute("CREATE TABLE IF NOT EXISTS artifacts (key TEXT PRIMARY KEY, "
                       "address TEXT NOT NULL, payload BLOB NOT NULL)")

    @contextmanager
    def _open(self):
        db = sqlite3.connect(self.path, timeout=5)
        try:
            with db:
                yield db
        finally:
            db.close()

    def get(self, key: str):
        with self._open() as db:
            return db.execute("SELECT address,payload FROM artifacts WHERE key=?", (key,)).fetchone()

    def put(self, key: str, address: str, payload: bytes) -> int:
        with self._open() as db:
            db.execute("BEGIN IMMEDIATE")
            return self.put_transaction(db, key, address, payload)

    def put_transaction(self, db, key: str, address: str, payload: bytes) -> int:
        """Caller must hold a write transaction on this store's database."""
        current = db.execute("SELECT address,payload FROM artifacts WHERE key=?", (key,)).fetchone()
        if current is not None:
            return 200 if tuple(current) == (address, payload) else 409
        count, size = db.execute("SELECT count(*),coalesce(sum(length(payload)),0) FROM artifacts").fetchone()
        if count >= self.max_entries or size + len(payload) > self.max_bytes:
            return 507
        db.execute("INSERT INTO artifacts VALUES (?,?,?)", (key, address, payload))
        return 201


class DdcServer(ThreadingHTTPServer):
    daemon_threads = True

    def __init__(self, address, store: ArtifactStore, token: str, *, max_clients: int = 16,
                 max_artifact_bytes: int = MAX_ARTIFACT_BYTES, handler=None):
        if not 1 <= max_clients <= 128 or not 0 < max_artifact_bytes <= MAX_ARTIFACT_BYTES:
            raise ValueError("invalid DDC service bounds")
        self.store, self.token, self.max_bytes = store, token, max_artifact_bytes
        self.slots = threading.BoundedSemaphore(max_clients)
        super().__init__(address, handler or Handler)

    def server_bind(self):
        # The service binds a numeric endpoint. HTTPServer's default reverse DNS
        # lookup is unnecessary and can block readiness on offline macOS runners.
        socketserver.TCPServer.server_bind(self)
        self.server_name, self.server_port = self.server_address[:2]

    def get_request(self):
        connection, address = super().get_request()
        connection.settimeout(10)
        return connection, address

    def process_request(self, request, client_address):
        if not self.slots.acquire(blocking=False):
            self.shutdown_request(request)
            return
        try:
            super().process_request(request, client_address)
        except BaseException:
            self.slots.release()
            raise

    def process_request_thread(self, request, client_address):
        try:
            super().process_request_thread(request, client_address)
        finally:
            self.slots.release()

    def handle_error(self, request, client_address):
        # Do not print request headers or credential-bearing tracebacks.
        pass


class Handler(BaseHTTPRequestHandler):
    server_version = "NexoraDDC/1"

    def log_message(self, *args):
        pass

    def _reply(self, code, payload=b"", address=None):
        self.send_response(code)
        self.send_header("Content-Type", "application/octet-stream")
        self.send_header("Content-Length", str(len(payload)))
        self.send_header("Connection", "close")
        if address is not None:
            self.send_header("X-Artifact-Address", address)
        self.end_headers()
        self.close_connection = True
        self.wfile.write(payload)

    def _authenticated(self):
        credentials = self.headers.get_all("Authorization", [])
        if len(credentials) != 1 or not hmac.compare_digest(
                credentials[0].encode("utf-8"), ("Bearer " + self.server.token).encode("ascii")):
            self._reply(401)
            return False
        return True

    def _handle(self, write: bool):
        if not self._authenticated():
            return
        match = re.fullmatch(r"/v1/artifacts/([0-9a-f]{64})", self.path)
        lengths = self.headers.get_all("Content-Length", [])
        if not match or self.headers.get_all("Transfer-Encoding"):
            self._reply(400)
            return
        key = match[1]
        if write:
            addresses = self.headers.get_all("X-Artifact-Address", [])
            if (len(lengths) != 1 or not re.fullmatch(r"[0-9]{1,10}", lengths[0]) or
                    len(addresses) != 1 or not ADDRESS.fullmatch(addresses[0])):
                self._reply(400)
                return
            length = int(lengths[0])
            if length > self.server.max_bytes:
                self._reply(413)
                return
            payload = self.rfile.read(length)
            if len(payload) != length or content_address(payload) != addresses[0]:
                self._reply(400)
                return
            self._reply(self.server.store.put(key, addresses[0], payload))
        else:
            if lengths and (len(lengths) != 1 or lengths[0] != "0"):
                self._reply(400)
                return
            artifact = self.server.store.get(key)
            if artifact is None:
                self._reply(404)
            elif artifact[0] != content_address(artifact[1]):
                self._reply(500)
            else:
                self._reply(200, artifact[1], artifact[0])

    def do_GET(self):
        self._handle(False)

    def do_PUT(self):
        self._handle(True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--root", type=Path, required=True)
    parser.add_argument("--token-file", type=Path, required=True)
    parser.add_argument("--host", default="127.0.0.1")
    parser.add_argument("--port", type=int, default=0)
    parser.add_argument("--max-bytes", type=int, default=256 * 1024 * 1024)
    parser.add_argument("--max-entries", type=int, default=4096)
    args = parser.parse_args()
    # Plain HTTP is deliberately confined to loopback, including deployment behind a TLS proxy.
    if not loopback(args.host) or ":" in args.host:
        parser.error("reference service requires an IPv4 loopback bind; use a TLS reverse proxy remotely")
    token = read_token(args.token_file)
    store = ArtifactStore(args.root, max_bytes=args.max_bytes, max_entries=args.max_entries)
    with DdcServer((args.host, args.port), store, token) as server:
        print(json.dumps({"schema_version": 1, "port": server.server_port}), flush=True)
        try:
            server.serve_forever(poll_interval=0.1)
        except KeyboardInterrupt:
            pass


if __name__ == "__main__":
    main()
