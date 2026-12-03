#!/usr/bin/env python3
"""Manual-Action acceptance for real Ed25519 and persistent LiveOps generations."""

from concurrent.futures import ThreadPoolExecutor
from contextlib import closing
import json
import os
from pathlib import Path
import shutil
import sqlite3
import subprocess
import sys
import tempfile

from NexoraTool import canonical_bytes, sha256
from SignedLiveOps import (ED25519_SPKI, LiveOpsError, LiveOpsRegistry, OpenSSLBackend, TrustPolicy,
                          decode_document, manifest_for_payloads, sign_envelope)


SCRIPT = Path(__file__).with_name("SignedLiveOps.py")


def rejected(call, code):
    try:
        call()
    except LiveOpsError as error:
        assert error.code == code, "unexpected LiveOps rejection category"
        return
    raise AssertionError("invalid LiveOps operation accepted")


def keypair(executable, root, name, algorithm="ED25519"):
    path = root / (name + ".pem")
    command = [executable, "genpkey", "-algorithm", algorithm, "-out", str(path)]
    if algorithm == "EC":
        command.extend(["-pkeyopt", "ec_paramgen_curve:P-256"])
    result = subprocess.run(command, capture_output=True, timeout=10)
    assert result.returncode == 0, "runtime test-key generation failed"
    path.chmod(0o600)
    public = subprocess.run([executable, "pkey", "-in", str(path), "-pubout", "-outform", "DER"],
                            capture_output=True, timeout=5)
    assert public.returncode == 0
    if algorithm == "ED25519":
        assert public.stdout.startswith(ED25519_SPKI) and len(public.stdout) == 44
        return path, public.stdout[len(ED25519_SPKI):]
    return path, public.stdout


def policy_bytes(release, rollback, channel="stable"):
    return canonical_bytes({"schema_version": 1, "application": "reference-app", "channel": channel,
        "keys": [{"id": sha256(release), "public_key": release.hex(), "actions": ["deploy"]},
                 {"id": sha256(rollback), "public_key": rollback.hex(), "actions": ["rollback"]}]})


def deployment(generation, value, key, backend):
    data = canonical_bytes({"value": value})
    manifest = manifest_for_payloads("reference-app", "stable", generation,
                                    {"config/overlay.json": ("data-overlay", data)})
    return sign_envelope(manifest, key, backend), {"config/overlay.json": data}


def cli(executable, arguments, expected=(0,)):
    result = subprocess.run([sys.executable, str(SCRIPT), "--openssl", executable, *arguments],
                            capture_output=True, text=True, timeout=20)
    assert result.returncode in expected, "unexpected LiveOps CLI result"
    return result, json.loads(result.stdout)


