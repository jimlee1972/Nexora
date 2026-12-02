#!/usr/bin/env python3
"""Signed data-only LiveOps generations with durable activation and explicit rollback policy."""

from __future__ import annotations

import argparse
from contextlib import contextmanager
from dataclasses import dataclass
import json
import os
from pathlib import Path
import re
import secrets
import shutil
import sqlite3
import stat
import tempfile
from types import MappingProxyType

from NexoraTool import PatchVerificationTransaction, REMOTE_CONTENT_KINDS, canonical_bytes, sha256, write_atomic
from ProductionExecutors import bounded_process


DOMAIN = b"Nexora.LiveOps.Manifest.v1\x00"
ED25519_SPKI = bytes.fromhex("302a300506032b6570032100")
MAX_DOCUMENT = 128 * 1024
MAX_FILE = 8 * 1024 * 1024
MAX_BUNDLE = 64 * 1024 * 1024
MAX_GENERATION = (1 << 63) - 1
HEX_KEY = re.compile(r"[0-9a-f]{64}")
LABEL = re.compile(r"[A-Za-z0-9][A-Za-z0-9_.-]{0,63}")
RESERVED = {"CON", "PRN", "AUX", "NUL", *(f"COM{i}" for i in range(1, 10)), *(f"LPT{i}" for i in range(1, 10))}


class LiveOpsError(RuntimeError):
    def __init__(self, code):
        super().__init__(code)
        self.code = code


def _fail(condition, code):
    if not condition:
        raise LiveOpsError(code)


def decode_document(data):
    _fail(isinstance(data, bytes) and len(data) <= MAX_DOCUMENT, "document_budget")
    def unique(pairs):
        result = {}
        for name, value in pairs:
            _fail(name not in result, "duplicate_json_field")
            result[name] = value
        return result
    def invalid(_):
        raise LiveOpsError("non_finite_json")
    try:
        return json.loads(data, object_pairs_hook=unique, parse_constant=invalid)
    except (ValueError, RecursionError):
        raise LiveOpsError("invalid_json") from None


def read_document(path):
    with Path(path).open("rb") as stream:
        data = stream.read(MAX_DOCUMENT + 1)
    _fail(len(data) <= MAX_DOCUMENT, "document_budget")
    return data


def _generation(value):
    _fail(type(value) is int and 1 <= value <= MAX_GENERATION, "invalid_generation")
    return value


def _path(value):
    _fail(isinstance(value, str) and 1 <= len(value) <= 240, "invalid_path")
    parts = value.split("/")
    _fail(len(parts) <= 8 and all(LABEL.fullmatch(p) and not p.endswith(".") and
          p.split(".")[0].upper() not in RESERVED for p in parts), "invalid_path")
    return value


def validate_manifest(manifest):
    _fail(isinstance(manifest, dict) and set(manifest) == {
        "schema_version", "application", "channel", "generation", "action", "rollback_of", "entries"}, "manifest_shape")
    _fail(type(manifest["schema_version"]) is int and manifest["schema_version"] == 1, "manifest_version")
    _fail(all(isinstance(manifest[n], str) and LABEL.fullmatch(manifest[n]) for n in ("application", "channel")), "manifest_context")
    generation = _generation(manifest["generation"])
    _fail(manifest["action"] in ("deploy", "rollback"), "manifest_action")
    if manifest["action"] == "deploy":
        _fail(manifest["rollback_of"] is None, "rollback_shape")
    else:
        _fail(_generation(manifest["rollback_of"]) < generation, "rollback_shape")
    entries = manifest["entries"]
    _fail(isinstance(entries, list) and 1 <= len(entries) <= 128, "entry_budget")
    paths, total = [], 0
    for entry in entries:
        _fail(isinstance(entry, dict) and set(entry) == {"path", "kind", "size", "sha256"}, "entry_shape")
        paths.append(_path(entry["path"]))
        _fail(isinstance(entry["kind"], str) and entry["kind"] in REMOTE_CONTENT_KINDS, "content_kind")
        _fail(type(entry["size"]) is int and 0 <= entry["size"] <= MAX_FILE, "file_budget")
        _fail(isinstance(entry["sha256"], str) and HEX_KEY.fullmatch(entry["sha256"]), "content_digest")
        total += entry["size"]
    _fail(paths == sorted(paths) and len({p.casefold() for p in paths}) == len(paths), "path_order_or_alias")
    _fail(total <= MAX_BUNDLE, "bundle_budget")
    return manifest


