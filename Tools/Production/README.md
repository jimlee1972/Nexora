# Production Toolchain contract

`NexoraTool.py` is the portable, headless V2-M1 entry point for reflection metadata, validation,
isolated imports, cooking, external entity storage, and structural scene diffs. All persisted JSON
uses schema version 1, sorted keys, compact separators, UTF-8, and a trailing newline. Reflection
types and fields, commandlet inputs, entity manifests, and diff object keys have defined lexical
ordering so identical inputs produce identical bytes.

## Commands

```text
NexoraTool.py reflect <header> --output <metadata.json> [--clang <clang++>]
NexoraTool.py validate <json>... --ddc <directory> [--output <report.json>]
NexoraTool.py import <asset>... --ddc <directory> [--output <report.json>]
NexoraTool.py cook <asset>... --ddc <directory> [--output <report.json>]
NexoraTool.py externalize <scene.json> --output <world-directory>
NexoraTool.py diff <before.json> <after.json> --output <diff.json>
NexoraTool.py world-partition <world.json> --output <partition.json>
  [--previous <partition.json> --changed-region <id>] [--leaf-size <size>]
```

Reflection is sourced from Clang's JSON AST and includes complete record declarations carrying a
Clang `annotate` attribute. The cache key covers importer identity/version, canonical settings, and
source content; artifacts are written atomically beneath a two-character hash fanout. Source file
names are report metadata rather than artifact inputs, so byte-identical sources reuse one cache
entry after a rename or move.

## Ownership, failure, and process isolation

The invoking commandlet owns reports and cache roots. Each import runs in a child process; a worker
crash becomes a per-input failure and cannot terminate the caller. Cache entries are immutable: an
existing key with different bytes is rejected as a collision. External entity IDs are restricted to
portable filename characters, duplicate IDs are rejected, and the manifest records each entity's
content hash. Operations are synchronous; callers may run independent commandlets concurrently,
while atomic replacement prevents partial cache or metadata files from becoming visible.

`world-partition` consumes region-addressed scene metadata in deterministic region/item order and
emits stable cell coordinates, per-region hashes, and a whole-build hash. With `--previous` and one
or more `--changed-region` arguments it rebuilds only those regions and carries all other immutable
region records forward byte-for-byte. It is the headless CI/cook entry point and never requires the
complete runtime world to be resident.

## V2-M10 shared DDC, distributed work, and LiveOps foundation

The V2-M10 portable layer extends the same production tool rather than creating a parallel build
system. Artifacts use an explicit `sha256:<digest>` content address, while `derivation_key()`
hashes a canonical descriptor containing protocol version, work kind, tool identity/version,
sorted input content addresses, and canonical settings. `distributed_work_unit()` applies that
identity to shader, HLOD, and cook jobs, so independently scheduled workers receive the same
deterministic work ID for identical inputs.

`SharedDerivedDataCache` is local-first. A local hit never depends on the shared service; a remote
outage or failed publish cannot stop local development. Remote fills are accepted only when the
returned content address matches the bytes and are then copied into the immutable local cache.
`SharedDdc.py` now supplies an authenticated HTTP reference service and `HttpSharedDdc` callbacks.
The import/cook commands accept `--shared-ddc-url` and `--shared-ddc-token-file` together. They check
local then shared data before spawning the existing isolated importer, preserve deterministic keys
and reports, and publish new artifacts locally before attempting remote upload. Cache publication
uses a hard link without replacement: simultaneous writers either share identical bytes or report a
collision, including across local commandlets. Local cache filesystems must support hard links.
Keys are exactly 64 lowercase hexadecimal characters, never paths.

LiveOps patch activation is transactional. `PatchVerificationTransaction` validates every manifest
entry, relative path, allowed remote-content kind, exact byte size, SHA-256 digest, and native-code
policy before it can advance `GenerationRegistry`. The registry retains retired generations while
they have pins and permits drain only after the reference count reaches zero. Remote payloads with
native executable extensions or PE/ELF/Mach-O magic are rejected; data overlays, localization
packs, assets, and media remain data-only.

`build.v2_production_toolchain` covers deterministic hash vectors, input-order independence,
shared-cache fill and outage fallback, corrupt remote rejection, verify-before-activate,
generation pin/drain, traversal rejection, and native executable rejection. Distributed scheduler/worker
deployment, remote service availability/SLOs, signing/key management, and production rollout
orchestration remain infrastructure gates.


## Shared DDC service operation

The reference service owns a SQLite database beneath a trusted, caller-selected root. Each operation
opens and closes its own connection; one transaction atomically checks the immutable key, payload,
entry count and byte quota before insertion. Concurrent identical PUTs are idempotent, different
bytes at the same key return HTTP 409, and quota exhaustion returns 507. There is no implicit eviction
or remote deletion. The operator owns backups, disk access, database recovery and service lifetime.

Defaults are 8 MiB per artifact, 256 MiB total payload, 4,096 entries, 16 active request handlers and
a 10 s socket inactivity timeout. Excess connections are closed without creating more handlers.
Each response closes its connection. Framing rejects chunked bodies, duplicate credentials/lengths,
wrong digests, malformed keys and declared oversized bodies before allocation. GET verifies the
stored digest again before publication. Client requests default to a 5 s socket timeout, cap response
size, disable ambient proxies and redirects, and use the platform's normal HTTPS certificate checks.
These are socket inactivity timeouts, not whole-operation wall-clock deadlines.

The CLI binds only to numeric IPv4 loopback. For remote workers, put a separately managed HTTPS
reverse proxy in front of it, preserve the Authorization header and apply proxy request limits.
Clients permit plaintext HTTP only to numeric loopback addresses. They reject URL credentials,
queries, fragments and path prefixes. A 32-byte random bearer credential, encoded as 64 hex digits,
is read from a file once at process creation; protect that file and the database using OS permissions.
The token never appears in process arguments or request logs. Rotate it by restarting the service
and clients with a new file. All token holders share one trusted build namespace and may publish
artifacts; per-project authorization, HA, rate policy and externally hosted availability are open.

Example in a private writable working directory (keep the generated token out of version control):

```bash
umask 077
python3 -c 'import secrets; print(secrets.token_hex(32))' > ddc.token
python3 Tools/Production/SharedDdc.py --root ./shared-ddc --token-file ./ddc.token --port 8787
```

In another shell, run independent import/cook commandlets with their own local cache:

```bash
python3 Tools/Production/NexoraTool.py cook asset.json --ddc ./local-ddc \
  --shared-ddc-url http://127.0.0.1:8787 --shared-ddc-token-file ./ddc.token
```

Use `--max-bytes` and `--max-entries` to configure storage admission. The startup JSON reports the
bound port when `--port 0` is used. Stop the service with the process supervisor or Ctrl-C. Failed
remote GET/PUT operations preserve local-first fallback; a returned digest mismatch never fills the
local cache. This reference is a build-artifact cache, not a remotely executable job endpoint.

`build.shared_ddc_service` exercises actual service and commandlet processes, concurrent publishers,
restart persistence, digest/framing rejection, quotas, redirect refusal and offline development.
See [acceptance evidence](shared-ddc-acceptance.md). Distributed shader/HLOD/cook scheduling and
production HTTPS proxy/service deployment remain separate gates.