def acceptance(root, executable, backend):
    release, release_public = keypair(executable, root, "release")
    rollback, rollback_public = keypair(executable, root, "rollback")
    untrusted, _ = keypair(executable, root, "untrusted")
    policy_data = policy_bytes(release_public, rollback_public)
    policy = TrustPolicy(policy_data)
    registry = LiveOpsRegistry(root / "recipient", policy, backend)
    first, data1 = deployment(1, "one", release, backend)
    assert registry.activate(first, data1) == 1
    pin1 = registry.pin()
    assert json.loads(registry.read(pin1["token"], "config/overlay.json"))["value"] == "one"
    registry.mark_good(1)  # The host acknowledges health only after inspecting/using the content.
    second, data2 = deployment(2, "two", release, backend)
    assert registry.activate(second, data2) == 2
    pin2 = registry.pin()
    assert registry.read(pin1["token"], "config/overlay.json") == data1["config/overlay.json"]
    assert registry.read(pin2["token"], "config/overlay.json") == data2["config/overlay.json"]
    reopened = LiveOpsRegistry(root / "recipient", policy, backend)
    assert reopened.status()["generation"] == 2 and not reopened.drain(1)
    rejected(lambda: reopened.rollback_manifest(3, 2), "rollback_not_known_good")
    bad_target = decode_document(second)["manifest"]
    bad_target.update(generation=3, action="rollback", rollback_of=2)
    rejected(lambda: reopened.activate(sign_envelope(canonical_bytes(bad_target), rollback, backend)), "rollback_not_known_good")
    bad_target["rollback_of"] = 1
    rejected(lambda: reopened.activate(sign_envelope(canonical_bytes(bad_target), rollback, backend)), "rollback_content_mismatch")
    rollback_manifest = reopened.rollback_manifest(3, 1)
    denied = sign_envelope(rollback_manifest, release, backend)
    rejected(lambda: reopened.activate(denied), "key_action_denied")
    third = sign_envelope(rollback_manifest, rollback, backend)
    assert reopened.activate(third) == 3
    pin3 = reopened.pin()
    assert reopened.read(pin3["token"], "config/overlay.json") == data1["config/overlay.json"]
    assert reopened.read(pin2["token"], "config/overlay.json") == data2["config/overlay.json"]
    rejected(lambda: reopened.activate(first, data1), "replay_rejected")

    fourth, data4 = deployment(4, "four", release, backend)
    tampered = decode_document(fourth)
    signature = bytearray.fromhex(tampered["signature"])
    signature[0] ^= 1
    tampered["signature"] = signature.hex()
    rejected(lambda: reopened.activate(canonical_bytes(tampered), data4), "crypto_rejected")
    unknown, _ = deployment(4, "four", untrusted, backend)
    rejected(lambda: reopened.activate(unknown, data4), "untrusted_key")
    no_crypto = LiveOpsRegistry(root / "recipient", policy)
    rejected(lambda: no_crypto.activate(fourth, data4), "backend_unavailable")
    class RejectingBackend:
        def verify(self, *_):
            return False
    rejected_provider = LiveOpsRegistry(root / "rejected-provider", policy, RejectingBackend())
    rejected(lambda: rejected_provider.activate(fourth, data4), "crypto_rejected")
    assert rejected_provider.status()["generation"] == 0
    rejected(lambda: reopened.activate(fourth, {"config/overlay.json": b"wrong size"}), "payload_size")
    beta_policy = TrustPolicy(policy_bytes(release_public, rollback_public, "beta"))
    beta = LiveOpsRegistry(root / "beta", beta_policy, backend)
    rejected(lambda: beta.activate(fourth, data4), "context_mismatch")
    tampered = decode_document(fourth)
    tampered["manifest"]["channel"] = "beta"
    rejected(lambda: beta.activate(canonical_bytes(tampered), data4), "crypto_rejected")
    rejected(lambda: LiveOpsRegistry(root / "recipient", beta_policy, backend), "storage_context")

    # Cryptographically valid manifests still cannot carry native executable content.
    native = b"MZ" + b"native-test-data"
    manifest = decode_document(fourth)["manifest"]
    manifest["entries"] = [{"path": "asset.bin", "kind": "asset", "size": len(native), "sha256": sha256(native)}]
    signed_native = sign_envelope(canonical_bytes(manifest), release, backend)
    rejected(lambda: reopened.activate(signed_native, {"asset.bin": native}), "payload_policy_or_integrity")
    assert reopened.status()["generation"] == 3
    malformed = decode_document(fourth)
    malformed["manifest"]["generation"] = True
    rejected(lambda: reopened.activate(canonical_bytes(malformed), data4), "invalid_generation")
    for bad_path in ("../escape", "a/./b", "a//b", "/absolute", "NUL.txt", "a:b", "trailing."):
        rejected(lambda: manifest_for_payloads("reference-app", "stable", 4,
                 {bad_path: ("data-overlay", b"data")}), "invalid_path")
    rejected(lambda: manifest_for_payloads("reference-app", "stable", 4,
             {"A.json": ("data-overlay", b"data"), "a.json": ("data-overlay", b"data")}), "path_order_or_alias")
    rejected(lambda: decode_document(b'{"field":1,"field":2}'), "duplicate_json_field")
    if os.name != "nt":
        release.chmod(0o644)
        try:
            rejected(lambda: deployment(4, "four", release, backend), "private_key_permissions")
        finally:
            release.chmod(0o600)
    ec, _ = keypair(executable, root, "wrong-algorithm", "EC")
    rejected(lambda: deployment(4, "four", ec, backend), "private_key_algorithm")

    # Failure after payload insertion must roll back both the new bytes and active pointer.
    with closing(sqlite3.connect(reopened.path)) as db, db:
        db.execute("CREATE TRIGGER fail_activation BEFORE UPDATE ON metadata "
                   "WHEN NEW.active=4 BEGIN SELECT RAISE(ABORT,'injected activation failure'); END")
    try:
        reopened.activate(fourth, data4)
    except sqlite3.IntegrityError:
        pass
    else:
        raise AssertionError("activation fault was not exercised")
    assert LiveOpsRegistry(root / "recipient", policy, backend).status()["generation"] == 3
    with closing(sqlite3.connect(reopened.path)) as db, db:
        assert db.execute("SELECT count(*) FROM generations WHERE generation=4").fetchone()[0] == 0
        assert db.execute("SELECT count(*) FROM payloads WHERE digest=?", (sha256(data4["config/overlay.json"]),)).fetchone()[0] == 0
        db.execute("DROP TRIGGER fail_activation")
    assert reopened.activate(fourth, data4) == 4
    rejected(lambda: reopened.mark_good(3), "health_ack_not_active")
    reopened.mark_good(4)
    # Generation 3 was not acknowledged; the retained healthy generations are now 1 and 4.
    assert not reopened.drain(1)  # Still one of the two acknowledged generations and pinned.
    assert reopened.release(pin1["token"]) and not reopened.release(pin1["token"])
    assert not reopened.drain(1)  # Retained as a known-good rollback target.
    rejected(lambda: reopened.read(pin1["token"], "config/overlay.json"), "pin_unavailable")
    quota = LiveOpsRegistry(root / "quota", policy, backend, max_stored_bytes=1)
    tiny_manifest = manifest_for_payloads("reference-app", "stable", 1, {"a": ("data-overlay", b"A")})
    quota.activate(sign_envelope(tiny_manifest, release, backend), {"a": b"A"})
    full_manifest = manifest_for_payloads("reference-app", "stable", 2, {"a": ("data-overlay", b"B")})
    rejected(lambda: quota.activate(sign_envelope(full_manifest, release, backend), {"a": b"B"}), "storage_budget")
    assert quota.status()["generation"] == 1
    duplicate = LiveOpsRegistry(root / "deduplicated-quota", policy, backend, max_stored_bytes=1)
    identical = manifest_for_payloads("reference-app", "stable", 1,
                                    {"a": ("data-overlay", b"A"), "b": ("data-overlay", b"A")})
    assert duplicate.activate(sign_envelope(identical, release, backend), {"a": b"A", "b": b"A"}) == 1
    with closing(sqlite3.connect(duplicate.path)) as db, db:
        assert db.execute("SELECT count(*),sum(length(data)) FROM payloads").fetchone() == (1, 1)

    processes(root, executable, release, rollback, policy_data, reopened)
    assert reopened.release(pin2["token"]) and reopened.drain(2)
    assert reopened.read(pin3["token"], "config/overlay.json") == data1["config/overlay.json"]
    assert reopened.release(pin3["token"])
    assert reopened.drain(3)
    with closing(sqlite3.connect(reopened.path)) as db, db:
        assert db.execute("SELECT count(*) FROM payloads WHERE digest=?", (sha256(data1["config/overlay.json"]),)).fetchone()[0] == 0
    rejected(lambda: reopened.activate(first, data1), "replay_rejected")
    capacity(root, release, rollback, policy, backend)