def manifest_for_payloads(application, channel, generation, payloads):
    """payloads maps each portable path to (allowed kind, immutable bytes)."""
    entries, data = [], {}
    _fail(isinstance(payloads, dict) and 1 <= len(payloads) <= 128, "entry_budget")
    for path in payloads:
        _path(path)
    for path, value in sorted(payloads.items()):
        _path(path)
        _fail(isinstance(value, (tuple, list)) and len(value) == 2, "payload_shape")
        kind, payload = value
        _fail(isinstance(payload, bytes) and len(payload) <= MAX_FILE, "file_budget")
        entries.append({"path": path, "kind": kind, "size": len(payload), "sha256": sha256(payload)})
        data[path] = payload
    manifest = validate_manifest({"schema_version": 1, "application": application, "channel": channel,
        "generation": generation, "action": "deploy", "rollback_of": None, "entries": entries})
    _verify_payloads(manifest, data)
    return canonical_bytes(manifest)


def _verify_payloads(manifest, payloads):
    _fail(isinstance(payloads, dict) and set(payloads) == {e["path"] for e in manifest["entries"]}, "payload_set")
    owned = {}
    for entry in manifest["entries"]:
        payload = payloads[entry["path"]]
        _fail(isinstance(payload, bytes) and len(payload) == entry["size"], "payload_size")
        owned[entry["path"]] = payload
    transaction = PatchVerificationTransaction({"schema_version": 1, "generation": manifest["generation"],
                                               "entries": manifest["entries"]}, owned)
    _fail(transaction.verify(), "payload_policy_or_integrity")
    return owned


def _payload_directory(root, manifest):
    root = Path(root).resolve(strict=True)
    _fail(root.is_dir(), "payload_directory")
    payloads = {}
    for entry in manifest["entries"]:
        path = root
        for part in entry["path"].split("/"):
            path = path / part
            _fail(not path.is_symlink(), "payload_symlink")
        _fail(path.resolve(strict=True).is_relative_to(root) and path.is_file(), "payload_path")
        with path.open("rb") as stream:
            payloads[entry["path"]] = stream.read(entry["size"] + 1)
        _fail(len(payloads[entry["path"]]) == entry["size"], "payload_size")
    return payloads


@dataclass(frozen=True)
class TrustPolicy:
    application: str
    channel: str
    keys: object

    def __init__(self, document):
        value = decode_document(document)
        _fail(isinstance(value, dict) and set(value) == {"schema_version", "application", "channel", "keys"}, "trust_shape")
        _fail(type(value["schema_version"]) is int and value["schema_version"] == 1, "trust_version")
        _fail(all(isinstance(value[n], str) and LABEL.fullmatch(value[n]) for n in ("application", "channel")), "trust_context")
        _fail(isinstance(value["keys"], list) and 1 <= len(value["keys"]) <= 16, "trust_key_budget")
        keys = {}
        for entry in value["keys"]:
            _fail(isinstance(entry, dict) and set(entry) == {"id", "public_key", "actions"}, "trust_key_shape")
            _fail(isinstance(entry["public_key"], str) and HEX_KEY.fullmatch(entry["public_key"]), "trust_public_key")
            public = bytes.fromhex(entry["public_key"])
            _fail(entry["id"] == sha256(public) and entry["id"] not in keys, "trust_key_id")
            actions = entry["actions"]
            _fail(isinstance(actions, list) and 1 <= len(actions) <= 2 and all(a in ("deploy", "rollback") for a in actions), "trust_actions")
            _fail(len(set(actions)) == len(actions), "trust_actions")
            keys[entry["id"]] = (public, frozenset(actions))
        object.__setattr__(self, "application", value["application"])
        object.__setattr__(self, "channel", value["channel"])
        object.__setattr__(self, "keys", MappingProxyType(keys))


def signed_message(key_id, manifest):
    return DOMAIN + canonical_bytes({"key_id": key_id, "manifest": manifest})