def capacity(root, release, rollback, policy, backend):
    registry = LiveOpsRegistry(root / "capacity", policy, backend)
    payloads = {"a": b"A"}
    for generation in range(1, 32):
        manifest = manifest_for_payloads("reference-app", "stable", generation, {"a": ("data-overlay", b"A")})
        registry.activate(sign_envelope(manifest, release, backend), payloads)
        if generation == 1:
            registry.mark_good(1)
    rejected(lambda: registry.activate(sign_envelope(manifest_for_payloads("reference-app", "stable", 32,
             {"a": ("data-overlay", b"A")}), release, backend), payloads), "generation_budget")
    emergency = sign_envelope(registry.rollback_manifest(32, 1), rollback, backend)
    assert registry.activate(emergency) == 32, "normal admission must preserve a rollback slot"
    assert len(registry.status()["retained"]) == 32
    assert registry.drain(2)
    assert registry.activate(sign_envelope(registry.rollback_manifest(34, 1), rollback, backend)) == 34


def processes(root, executable, release, rollback, policy_data, registry):
    policy_path = root / "trusted.json"
    policy_path.write_bytes(policy_data)
    common = ["--root", str(registry.root), "--policy", str(policy_path)]
    _, old_pin = cli(executable, ["pin", *common])
    envelopes = []
    for generation in (5, 6):
        directory = root / f"bundle-{generation}"
        (directory / "config").mkdir(parents=True)
        payload = canonical_bytes({"value": str(generation)})
        (directory / "config/overlay.json").write_bytes(payload)
        manifest = root / f"manifest-{generation}.json"
        manifest.write_bytes(manifest_for_payloads("reference-app", "stable", generation,
                            {"config/overlay.json": ("data-overlay", payload)}))
        envelope = root / f"signed-{generation}.json"
        result, _ = cli(executable, ["sign", str(manifest), "--private-key", str(release), "--output", str(envelope)])
        assert release.read_text() not in result.stdout + result.stderr
        envelopes.append((envelope, directory))
    def apply(item):
        envelope, directory = item
        return cli(executable, ["apply", *common, str(envelope), "--payload-directory", str(directory)], expected=(0, 2))
    with ThreadPoolExecutor(max_workers=2) as pool:
        outcomes = list(pool.map(apply, envelopes))
    for result, outcome in outcomes:
        assert result.returncode == 0 or outcome["error"] == "replay_rejected"
    _, status = cli(executable, ["status", *common])
    assert status["generation"] == status["last_generation"] == 6
    exported = root / "old-pinned.json"
    cli(executable, ["read", *common, "--token", old_pin["token"], "--path", "config/overlay.json", "--output", str(exported)])
    assert json.loads(exported.read_text())["value"] == "four"
    cli(executable, ["release", *common, "--token", old_pin["token"]])
    _, active = cli(executable, ["pin", *common])
    cli(executable, ["read", *common, "--token", active["token"], "--path", "config/overlay.json", "--output", str(exported)])
    assert json.loads(exported.read_text())["value"] == "6"
    cli(executable, ["mark-good", *common, "--generation", "6"])
    cli(executable, ["release", *common, "--token", active["token"]])
    # Known-good retention now contains 4 and 6, so generation 1 can drain without lowering the counter.
    assert registry.drain(1)
    assert registry.status()["last_generation"] == 6
    rejected(lambda: registry.rollback_manifest(7, 1), "rollback_not_known_good")
    rollback_manifest = root / "rollback.json"
    cli(executable, ["rollback-manifest", *common, "--generation", "7", "--target", "4", "--output", str(rollback_manifest)])
    signed = root / "rollback-signed.json"
    cli(executable, ["sign", str(rollback_manifest), "--private-key", str(rollback), "--output", str(signed)])
    cli(executable, ["apply", *common, str(signed)])
    assert registry.status()["generation"] == registry.status()["last_generation"] == 7


def main():
    rejected(lambda: OpenSSLBackend(None), "backend_unavailable")
    executable = shutil.which("openssl")
    if executable is None:
        print("Signed LiveOps backend unavailable: no OpenSSL CLI")
        return 77
    try:
        backend = OpenSSLBackend(executable)
    except LiveOpsError as error:
        if error.code in ("backend_unavailable", "backend_version"):
            print("Signed LiveOps requires OpenSSL >=3")
            return 77
        raise
    # RFC8032 public verification vector; no private-key fixture is stored.
    backend.verify(bytes.fromhex("3d4017c3e843895a92b70aa74d1b7ebc9c982ccf2ec4968cc0cd55f12af4660c"),
        bytes.fromhex("72"), bytes.fromhex("92a009a9f0d4cab8720e820b5f642540a2b27b5416503f8fb3762223ebdb69da"
        "085ac1e43e15996e458f3613d0f11d8c387b2eaeb4302aeeb00d291612bb0c00"))
    with tempfile.TemporaryDirectory() as directory:
        acceptance(Path(directory), executable, backend)
    print("Signed LiveOps crypto, durable activation, rollback, pins and process acceptance passed")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