class OpenSSLBackend:
    """Pure Ed25519 through an explicitly selected vetted OpenSSL >=3 executable."""
    def __init__(self, executable):
        _fail(executable is not None, "backend_unavailable")
        resolved = shutil.which(str(executable))
        _fail(resolved is not None, "backend_unavailable")
        self.executable = str(Path(resolved).resolve(strict=True))
        version = self._run(["version"])
        match = re.match(rb"OpenSSL ([0-9]+)\.", version)
        _fail(match is not None and int(match[1]) >= 3, "backend_version")

    def _run(self, arguments):
        try:
            return bounded_process([self.executable, *arguments], data=b"", timeout=5, output_limit=4096)
        except (OSError, RuntimeError):
            raise LiveOpsError("crypto_rejected") from None

    def verify(self, public, message, signature):
        _fail(isinstance(public, bytes) and len(public) == 32 and isinstance(signature, bytes) and len(signature) == 64,
              "signature_shape")
        _fail(isinstance(message, bytes) and 0 < len(message) <= MAX_DOCUMENT + 1024, "message_budget")
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            (root / "public.der").write_bytes(ED25519_SPKI + public)
            (root / "message").write_bytes(message)
            (root / "signature").write_bytes(signature)
            self._run(["pkeyutl", "-verify", "-pubin", "-inkey", str(root / "public.der"), "-keyform", "DER",
                       "-rawin", "-in", str(root / "message"), "-sigfile", str(root / "signature")])
        return True

    def sign(self, manifest, private_key):
        path = Path(private_key)
        _fail(stat.S_ISREG(path.lstat().st_mode), "private_key_file")
        flags = os.O_RDONLY | getattr(os, "O_BINARY", 0) | getattr(os, "O_NOFOLLOW", 0) | getattr(os, "O_NONBLOCK", 0)
        descriptor = os.open(path, flags)
        try:
            metadata = os.fstat(descriptor)
            _fail(stat.S_ISREG(metadata.st_mode) and metadata.st_size <= 8192, "private_key_file")
            if os.name != "nt":
                _fail(metadata.st_uid == os.geteuid() and metadata.st_mode & 0o077 == 0, "private_key_permissions")
            key = os.read(descriptor, 8193)
            _fail(0 < len(key) <= 8192, "private_key_file")
        finally:
            os.close(descriptor)
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            temporary_key = root / "key.pem"
            descriptor = os.open(temporary_key, os.O_WRONLY | os.O_CREAT | os.O_EXCL | getattr(os, "O_BINARY", 0), 0o600)
            with os.fdopen(descriptor, "wb") as stream:
                stream.write(key)
            public_der = self._run(["pkey", "-in", str(temporary_key), "-pubout", "-outform", "DER"])
            _fail(len(public_der) == 44 and public_der.startswith(ED25519_SPKI), "private_key_algorithm")
            public = public_der[len(ED25519_SPKI):]
            key_id = sha256(public)
            message = signed_message(key_id, manifest)
            (root / "message").write_bytes(message)
            signature = self._run(["pkeyutl", "-sign", "-rawin", "-inkey", str(temporary_key), "-in", str(root / "message")])
            _fail(self.verify(public, message, signature) is True, "crypto_rejected")
            return key_id, signature


def sign_envelope(manifest_bytes, private_key, backend):
    manifest = validate_manifest(decode_document(manifest_bytes))
    _fail(backend is not None, "backend_unavailable")
    key_id, signature = backend.sign(manifest, private_key)
    envelope = canonical_bytes({"schema_version": 1, "key_id": key_id, "manifest": manifest, "signature": signature.hex()})
    _fail(len(envelope) <= MAX_DOCUMENT, "document_budget")
    return envelope


def verify_envelope(data, policy, backend):
    envelope = decode_document(data)
    _fail(isinstance(envelope, dict) and set(envelope) == {"schema_version", "key_id", "manifest", "signature"}, "envelope_shape")
    _fail(type(envelope["schema_version"]) is int and envelope["schema_version"] == 1, "envelope_version")
    manifest = validate_manifest(envelope["manifest"])
    _fail((manifest["application"], manifest["channel"]) == (policy.application, policy.channel), "context_mismatch")
    key_id, signature = envelope["key_id"], envelope["signature"]
    _fail(isinstance(key_id, str) and HEX_KEY.fullmatch(key_id) and key_id in policy.keys, "untrusted_key")
    _fail(isinstance(signature, str) and re.fullmatch(r"[0-9a-f]{128}", signature), "signature_shape")
    public, actions = policy.keys[key_id]
    _fail(manifest["action"] in actions, "key_action_denied")
    _fail(backend is not None, "backend_unavailable")
    _fail(backend.verify(public, signed_message(key_id, manifest), bytes.fromhex(signature)) is True, "crypto_rejected")
    return manifest


class LiveOpsRegistry:
    """Caller-owned local ledger. Activation publishes immutable bytes and the pointer atomically."""
    def __init__(self, root, policy, backend=None, *, max_stored_bytes=256*1024*1024):
        _fail(type(max_stored_bytes) is int and 1 <= max_stored_bytes <= 8*1024*1024*1024, "storage_budget")
        self.root, self.policy, self.backend = Path(root).resolve(), policy, backend
        self.max_stored_bytes = max_stored_bytes
        self.root.mkdir(parents=True, exist_ok=True, mode=0o700)
        if os.name != "nt":
            metadata = self.root.stat()
            _fail(metadata.st_uid == os.geteuid() and metadata.st_mode & 0o022 == 0, "storage_permissions")
        self.path = self.root / "liveops.sqlite3"
        _fail(not self.path.is_symlink(), "storage_path")
        try:
            descriptor = os.open(self.path, os.O_WRONLY | os.O_CREAT | os.O_EXCL | getattr(os, "O_BINARY", 0), 0o600)
        except FileExistsError:
            pass
        else:
            os.close(descriptor)
        metadata = self.path.lstat()
        _fail(stat.S_ISREG(metadata.st_mode) and metadata.st_nlink == 1, "storage_path")
        if os.name != "nt":
            _fail(metadata.st_uid == os.geteuid() and metadata.st_mode & 0o022 == 0, "storage_permissions")
        with self._transaction(True) as db:
            db.execute("CREATE TABLE IF NOT EXISTS metadata (singleton INTEGER PRIMARY KEY CHECK(singleton=1), "
                       "schema_version INTEGER NOT NULL, application TEXT NOT NULL, channel TEXT NOT NULL, "
                       "active INTEGER NOT NULL, last_generation INTEGER NOT NULL)")
            db.execute("CREATE TABLE IF NOT EXISTS generations (generation INTEGER PRIMARY KEY, envelope BLOB NOT NULL, "
                       "manifest BLOB NOT NULL, known_good INTEGER NOT NULL DEFAULT 0)")
            db.execute("CREATE TABLE IF NOT EXISTS payloads (digest TEXT PRIMARY KEY, data BLOB NOT NULL)")
            db.execute("CREATE TABLE IF NOT EXISTS entries (generation INTEGER REFERENCES generations ON DELETE CASCADE, "
                       "path TEXT NOT NULL, kind TEXT NOT NULL, size INTEGER NOT NULL, digest TEXT REFERENCES payloads, "
                       "PRIMARY KEY(generation,path))")
            db.execute("CREATE TABLE IF NOT EXISTS pins (token TEXT PRIMARY KEY, generation INTEGER NOT NULL REFERENCES generations)")
            db.execute("INSERT OR IGNORE INTO metadata VALUES (1,1,?,?,0,0)", (policy.application, policy.channel))
            meta = db.execute("SELECT * FROM metadata").fetchone()
            _fail(meta["schema_version"] == 1 and (meta["application"], meta["channel"]) == (policy.application, policy.channel),
                  "storage_context")

    @contextmanager
    def _transaction(self, write=False):
        db = sqlite3.connect(self.path, timeout=5)
        db.row_factory = sqlite3.Row
        try:
            db.execute("PRAGMA foreign_keys=ON")
            db.execute("PRAGMA synchronous=FULL")
            with db:
                db.execute("BEGIN IMMEDIATE" if write else "BEGIN")
                yield db
        finally:
            db.close()

    @staticmethod
    def _bundle(db, generation):
        row = db.execute("SELECT manifest FROM generations WHERE generation=?", (generation,)).fetchone()
        _fail(row is not None, "generation_unavailable")
        manifest = validate_manifest(decode_document(row["manifest"]))
        meta = db.execute("SELECT application,channel FROM metadata").fetchone()
        _fail(manifest["generation"] == generation and (manifest["application"], manifest["channel"]) == tuple(meta), "storage_integrity")
        payloads = {r["path"]: r["data"] for r in db.execute(
            "SELECT e.path,p.data FROM entries e JOIN payloads p ON e.digest=p.digest WHERE e.generation=?", (generation,))}
        return manifest, _verify_payloads(manifest, payloads)

    def activate(self, envelope, payloads=None, *, payload_directory=None):
        manifest = verify_envelope(envelope, self.policy, self.backend)
        owned = None
        if manifest["action"] == "deploy":
            _fail((payloads is None) != (payload_directory is None), "payload_source")
            if payload_directory is not None:
                payloads = _payload_directory(payload_directory, manifest)
            owned = _verify_payloads(manifest, payloads)
        else:
            _fail(payloads is None and payload_directory is None, "rollback_payload_source")
        generation = manifest["generation"]
        with self._transaction(True) as db:
            meta = db.execute("SELECT * FROM metadata").fetchone()
            _fail((manifest["application"], manifest["channel"]) == (meta["application"], meta["channel"]), "storage_context")
            _fail(generation > meta["last_generation"], "replay_rejected")
            # Normal deployments leave one metadata slot available for an emergency signed rollback.
            limit = 32 if manifest["action"] == "rollback" else 31
            _fail(db.execute("SELECT count(*) FROM generations").fetchone()[0] < limit, "generation_budget")
            if manifest["action"] == "rollback":
                target = db.execute("SELECT known_good FROM generations WHERE generation=?", (manifest["rollback_of"],)).fetchone()
                _fail(target is not None and target["known_good"] == 1, "rollback_not_known_good")
                old, owned = self._bundle(db, manifest["rollback_of"])
                _fail(old["entries"] == manifest["entries"], "rollback_content_mismatch")
                owned = _verify_payloads(manifest, owned)
            total = db.execute("SELECT coalesce(sum(length(data)),0) FROM payloads").fetchone()[0]
            pending = {}
            for entry in manifest["entries"]:
                existing = db.execute("SELECT data FROM payloads WHERE digest=?", (entry["sha256"],)).fetchone()
                if existing is not None:
                    _fail(existing["data"] == owned[entry["path"]], "storage_integrity")
                else:
                    digest, payload = entry["sha256"], owned[entry["path"]]
                    if digest in pending:
                        _fail(pending[digest] == payload, "storage_integrity")
                    else:
                        pending[digest] = payload
                        total += entry["size"]
            _fail(total <= self.max_stored_bytes, "storage_budget")
            db.execute("INSERT INTO generations(generation,envelope,manifest) VALUES (?,?,?)", (generation, envelope, canonical_bytes(manifest)))
            for entry in manifest["entries"]:
                db.execute("INSERT OR IGNORE INTO payloads VALUES (?,?)", (entry["sha256"], owned[entry["path"]]))
                db.execute("INSERT INTO entries VALUES (?,?,?,?,?)", (generation, entry["path"], entry["kind"], entry["size"], entry["sha256"]))
            db.execute("UPDATE metadata SET active=?,last_generation=? WHERE singleton=1", (generation, generation))
        return generation

    def mark_good(self, generation):
        generation = _generation(generation)
        with self._transaction(True) as db:
            _fail(db.execute("SELECT active FROM metadata").fetchone()[0] == generation, "health_ack_not_active")
            self._bundle(db, generation)
            db.execute("UPDATE generations SET known_good=1 WHERE generation=?", (generation,))
            db.execute("UPDATE generations SET known_good=0 WHERE generation NOT IN "
                       "(SELECT generation FROM generations WHERE known_good=1 ORDER BY generation DESC LIMIT 2)")

    def rollback_manifest(self, generation, target):
        generation, target = _generation(generation), _generation(target)
        with self._transaction() as db:
            _fail(generation > db.execute("SELECT last_generation FROM metadata").fetchone()[0] and target < generation, "replay_rejected")
            row = db.execute("SELECT known_good FROM generations WHERE generation=?", (target,)).fetchone()
            _fail(row is not None and row["known_good"] == 1, "rollback_not_known_good")
            old, _ = self._bundle(db, target)
        return canonical_bytes({**old, "generation": generation, "action": "rollback", "rollback_of": target})

    def pin(self, generation=None):
        with self._transaction(True) as db:
            if generation is None:
                generation = db.execute("SELECT active FROM metadata").fetchone()[0]
            _generation(generation)
            _fail(db.execute("SELECT 1 FROM generations WHERE generation=?", (generation,)).fetchone() is not None, "generation_unavailable")
            _fail(db.execute("SELECT count(*) FROM pins").fetchone()[0] < 128, "pin_budget")
            token = secrets.token_hex(16)
            db.execute("INSERT INTO pins VALUES (?,?)", (token, generation))
            return {"token": token, "generation": generation}

    def release(self, token):
        _fail(isinstance(token, str) and re.fullmatch(r"[0-9a-f]{32}", token), "pin_shape")
        with self._transaction(True) as db:
            return db.execute("DELETE FROM pins WHERE token=?", (token,)).rowcount != 0

    def read(self, token, path):
        _path(path)
        _fail(isinstance(token, str) and re.fullmatch(r"[0-9a-f]{32}", token), "pin_shape")
        with self._transaction() as db:
            row = db.execute("SELECT generation FROM pins WHERE token=?", (token,)).fetchone()
            _fail(row is not None, "pin_unavailable")
            _, payloads = self._bundle(db, row[0])
            _fail(path in payloads, "payload_unavailable")
            return payloads[path]

    def drain(self, generation):
        generation = _generation(generation)
        with self._transaction(True) as db:
            active = db.execute("SELECT active FROM metadata").fetchone()[0]
            row = db.execute("SELECT known_good FROM generations WHERE generation=?", (generation,)).fetchone()
            if row is None or active == generation or row[0] or db.execute("SELECT 1 FROM pins WHERE generation=?", (generation,)).fetchone():
                return False
            db.execute("DELETE FROM generations WHERE generation=?", (generation,))
            db.execute("DELETE FROM payloads WHERE NOT EXISTS (SELECT 1 FROM entries WHERE entries.digest=payloads.digest)")
            return True

    def status(self):
        with self._transaction() as db:
            meta = dict(db.execute("SELECT * FROM metadata").fetchone())
            retained = [dict(row) for row in db.execute("SELECT g.generation,g.known_good,count(p.token) AS pins "
                "FROM generations g LEFT JOIN pins p ON g.generation=p.generation GROUP BY g.generation ORDER BY g.generation")]
            return {"application": meta["application"], "channel": meta["channel"], "generation": meta["active"],
                    "last_generation": meta["last_generation"], "retained": retained}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--openssl", default=shutil.which("openssl"))
    commands = parser.add_subparsers(dest="command", required=True)
    signer = commands.add_parser("sign")
    signer.add_argument("manifest", type=Path)
    signer.add_argument("--private-key", type=Path, required=True)
    signer.add_argument("--output", type=Path, required=True)
    for name in ("apply", "status", "mark-good", "rollback-manifest", "pin", "release", "read", "drain"):
        command = commands.add_parser(name)
        command.add_argument("--root", type=Path, required=True)
        command.add_argument("--policy", type=Path, required=True)
        if name in {"mark-good", "rollback-manifest", "drain"}:
            command.add_argument("--generation", type=int, required=True)
        if name == "pin":
            command.add_argument("--generation", type=int)
        if name in {"release", "read"}:
            command.add_argument("--token", required=True)
        if name == "read":
            command.add_argument("--path", required=True)
            command.add_argument("--output", type=Path, required=True)
        if name == "rollback-manifest":
            command.add_argument("--target", type=int, required=True)
            command.add_argument("--output", type=Path, required=True)
        if name == "apply":
            command.add_argument("envelope", type=Path)
            command.add_argument("--payload-directory", type=Path)
    args = parser.parse_args()
    try:
        if args.command == "sign":
            _fail(args.output.resolve() not in {args.private_key.resolve(), args.manifest.resolve()}, "output_alias")
            envelope = sign_envelope(read_document(args.manifest), args.private_key, OpenSSLBackend(args.openssl))
            write_atomic(args.output, envelope)
            result = {"ok": True}
        else:
            policy = TrustPolicy(read_document(args.policy))
            backend = OpenSSLBackend(args.openssl) if args.command == "apply" else None
            registry = LiveOpsRegistry(args.root, policy, backend)
            if args.command == "apply":
                generation = registry.activate(read_document(args.envelope), payload_directory=args.payload_directory)
                result = {"ok": True, "generation": generation}
            elif args.command == "status":
                result = registry.status()
            elif args.command == "pin":
                result = registry.pin(args.generation)
            elif args.command == "release":
                result = {"released": registry.release(args.token)}
            elif args.command == "read":
                write_atomic(args.output, registry.read(args.token, args.path))
                result = {"ok": True}
            elif args.command == "mark-good":
                registry.mark_good(args.generation)
                result = {"ok": True}
            elif args.command == "rollback-manifest":
                write_atomic(args.output, registry.rollback_manifest(args.generation, args.target))
                result = {"ok": True}
            else:
                result = {"drained": registry.drain(args.generation)}
        print(json.dumps(result, sort_keys=True))
        return 0
    except LiveOpsError as error:
        print(json.dumps({"ok": False, "error": error.code}))
        return 2
    except (OSError, ValueError, sqlite3.Error):
        print(json.dumps({"ok": False, "error": "storage_or_input_failure"}))
        return 2


if __name__ == "__main__":
    raise SystemExit(main())
