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
deterministic work ID for identical inputs. Work descriptors now retain `tool` and `tool_version`
alongside the identity; derivation hashes are unchanged. Input addresses require lowercase SHA-256
hex digits.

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
See [acceptance evidence](shared-ddc-acceptance.md). The leased executors below extend this service;
production HTTPS proxy/service deployment remains a separate gate.


## Leased raw-cook workers

`DistributedBuild.py serve` combines the same Shared DDC artifact endpoints with an authenticated
work coordinator. The first registered executor is `(kind=cook, tool=raw, tool_version=1)`, using the
existing `NexoraTool.py _worker` importer in an owned child process. The fixed registry additionally
supports fingerprinted CPU merged meshes and optional Slang SPIR-V, described below. Unsupported
tool versions/profiles reject explicitly. Jobs never contain shell commands, executable paths or plugins.
They carry the complete `distributed_work_unit()` descriptor: protocol version, deterministic ID,
kind, tool/version, input addresses and canonical settings. Raw cook currently accepts one immutable
input snapshot of at most 1 MiB and at most 16 KiB of JSON settings. Upload it to the artifact endpoint
under its SHA-256 digest before submitting the descriptor. JSON rejects duplicate fields and
non-finite numbers. Identical descriptors share one job; differing descriptors cannot replace it.

The coordinator owns the database and an exclusive OS lock for its lifetime. Only one coordinator
may use a root; it must be a local filesystem supporting SQLite transactions, file locks and hard
links. Never remove its lock file while it runs. Each HTTP handler opens its own short SQLite
transaction. All workers, input downloads and importer processes run outside database locks. A
lease contains a random attempt token, attempt number and worker identity, while deadlines use only
the coordinator's monotonic clock. Requests expire old leases before selecting work or admitting
results. Restart expires outstanding leases, preserves terminal states and committed artifacts, and
prevents workers from the previous lifetime completing into the new one.

Completion checks the live lease, input-derived work identity, result bounds and SHA-256 digest.
It then inserts the immutable artifact under the work ID and marks the job complete in the **same
SQLite transaction**. There is no separate artifact-publication window or external outbox. A stale
result, cancellation, storage collision or quota rejection cannot partially publish a new artifact.
An identical successful completion can be retried after a lost response. A completed job cannot be
cancelled. Cancellation invalidates admission immediately; an already executing child can still run
until its bounded exit, but its result is rejected. Authenticated workers are trusted producers in
the shared build namespace; hashes do not certify the semantic correctness of a worker's output.

Defaults bound the registry to 128 jobs, 3 lease attempts and a 5 s lease. CLI bounds are 1–4,096
jobs, 1–16 attempts and 100–60,000 ms leases. Terminal records count toward capacity and are retained;
there is no automatic eviction or re-admission of cancelled/failed IDs. Worker death, reported
execution failure and expired leases retry within the attempt budget, then become terminal failures.
Workers use 1 s socket inactivity timeouts and execute one owned child at a time. Raw/HLOD children
have a 2 s timeout; Slang has 10 s. A Slang-configured server defaults to a 15 s lease, while the
other default remains 5 s. Choose leases allowing download, execution and completion. Results are
capped at 1 MiB; ordinary JSON requests/responses remain 128 KiB, while the hex-encoded completion
request allows at most 2 MiB + 4 KiB. Outages can make completion uncertain; inspect status
or retry the same completion, never assume success from a failed request. The original local
import/cook path remains available independently of distributed coordination.

```bash
python3 Tools/Production/DistributedBuild.py serve --root ./shared-ddc --token-file ./ddc.token --port 8787
python3 Tools/Production/DistributedBuild.py worker --url http://127.0.0.1:8787 \
  --token-file ./ddc.token --worker-id worker-a
```

Run the service in one shell and workers under separate supervisors. The service reports its bound
port as JSON. Workers poll until interrupted; `--once` performs one lease/execution attempt and exits
successfully for a completed job or an idle queue. Artifact and work routes share the same token,
HTTPS/loopback policy, request limits and no-redirect client. Clients may use `JobsClient.call()`:

| Route | Method/body | Result |
| --- | --- | --- |
| `/v1/jobs` | POST full work descriptor | Deduplicated work status |
| `/v1/lease` | POST `{"worker":"worker-a"}` | One lease with descriptor, or JSON null |
| `/v1/jobs/<work-id>` | GET | State, attempt count, result address and fixed error code |
| `/v1/jobs/<work-id>/complete` | POST worker, lease, attempt, address, payload_hex | Atomic artifact publication and terminal state |
| `/v1/jobs/<work-id>/fail` | POST worker, lease, attempt, error | Bounded retry or terminal failure |
| `/v1/jobs/<work-id>/cancel` | POST `{}` | Cancel queued/running work |

A worker reports only `execution_failed`, `input_unavailable` or `output_invalid`; raw subprocess
stderr and source bytes do not enter service status. Queue-full/storage-full responses use 507,
stale attempts/terminal conflicts use 409, and invalid/unsupported descriptors use 400.
`build.distributed_cook_workers` covers actual independent workers, worker and coordinator restart,
concurrent deduplication/lease admission, cancellation-completion races, exhausted attempts, strict
expiry, integrity and transactional quota rejection. See [worker acceptance](distributed-cook-acceptance.md).
Full asset/compiler profiles, fleet deployment, retention administration and externally hosted
HTTPS/SLO acceptance remain open; this does not close V2-M10.

Test-only postmortems from `TestDistributedBuild.py` retain the actual expected/observed exit,
15 s timeout and captured streams on failure, then re-raise the original exception. After ordinary
service teardown and before fixture cleanup, a read-only SQLite snapshot includes at most32 public
job rows per known fixture. Each stream is bounded to64 KiB including JSON escaping; each report
is bounded to256 KiB. The fixture Bearer token and lease tokens are redacted; missing/invalid token
files cause streams/state to be omitted. Token files, request/payload/lease columns and raw databases
are never uploaded. Successful original acceptance writes no postmortem. Observation/I/O failures
cannot replace the primary acceptance failure. Production service/executor behavior, retries,
original inputs, two-worker concurrency,15 s subprocess timeout,3000 ms fixture lease and assertions
are unchanged.

JSON lives outside temporary fixtures under `artifacts/distributed-cook-worker-failure/` (override:
`NEXORA_TEST_DISTRIBUTED_FAILURE_ROOT`). Desktop, mimalloc and sanitizer roles retain only this
scoped JSON in separate artifacts. Pure guards are `build.distributed_cook_failure_evidence`;
`build.distributed_cook_failure_retention` is a separate actual-process **expected negative control**:
a wrong credential produces401/exit1, reaches the unchanged exit assertion, and proves that the two
redacted reports survive fixture cleanup. It does not replace positive worker acceptance or identify
an earlier failure's cause. Both new CTest cases follow the original worker case in registration.
Manual `2D Native Regression Diagnostics`, `native_suite=cook-worker`, runs the original positive
fixture first on Windows/Python3.15.2, then guards/control even after failure; the original step stays
failed when it fails. See [source-bound worker evidence](distributed-cook-acceptance.md).



## CPU merged meshes and Slang workers

`ProductionExecutors.py` owns a fixed executor registry. `hlod/mesh-merge` is always available;
`shader/slang` requires the operator to pass `--slangc /absolute/sdk/bin/slangc` to the coordinator
and each participating worker. Use the same immutable SDK layout and platform for matching shader
work. The HLOD identity hashes the executor/tool source, Python ABI tag, OS and architecture. The
Slang identity additionally hashes its reported version and compiler/runtime/module resources
matching `*slang*` under the SDK bin/lib directories. A supported adjacent SDK runtime layout is
required. Keep the SDK and executor deployment immutable while processes run; restart on upgrades.
SDK file size/mtime changes detected before compilation reject execution. These identities retain
the existing raw importer `(cook, raw, 1)` compatibility contract.

Workers advertise at most eight `{kind, tool, tool_version}` capabilities when requesting a lease.
Only queued jobs with a matching identity are selected, so a missing/different SDK never consumes
an incompatible job's attempt budget. Legacy lease requests without capabilities select raw cook
only. Existing persistent queues migrate their executor index transactionally at startup.

The HLOD input is one immutable JSON snapshot:

```json
{"schema_version":1,"meshes":[{"id":"triangle","material":"stone","positions":[[0,0,0],[1,0,0],[0,1,0]],"normals":[[0,0,1],[0,0,1],[0,0,1]],"indices":[0,1,2]}]}
```

Each mesh accepts only `id`, `material`, `positions`, `normals`, `indices` and an optional affine
row-major 4x4 `transform` (identity by default). Identifiers are unique ASCII tokens; normals match
vertex count; indices form nondegenerate triangles. Positions/normals must be finite with absolute
components at most 1e9, transform components at most 1e6. Singular transforms and invalid topology
reject. Limits are 128 meshes, 4,096 total vertices and 24,576 total indices; optional integer
`max_vertices`/`max_indices` settings can reduce these budgets. The builder sorts by material/id,
transforms positions, applies inverse-transpose normalized normals, reverses winding under negative
determinants, and emits stable vertex/index arrays, material submeshes, source IDs and world bounds.
It merges geometry and draw groups; simplification, texture/UV baking, skinning, impostors and full
Runtime asset ingestion remain separate profiles. Unknown attributes reject instead of losing data.

The same builder is available locally without the service:

```bash
python3 Tools/Production/NexoraTool.py hlod meshes.json --output merged-mesh.json
```

The Slang profile accepts one UTF-8 self-contained compute source and exactly four settings:
`{"entry":"main","target":"spirv","stage":"compute","profile":"sm_6_0"}` (entry may be another
ASCII identifier). User preprocessor directives/imports/includes and timestamp/file macros reject;
include/module graphs, reflection, other stages/targets and engine shader-library integration remain
open. Compilation uses fixed arguments, a temporary directory, relative source filename, no debug
information, direct SPIR-V output and a bounded stdout pipe. SPIR-V header size, alignment and magic must be valid.
This is a trusted build profile, not a sandbox for hostile compiler inputs or an OS memory quota.

Child stdout is capped at the artifact/protocol budget and stderr at 16 KiB. Reader threads drain
both pipes while the owner enforces the deadline, then kills/reaps overflowed/timed-out children.
On Linux, a fresh single-threaded launcher uses the kernel parent-death signal before exec so a
killed worker also terminates its actual compiler/importer. Other platforms require their host
supervisor for termination after abrupt worker death. Cancellation still prevents publication.

Use `ExecutorRegistry(slangc_path).capabilities()` to obtain the exact tool version before constructing
`distributed_work_unit()`. SDK configuration is a host option, never a field accepted from jobs.
`build.hlod_mesh_workers` checks real geometry, transforms, material batching, local commandlet,
legacy migration and actual independent workers. `build.shader_compile_workers` explicitly skips
without Slang; with an SDK it compiles real independent SPIR-V outputs, checks instruction framing,
compute entry and deterministic bytes, rejects mismatched workers and invalid source/flags, and
runs `spirv-val` when that external validator is available. See
[executor evidence](production-executors-acceptance.md). GPU execution, heterogeneous SDK/platform
parity and full distributed production-build acceptance remain open.


## Signed LiveOps generations (manual acceptance pending)

`SignedLiveOps.py` adds an Ed25519 envelope and a durable SQLite content registry around the
existing `PatchVerificationTransaction` data-only checks. The implementation and test cases are
present; runtime/native acceptance is pending an explicitly requested manual Action. This does
not certify production key provisioning, fleet rollout or Runtime host integration. Commands below
are host operations for an explicitly initiated workflow; never run them automatically on changes.

The signature message is the exact byte concatenation:

```text
UTF-8("Nexora.LiveOps.Manifest.v1") + 0x00 + canonical_bytes({"key_id":key_id,"manifest":manifest})
```

`canonical_bytes` is the existing sorted-key/minified UTF-8 JSON encoding with a trailing newline.
The manifest's application, channel, positive signed-64-bit generation, action, rollback target and
sorted entries are all protected. Key IDs are lowercase SHA-256 of raw 32-byte Ed25519 public keys;
signatures are raw 64-byte pure Ed25519, not Ed25519ph. A native host can verify the same message
with `nexora::cryptography::VerifyEd25519`; the commandlet explicitly selects an OpenSSL >=3 executable.
This does not change the native module's optional/NONE/cross-compiling behavior. Missing providers,
wrong keys/actions/context, malformed envelopes and signature failures reject without activation.

Envelopes contain exactly schema_version=1, key_id, manifest and signature (128 lowercase hex
digits). Manifests contain exactly schema_version=1, application, channel, generation, action,
rollback_of and entries. Deploy uses rollback_of=null; rollback uses an older target generation.
Entries contain path, kind, size and sha256. Limits are 128 KiB per JSON document, 128 entries,
8 MiB per file and 64 MiB per bundle. Paths have at most eight ASCII components/240 characters;
absolute/dot/parent/drive/device paths, symlinks in payload directories, trailing dots and
case-insensitive aliases reject. Kinds and native-code extension/magic rejection use the existing
production policy. Signature validity never substitutes for payload verification.

The host owns a separate trusted-policy JSON file. This template requires real provisioned public
keys and their corresponding IDs, supplied independently of received envelopes:

```json
{"schema_version":1,"application":"reference-app","channel":"stable","keys":[{"id":"<sha256-of-raw-public-key>","public_key":"<64-lowercase-hex-digits>","actions":["deploy"]}]}
```

At most sixteen public keys are accepted. Actions are explicit deploy/rollback permissions. Policy
objects own immutable keys and context. Key rotation/revocation takes effect for future activation
when the host opens the new policy; it does not erase already accepted content. Private keys never
belong in envelopes, policies, the content ledger, arguments as values, logs or Beads. The signer
reads a regular caller-owned PEM file, snapshots at most 8 KiB, and on POSIX requires owner-only
permissions. It uses a protected temporary key copy and checks the Ed25519 public-key DER shape
before signing. Temporary copies are removed on normal return; host cleanup owns abrupt-process
remnants. Python does not guarantee in-memory key zeroization. Encrypted/HSM-backed keys and formal
key lifecycle management remain separate adapters. Windows ACL protection remains host policy.

`LiveOpsRegistry` owns a local caller-selected root and one application/channel namespace. POSIX
roots must be caller-owned without group/other write permissions; the database path cannot be a
symlink or hard-link alias; the database also requires caller ownership and protected write
permissions on POSIX. The root and its parents must be trusted storage. Every call opens/closes its own SQLite
connection; foreign keys, explicit transactions and synchronous=FULL preserve the ledger's commit
boundary. Signature checks and deploy-directory reads happen before the write transaction. The
transaction checks the persistent high-water generation, verifies/reuses immutable payload bytes,
inserts the complete generation and updates the active pointer together. Failure rolls back all of
these writes. No file tree or remote app is independently activated outside this ledger.

Readers explicitly pin a generation and receive owning bytes through `read(token,path)`; existing
pins continue reading the old content across activation/restart. A read currently validates the
whole bounded bundle before returning one payload; native streaming/cache adapters remain separate.
Release is idempotent. Pins are
persistent references, not time leases: supervisors must release owned tokens after crashed
consumers. There are at most 128 pins. Draining requires a retired, unpinned, non-known-good
generation and removes only unreferenced payloads. Caller-owned exported bytes remain theirs.

Activation alone does not mark content healthy. The host must inspect/use the current generation,
then explicitly call mark_good. Only the two latest acknowledged healthy generations are retained
as protected rollback targets. A rollback requires a rollback-authorized key, matching target
entries and a retained known-good target. It creates a **new higher generation** containing those
verified bytes, preserving anti-replay state. Current/old signed generations cannot be reapplied;
a caller uncertain after a failed response inspects status before retrying with a new generation.
The high-water mark survives drain and restart; backup restoration must preserve it.

The default payload quota is 256 MiB of unique bytes, configurable by the registry host up to
8 GiB. There are 31 normal deployment slots plus one reserved rollback slot. Terminal snapshots
and persistent pins count toward resource admission. Rollback reuses existing verified blobs;
additional rollback admission still needs a free metadata slot. Root ownership, backups, disk
capacity, reader cleanup, health decisions and process supervision belong to the host.

`manifest_for_payloads()` constructs a deploy manifest from portable paths mapped to (kind,bytes).
`rollback_manifest(new_generation,target)` constructs the unsigned known-good rollback descriptor.
The operator signs those manifests using the chosen private-key file, then the recipient applies
them using only trusted public-key policy and verified payloads:

```text
SignedLiveOps.py [--openssl /trusted/bin/openssl] sign manifest.json --private-key release.pem --output signed.json
SignedLiveOps.py apply signed.json --root state --policy trusted.json --payload-directory payloads
SignedLiveOps.py status --root state --policy trusted.json
SignedLiveOps.py mark-good --root state --policy trusted.json --generation 1
SignedLiveOps.py rollback-manifest --root state --policy trusted.json --generation 3 --target 1 --output rollback.json
SignedLiveOps.py sign rollback.json --private-key rollback.pem --output rollback-signed.json
SignedLiveOps.py apply rollback-signed.json --root state --policy trusted.json
```

The `pin`, `read`, `release` and `drain` commands expose reader lifecycle operations. `read` writes
one owning payload to an explicitly chosen output file. All CLI errors use fixed categories without
private key/input dumps. `build.signed_liveops` is registered for manual-Action acceptance with
runtime-generated private keys, an RFC8032 public verification vector, tamper/context/action/native
policy rejection, real subprocess readers/activators, health-gated rollback, persistent pins,
transaction-failure recovery, quota rejection and the rollback reserve. See
[validation status](signed-liveops-validation.md); none of those runtime cases is claimed passed yet.


Numeric Shared DDC/distributed-worker service binding does not perform reverse DNS. The bound
address supplies HTTP server metadata directly, so startup readiness is independent of ambient
resolver availability. The existing ten-second readiness and authenticated process/lease checks
remain unchanged; acceptance injects a failing resolver to enforce this property.

## Generated typed replication codecs

`ReplicationCodegen.py --reflection <metadata.json> --bindings <bindings.json> --output <codec.hpp>`
consumes the existing `NexoraTool.py reflect` schema_version1/nexora-clang-ast-v1 format and an
explicit binding document. Clang metadata supplies complete record/member names and types; binding
IDs, compatibility, policy, kind and byte/quantization bounds are authoritative, never inferred from
source declaration order. Inputs cap1MiB each,256 reflected records/256 fields each,16 selected codecs,
256 live and256 explicitly retired IDs per codec,64-character ASCII identifiers/256-character C++
type and relative .h/.hpp include paths. Codecs must end in `Codec`. Every selected record field has
one exact binding. IDs are explicit nonzero uint16; retired IDs cannot be assigned. Schema IDs are
unique nonzero uint32 and versions nonzero uint16. Exact JSON keys/scalar types/duplicate keys/member
and ID collisions/unsafe C++ tokens/include traversal/unsupported source types refuse before output.

Selected public C++ aggregates support int64_t/uint64_t and vector<byte>, using immutable Network
schemas and direct member/switch code. JSON wires signed/unsigned/bytes must match canonical reflected
spelling. Bytes need maximum_bytes0..65536. Numeric quantization has ordered int64 bounds/bits1..63;
unsigned minimum cannot be negative. OwnerOnly requires optional fields. state codecs emit complete
OwnerOnly/InitialOnly policy tables; event kind forbids these per-field privacy flags because event
authorization remains explicit at the host. Additional finite floating scalar/three-vector bindings are specified below. Unsupported
PredictionState/other vector/RPC families refuse instead of producing incomplete codecs. Migration/version negotiation and retired ID history
are maintained by the host/binding author, not automatically discovered.

Output is a deterministic ASCII C++20 header, max4MiB. Selected codecs and numeric field IDs sort
before a normalized contract digest; metadata/binding order and absolute workspace/source filenames/
timestamps do not change bytes. The explicit relative include path remains a semantic input. C++
member access/compiler constraints validate the chosen cpp_type, exact scalar/vector member types
and nonstatic addressable data members, and require a public aggregate with
nothrow default construction/move assignment. Publication stages the complete header, then atomically
replaces one output in its directory; failure preserves the previous output and removes temporary
files. This is one-file atomic publication, not a multi-file transaction. Generated build output is
not committed. Codegen/compiler execution follows manual-only build policy.

[Generated replication validation](../../Tests/Network/generated-replication-validation.md) passed ✅1156 required executions at `65a7bf0d` in
[manual Action 47605135823](https://github.com/jimlee1972/Nexora/actions/runs/47605135823) (902 regular+254 focused), zero selected skips/failures/errors.
All four Linux profiles ran real Clang metadata/generation and compiled both consumers, validating
independent schema/policy/IDs/typed integer-byte-quantized/opaque/optional-absence/actual privacy and
ACK-initial absence, aliases and full four-entry-point allocation rollback. Native process matched
768 independent Python FNV/PRSN/typed/presence rows and real renamed-source/reordered-spec byte
reproduction, bounded invalid manifest/JSON/type/retired-ID/token/path and atomic-publication faults.
Generated actual UDP/DTLS reliable events/two OS peers passed independent full payload and typed
reconstruction/commit-reset barriers/old epoch/loss/queue/MTU/fresh stdin PSK. Ten ZIPs/JUnit/SDK/all
retained-new proofs and344 canonical hashes(142 generator inputs), five controls independently
verified in the [source-bound receipt](../../Tests/Hardening/generated-replication-native-acceptance-2026-12-06.json). Captured actual Clang driver/version/size/hash,
reflection and compiled-header bytes agree with source/JUnit/artifact witnesses; this is not full
toolchain pinning. Eight14-source/Core-only/stripping/no-reverse graphs unchanged. Focused Windows/
macOS scopes separate; reference fixtures are native Linux only. The gate records the actual selected Clang driver path/version/size/hash,
canonical reflection bytes and generated header bytes. Driver evidence does not pin the complete
compiler/shared-library toolchain. Broader type/attribute/codegen migration/production/physical/full
replication acceptance remains open.

ContractHash covers the versioned generator/binding semantics and is host metadata, not a PRSN wire
field, authentication or implicit negotiation. Adopting/changing typed codec, byte/presence/policy
semantics against existing raw fields requires explicit schema ID/version migration and host
agreement; the ordinary schema hash alone cannot establish that agreement.

The reference generated fixtures are native Linux test targets. Non-Linux and cross builds retain
their existing targets; no implicit Clang dependency is added there. Consumers explicitly provision
Clang when invoking reflection/codegen. Generated early-return guards use braces under unchanged
compiler warning/error settings. Initial diagnostic Action47604654415 reached real generation but
failed GCC misleading-indentation errors; none of that run is accepted as final evidence.

## Finite floating replication codecs

The generated codec supports explicit `float32`, `float64`, `float32x3` bindings for public
aggregate `float`, `double`, `std::array<float,3>` members. IEEE754 binary32/binary64 support is
checked at compilation. Fixed existing Bytes fields carry4/8/12 canonical little-endian bytes;
no new WireType or packet format. Finite representations preserve exact bits, including signed
zero, subnormals and finite endpoints. Integer-bit exponent checks reject NaN/infinity on encode
and before constructing incoming values. All three vector components validate before publication;
raw finite fields perform no rounding or clamp. The integer-only quantization key and
maximum_bytes on these fixed numeric types still refuse; explicit floating_quantization
opt-in is described below. Existing integer
bindings and semantics remain unchanged. Unsupported vector sizes/element types still refuse.

The existing256-field/64KiB bounds, owning unknown values, per-ID optional absence, actual ACK
OwnerOnly/InitialOnly policies and all four staged output/alias/allocation contracts apply.
Absent optional members decode to positive zero and stay absent; latent nonfinite source values
in absent fields are ignored. Immutable code/schema/policy tables own no runtime source spans or
reflection metadata. Caller serializes access and owns binding agreement/schema migration, peer/
target authorization, event effect/commit ordering, clocks/IO and World publication. ContractHash
identifies typed binding semantics as host metadata, not authentication or wire negotiation;
Bytes schema hash alone cannot distinguish opaque and floating codecs. Adopting a typed codec
requires explicit schema ID/version migration and host contract agreement. Runtime FP environment
control, other type families/PredictionState/RPC, production/full replication
and physical acceptance remain open.

[Floating replication validation](../../Tests/Network/floating-replication-validation.md) passed ✅1184 required executions at `1856810b` in
[manual Action 47608458579](https://github.com/jimlee1972/Nexora/actions/runs/47608458579):930 regular+254 focused, zero selected skips/failures/errors.
All four Linux profiles ran real Clang generation/compiled consumers, independent schema/policy/hash/
finite scalar-vector bits, signed zero/subnormal/endpoints, optional absence/opaque/actual ACK privacy
and initial absence, aliases and all four allocation sweeps. NaN/Infinity/bad vector components and
fixed4/8/12 lengths refuse with old output preserved. Native process matched768 independent Python
integer-bit FNV/PRSN/presence/opaque rows, renamed-source/reordered-spec byte reproduction and unsafe/
float quantization/type/atomic-publication refusal. Actual UDP/DTLS reliable events/two OS peers passed
complete independent bytes and generated bit-exact typed decode, duplex50,000-byte/empty, commit-reset
barriers/old epoch/loss/queue/MTU/fresh stdin PSK. Ten ZIP/JUnit/SDK/all retained-new proofs and351
canonical hashes(149 domain inputs), five controls independently checked in the
[source-bound receipt](../../Tests/Hardening/floating-replication-native-acceptance-2026-12-06.json). Actual Clang driver/header/reflection identities agree with
source/JUnit/artifact witnesses; not full compiler/shared-library pinning. Eight14-source/Core-only/
stripping/no-reverse graphs unchanged. Native Linux scope, focused Windows/macOS scopes separate. Actual Clang/reflection/generated header provenance and native tests run
only in native Linux manual Actions; no new dependencies, C ABI, Network sources or reverse edges.

## Generated floating quantization bindings

The canonical reflection generator accepts an explicit `floating_quantization` field object with
exact integer `minimum`, `maximum`, `bits` for float32/float64/float32x3 members. Bounds and precision
match the accepted standalone floating codec: exact binary32/vector integer endpoints within
[-2^24,2^24],1..24 code bits; binary64 within[-2^53,2^53],1..53 bits. Ordered constants are valid.
Non-floating fields, null/extra/wrong scalar keys, reversed/out-of-range endpoints and unsupported
widths refuse before atomic output. The existing integer `quantization` key remains integer-only;
no implicit raw-to-quantized opt-in or maximum_bytes on fixed numeric fields. Unopted fields omit
the new normalized key, preserving prior contract/header bytes and wire behavior.

Generated direct members invoke the shared exact integer floating encoder/decoder, charge actual
per-component code bytes, and retain sorted stable IDs, complete policies, owning opaque fields,
per-ID optional absence/default positive zero and all four staged output/alias/allocation contracts.
Three noexcept allocation-free `ValidateFloatingQuantizedField` overloads share the encoder's exact
schema/options/source checks and integer code preparation. Generated Encode preflights every present
quantized scalar/vector before allocating any field payload; optional latent bad values are ignored.
Validation retains no inputs or state. Encode then recomputes codes into owning staged payloads;
no saved preparation ticket or cache. Decode publishes only the whole staged typed value. Quantized
reconstruction is intentionally lossy, with normalized ties-greater codes, IEEE nearest-even values
and canonical positive quantized zero. Existing raw finite codecs preserve bits when not opted in.

Floating options participate in normalized ContractHash as host metadata; ordinary Bytes schema
hash/PRSN fields do not include them. Host must explicitly agree identical bindings/type/order/options
and migrate schema IDs/versions when adopting/changing semantics. No automatic negotiation/auth,
policy attribute discovery, World effects, IO/clocks or dependencies/C ABI/wire formats are added.
Network remains14 sources/Core-only. Full attribute/type families/PredictionState/physics/arbitrary
real endpoints/production/physical/full replication gates remain open.

[Generated quantized validation](../../Tests/Network/generated-quantized-validation.md) passed ✅1240 required executions at `ead37793` in
[manual Action 47614411888](https://github.com/jimlee1972/Nexora/actions/runs/47614411888):986 regular+254 focused, zero selected skips/failures/errors.
All4Linux real Clang-generated headers compiled and passed independent schemas/IDs/policy/contract/
Fraction code and IEEE reconstruction, actual ACK privacy/InitialOnly absence/opaque/optional values,
all3 noalloc source validators/every floating family generated pre-payload range refusal, exact byte
limits/padding/aliases/all four allocation sweeps. Compiled process matched768 independent Python
Fraction/IEEE-bit/FNV/PRSN/presence rows. Real renamed-source/reordered specs/unsafe-bounded manifests/
atomic failure, explicit option-vs-schema contract identity/no implicit opt-in and both prior accepted
integer/raw-finite compiled-header SHA256 values passed after fresh real reflection. Actual generated
UDP/DTLS reliable events/two OS peers passed complete independent code bytes and typed reconstruction,
duplex50,000-byte/empty/commit-reset barriers/old epochs/actual ACK/loss-pressure-MTU/fresh stdin PSK.
Ten ZIP/JUnit/SDK/all retained-new proofs and364 canonical source hashes(162 domain inputs), five
controls independently checked in the [source-bound receipt](../../Tests/Hardening/generated-quantized-native-acceptance-2026-12-06.json). Actual selected Clang driver/
header/reflection hashes matched source/JUnit/artifacts, not full compiler/shared-library pinning.
Eight14-source/Core-only/stripping/no-reverse graphs unchanged. Native Linux new fixture scope;
focused Windows/macOS separate. No local configure/compiler/codegen/native execution.

## Generated Boolean and UTF-8 members

Canonical reflection bindings additionally accept exact public `bool`/`std::string` members with
explicit JSON wires `boolean`/`utf8`. Both map to existing Bytes schema fields. Boolean has exactly
one canonical byte0 or1; every other value/length refuses before publishing typed output. UTF-8
requires maximum_bytes0..65536 (a byte bound, not character count); field and whole-wire limits both
apply. Empty text can be present, independently of optional absence. Required presence, OwnerOnly/
InitialOnly state policies, event host authorization, owning unknown fields and four staged output/
alias/allocation contracts remain unchanged. Numeric/floating quantization on either family,
maximum_bytes on Boolean and mismatched/unsupported reflected string families refuse before atomic
header output. No implicit mapping from string to arbitrary raw bytes.

Shared allocation-free `generated_detail::ValidUtf8` validates complete Unicode scalar sequences:
reject lone/truncated continuations, overlong forms, surrogate encodings and values aboveU+10FFFF.
It preserves every valid byte, including embedded NUL, BOM, combining forms and noncharacters; no
normalization, grapheme segmentation, locale or text rendering. Encoding preflights capacity and all
present UTF-8 source fields before any field payload allocation; absent latent bad strings are
ignored. Decoder validates the complete incoming string before allocating/staging its owning string,
then moves without throwing. Primitive failure/allocation preserves the old destination; generated
Decode still stages the whole aggregate before publication. Unknown opaque Bytes remain opaque.

Contracts/digests and generated output for existing integer/raw finite/quantized bindings remain
unchanged. New type/byte-limit semantics participate in ContractHash host metadata, not ordinary
Bytes schema hash or automatic wire negotiation. Host agrees identical bindings/types/options and
migrates schema IDs/versions on adoption/change; generated members do not use runtime reflection.
Network stays14 Core-only sources, with no new module/dependency/C ABI/PRSN format/World effects or
IO. Broader type-attributes/PredictionState/RPC/production/physical/full replication remain open.

[Generated text validation](../../Tests/Network/generated-text-validation.md) passed ✅1282 required executions at `58303f64` in
[manual Action 47622632039](https://github.com/jimlee1972/Nexora/actions/runs/47622632039):1028 regular+254 focused, zero selected skips/failures/errors.
All4Linux real Clang-generated Boolean/UTF8/zero-capacity headers compiled into both consumers.
Independent schemas/IDs/policy/kind/contract/complete typed bytes, all1,112,064 valid Unicode scalars,
NUL/BOM/noncharacters/combining preservation, present-empty/false versus absence/opaque, actual remote
ACK privacy/InitialOnly absence and aliases passed. All noncanonical Boolean bytes/lengths and UTF-8
lone/truncated/overlong/surrogate/above10FFFF, quotas/exact schema/required/unknown collision/zero-capacity
refusals preserve output. Immediate allocation denial confirms every present string source preflights
before payloads and malformed incoming primitive validation allocates nothing; valid string allocation
and all four generated entrypoint allocation sweeps retain whole source/output and exact retry.
Compiled process matched768 independent Python strictUTF8/FNV/PRSN/full typed/presence/opaque rows.
Fresh real reflection/renamed sources/reordered specs reproduced compiled headers and all three prior
accepted integer/raw-finite/quantized header digests. Text quota changes ContractHash while Bytes
schemas remain equal; bounded invalid spec/JSON/type/options/keys/retired-ID/tokens/path and real atomic
output failure passed. Actual generated UDP/DTLS reliable events/two OS peers passed complete independent
payload and typed Boolean/UTF8 bytes, duplex50,000-byte/empty/commit-reset barriers/old epoch/owning/
actual ACK/loss-pressure-MTU/fresh private stdin PSK. Ten ZIP/source/recipe/jobs/JUnit/logs/SDK/retained-
new proofs and377 canonical hashes(182 inputs)/five controls independently checked in the
[source-bound receipt](../../Tests/Hardening/generated-text-native-acceptance-2026-12-06.json). Actual selected Clang driver/header/reflection identities matched
source/JUnit/artifacts, not full toolchain pinning. Network14 Core-only/eight stripping/no-reverse
unchanged. Native Linux fixture scope; focused Windows/macOS separate. No local configure/compiler/
codegen/native execution. Host owns binding/type/options agreement/schema migration/auth/effects/IO;
broader types-attributes/PredictionState/RPC/non-Linux/physical/production/full replication remain open.

## Reliable RPC method dispatch

`RpcDispatchStream` adds caller-thread method routing above existing reliable entity events, over
one exclusively borrowed RMC/Connection that outlives the noncopyable/nonmovable dispatcher. It
copies/sorts immutable1..64 method definitions: unique nonzero uint16 ID, ClientToServer/ServerToClient/
Both direction, explicit requires_ownership, nonzero host-assigned64-bit argument_contract and valid
argument schema. Bound options and every descriptor before copying: per-schema<=configured1..256
fields/names<=64 bytes, total<=1024 fields. Invalid role/options/definitions throw without changing
the borrowed channel. Methods/options are immutable borrowed views until dispatcher destruction.

RegistryHash is canonical FNV over RPC1/version1, argument byte/field limits and sorted method IDs/
direction/ownership/argument-contract/schema ID/version/hash. Local Client/Server role and pending
resource caps are excluded, so complementary peers with different local resource budgets agree.
The host explicitly versions argument_contract for actual typed bindings/options: Bytes schema
hash alone cannot distinguish Boolean/UTF8/quantization semantics. This consistency fingerprint is
not authentication, automatic negotiation or cryptographic collision resistance. An owning RpcCall
contains epoch/ID/registry/method/generational target/parameter Snapshot. Submit rejects a mismatched
registry stamp before encoding, including a captured call from a different contract.

New calls reuse unchanged NRE1/PRSN/NRC1 framing. Fixed RPC1 schema0x31435052/v1 has exactly three
required fields: method1U64, registry2U64, arguments3Bytes containing canonical exact current argument
PRSN. Nested/outer snapshot IDs equal NRE1/call ID; RMC message IDs are independent. Envelope overhead
is97 bytes plus nested PRSN. Options bound wire125..65536<=RMC, arguments28..wire-97(default60000),
argument fields1..256(default256), pending calls1..8(default8), pending bytes wire..524288(default131072).
Required/type/count/duplicate/byte checks and logical pending caps precede parameter serialization;
source/envelope stages before the existing event admission gate. Only accepted queueing publishes
source IDs/full-wire charges. Each source obligation persists until its exact remote application
ACK, even after RMC fragmentation completes; newer ACKs do not silently evict older calls.

Consume performs allocation-free NRE/RPC envelope/registry/method/remote-direction/trusted ownership/
bounded nested TLV/schema/id/required preflight. sender_owns_target defaults false; host supplies its
current authoritative decision after binding the authenticated peer and target. It stages owning
arguments before the existing event Consume last fallible gate, then transfers the outer event and
publishes the complete RpcCall without throwing. Refusal/exception preserves state/fences/charges/
call/channel. Structurally valid stale IDs discard before parameter decoding, without redelivery or
new ACK. New data backpressures while one application commit is pending, even after TakeCall;
unaccepted complete data must be retained/retried in order. ACK traffic can still retire local TX
while an incoming call remains untaken. Rejected unauthorized/malformed outstanding TX is never
silently acknowledged: host explicitly retries, disconnects or coordinates reset per its policy.

TakeCall moves owning parameters without allocation, does not run a callback or ACK, and preserves
the epoch/ID obligation. The generic layer checks schema/shape, not generated typed value semantics;
host must explicitly select/decode the registered typed codec and recheck current target generation/
ownership immediately before effects. Host handles a call once(applied or intentionally rejected),
then Commit(epoch,id). Commit before host Take refuses. ACK queue refusal/exception retains the exact
identity for retry without repeating effects. No handler result/request-reply/cancellation/timeout/
rate scheduler, implicit IO/clocks/workers, native function-pointer deserialization, World writes,
persistence or durable/cross-crash exactly-once behavior. Logical charges exclude RMC/transport/
decoded outputs/temporary copies/allocator/RSS overhead.

Strictly newer channel-first Reset clears both-direction obligations/call/ID fences/channel clock,
retaining immutable registry. Taken calls own parameters and registry identity across reset/destruction.
Reconnect, dispatcher or registry replacement requires a fresh coordinated epoch before reuse;
NRC1 ACKs identify epoch+ID without a registry field. Host owns authenticated routing, rates,
controller/application scheduling, current ownership/generation, binding agreement/schema migration,
IO/clocks/effects and reconnect policy. Network stays14 sources/Core-only/no reverse dependency;
implementation extends existing SnapshotStream.cpp, with no new module/dependency/C ABI/old-wire change.
Full method/function reflection-codegen, request/reply, unreliable/rate/hosting/non-Linux/physical/
production/full RPC and replication gates remain open.

[RPC dispatch validation](../../Tests/Network/rpc-dispatch-validation.md) passed ✅1310 required executions at `4e29cfef` in
[manual Action 47627490586](https://github.com/jimlee1972/Nexora/actions/runs/47627490586):1056 regular+254 focused, zero selected skips/failures/errors.
All4nativeLinux compiled actual Clang-generated Boolean/UTF8 argument codecs into RPC consumers;
shared actual compiler/header/reflection/source witnesses independently verified with the retained
GeneratedText domain. Independent literal registry/schema identities,512 duplex typed-decoded/handled
calls, multiple methods/directions/default ownership denial+same-input retry, explicit Take versus
Commit/exact ACK, noalloc logical source caps/Take/registry-role-ownership-nested preflight, immutable
copied registry/owning stamps across reset and zero emitted optional parameters passed. Constructor/
Submit/Consume/Commit full allocation sweeps preserve source/registry/call/fences/charges/channel and
exact retry;64 methods/1024 fields/names/options/typed-contract mismatch/same-schema fence, malformed
nested identity/schema/type/count/order, exact125-byte minimum, retained logical TX byte charges
post-fragmentation, ACK queue pressure/retry/ACK progress while call untaken and terminal identities
passed. Host explicitly rejected malformed generated Boolean before simulated effects, confirming
schema/shape dispatch does not substitute typed semantic validation. Separate compiled process matched
768 independent Python registry-FNV/schema/nested PRSN/NRE1/NRC1/full parameter+ACK rows, four methods/
two sender roles/full unsigned identities-target generations/large-empty-zero args/opaque and actual
generated typed decode. Actual UDP/DTLS/two OS peers passed independent complete call/registry/method/
target/parameter bytes and generated typed values, real owner denial+trusted retry/duplex50,000-byte-
empty/application commit-reset-ready barriers/old epochs/owning/actual loss-pressure-MTU/private fresh
stdin PSK. Ten ZIP/source/recipe/jobs/JUnit/logs/SDK/retained-new proofs and383 canonical hashes
(188 inputs)/five controls independently checked in the [source-bound receipt](../../Tests/Hardening/rpc-dispatch-native-acceptance-2026-12-06.json). Network14
Core-only/eight source-stripping/no-reverse graphs unchanged. Native Linux fixture scope; focused
Windows/macOS separate. No local configure/compiler/codegen/native execution. Host owns auth/routing/
rates/typed binding agreement/schema migration/current generation-ownership/effects/IO and fresh
coordinated epochs on reconnect/dispatcher-registry replacement. No callbacks/workers/World writes;
full method-function codegen/request-reply/unreliable-timeout/rate-hosting/non-Linux/physical/
production/full RPC-replication remain open.

## Generated typed RPC bindings

The optional exact `rpc_registry` object in ReplicationCodegen bindings has a safe unique name
ending in RpcRegistry, explicit binding_version1..uint32MAX and1..64 methods. Each method has a
unique nonzero uint16 ID/safe nested name, selected event codec name, client_to_server/
server_to_client/both direction and required boolean requires_ownership. Codec/static member/
registry-name collisions, implicit callbacks/timeouts/unknown keys/invalid scalars/duplicate IDs
and names refuse before publication. Sum of argument schema fields across methods is<=1024.
Unopted normalized models/generated headers remain byte-for-byte unchanged.

Each argument_contract is the first8 SHA-256 bytes interpreted little-endian(nonzero required)
of canonical sorted compact ASCII JSON+newline: generator nexora-rpc-binding-v1, binding_version,
relative header and the complete normalized selected codec including types, IDs, required/optional,
policy, retired IDs and byte/integer/floating quantization options. Methods sharing one codec/version
share its typed argument contract; dispatch registry separately fences method ID/direction/ownership.
Version or typed options changes alter the contract even when generic Bytes schema hash is unchanged.
This consistency identity is not authentication/cryptographic collision proof/automatic negotiation.
The host agrees versions and coordinates fresh epochs on reconnect/registry replacement.

Generated registry Methods() returns a borrowed immutable static sorted span until process teardown;
first initialization may allocate/copy schemas and throw, with normal C++ static initialization retry.
The dispatcher still copies/bounds these definitions. Each nested method exposes Id/Direction/
RequiresOwnership/ArgumentContract/Codec and direct Matches/Prepare/Decode functions. After schema
warmup, matching checks are allocation-free and compare the full descriptor/schema ID/version/hash.
Prepare requires nonzero bound epoch/ID/valid target, matching method, then actual typed Codec::Encode;
it stages owning RpcCall stamped with current stream epoch/registry and publishes by no-throw move.
It does not queue, enforce call direction/ownership, execute effects, mutate stream/channel or ACK.
Decode requires current epoch/registry/ID/method/valid target/equal argument Snapshot ID and matching
method before actual typed Codec::Decode; typed semantic errors and exceptions preserve the previous
output. Malformed identities refuse before decoding/allocation. Successful values own their data.

The host explicitly Submits prepared calls, authenticates/routes peers and supplies current ownership
to dispatcher Consume. It Takes a call, selects generated typed Decode, rechecks live target generation
and ownership, applies or intentionally rejects once, then Commits/retries ACK without repeated effects.
No callback/function-pointer serialization/World write/implicit IO/workers/automatic method discovery,
request-reply/timeouts/persistence/durable exactly-once. Existing Network14 Core-only/eight stripping/
no-reverse graphs/dependencies/C ABI/NRE1-PRSN-NRC1 unchanged. Generated output is not committed.

[Generated RPC validation](../../Tests/Network/generated-rpc-validation.md) passed ✅1338 required executions at `b882d014` in
[manual Action 47630951650](https://github.com/jimlee1972/Nexora/actions/runs/47630951650):1084 regular+254 focused, zero selected skips/failures/errors.
All4nativeLinux actual Clang generated the registry/typed wrappers and codecs compiled into both
consumers, including methods named RpcCall/std with fully qualified runtime/standard types; actual
driver/version/bytes/hash/header/reflection/fixture/binding witnesses independently
verified, shared compiler/reflection/fixture identities match retained GeneratedText. Four prior
accepted generated headers reproduced byte-for-byte. Independent literal complete typed-contract/
schema/registry references,512 duplex explicitly handled calls/generated Prepare-Decode/real channels/
full nested wire/exact ACK/owner denial-trusted retry/owning noalloc Take/two event codecs/exact empty
UTF8/old owning call refusal after fresh epoch passed. Full identity/descriptor noalloc refusals,
source UTF8/capacity/canonical Boolean semantics, both actual allocation sweeps with different prior
sentinel outputs/whole stream-channel unchanged/exact retry and no implicit queue/direction gate
passed. Actual codegen64methods1024fields bounds/rejected65methods1088fields/exact manifest/scalars/
unsafe collisions, independent canonical SHA-256 typed contracts/version-options migration beyond
same Bytes schema, reordered methods-bindings-metadata/renamed source/determinism/atomic publication
faults/bounded JSON passed. Separate compiled process matched768 independent Python complete typed-
contract/FNV/schema/registry/nested PRSN/NRE1/NRC1/full parameter+ACK rows, multiple methods/two roles/
full unsigned identities-target generations/large-empty-opaque and actual generated typed wrappers.
Actual UDP/DTLS/two OS peers passed full independent owning call/registry-method-target-param/typed
values, real ownership refusal+retry/duplex50,000-byte-empty/application commit-reset-ready barriers/
old epochs/owning/actual ACK/loss-pressure-MTU/fresh private stdin PSK. Ten ZIP/source/recipe/jobs/
JUnit/logs/SDK/retained-new proofs and389 canonical hashes(194 inputs)/five source controls verified
in the [source-bound receipt](../../Tests/Hardening/generated-rpc-native-acceptance-2026-12-06.json). Network14 Core-only/eight stripping/no-reverse/dependencies/
C ABI/NRE1-PRSN-NRC1 unchanged. No local configure/compiler/codegen/native execution. Native fixtures
Linux only; focused Windows/macOS separate. Host explicitly owns auth/routing/current ownership-
generation/effects/Commit/schema-version agreement/fresh coordinated epochs. No callback/implicit
queue/effects/ACK. Full function AST/attribute discovery/automatic effect binding/request-reply/
unreliable-timeout/rate hosting/non-Linux/physical/production/full RPC-replication remain open.

## Fair reliable RPC fanout

`RpcFanout` owns bounded frozen per-peer RpcCall sources and caller-thread fair admission above
existing RpcDispatchStream. Options require1..64 offers,125..4194304 logical source bytes and
1..65535 attempts. Each nonempty Begin cycle is a strictly increasing nonzero uint64 and requires
idle/no held event. Host supplies unique nonmovable borrowed stream pointers and unique nonzero
opaque peer tags; tags do not authenticate or select routes. Serialize input/peer/scheduler access.
The host keeps each peer alive until that offer completes or Cancel releases it.

Before any allocation/copy, bound the entire batch: nonnull peers/sources, nonzero call epoch/ID/
registry/method, valid generational target, argument Snapshot ID equal to call ID,<=256 known+opaque
fields with unique nonzero IDs/valid wire types, canonical PRSN charge28+7perfield+payload<=65439.
Full logical RPC wire charge is that amount+97,125..65536 per offer. Sum must fit the configured
source budget. Bounds/duplicates/cycle/busy refusal changes no scheduler/peer/channel state.
Then deep-copy every source into a staged vector before no-throw batch publication; caller source
mutation/destruction cannot affect retries. Logical caps exclude allocator/RSS/temporary/peer/RMC/
transport costs. Per-peer method/schema/typed semantics/direction/options/epoch/registry and actual
queue admission remain explicit peer Submit results at Pump; typed decoding remains host-owned.

Pump attempts at most one unfinished peer, round-robin past completed entries. Backpressure alone
retries while attempt<maximum_attempts; every other result and exhausted Backpressure finish that
offer. Exactly one held owning scalar metadata event gates further work/new batches. It contains
cycle/tag/frozen epoch-ID-registry-target-method/current peer epoch/attempt/result/retry; no source
pointer or parameter span. TakeEvent moves without allocation. A failed Submit allocation preserves
this attempt/cursor/frozen source/event/peer/channel; accepted earlier peers remain committed.
After Submit returns, only statically proven no-throw event publication/scalar/destruction remains.
An accepted/terminal offer immediately drops its borrowed peer and source charge. Acceptance means
queued RPC admission, not remote typed handling or ACK; existing exact per-peer ACK obligations remain.

Cancel drops pending data/references only, preserves cycle fence and any held event(whose retry bit
records publication time), and leaves already admitted peer/channel obligations untouched. Host may
Consume/Reset borrowed peers between pumps; frozen call epoch/registry guards report stale refusals
without automatic rewriting/retry. No cross-peer transaction, auth/routing/ownership decisions,
callbacks/IO/clocks/workers/current target checks/effects/Commit/remote ACK are implicit. Existing
Network14 Core-only/eight source-stripping/no-reverse graphs/dependencies/C ABI/NRE1-PRSN-NRC1 remain
unchanged. Implementation extends existing SnapshotStream.cpp.

[RPC fanout validation](../../Tests/Network/rpc-fanout-validation.md) passed ✅1366 required executions at `226ccb4b` in
[manual Action 47634685559](https://github.com/jimlee1972/Nexora/actions/runs/47634685559):1112 regular+254 focused, zero selected skips/failures/errors.
All4nativeLinux compiled actual retained Clang-generated typed registry/codecs into both consumers;
shared actual compiler/header/reflection/fixture/binding and OpenSSL SDK identities verified.
Actual blocked-peer fairness with two uncommitted source obligations, other peer full typed handling/
Commit/exact actual ACK before first retry, large frozen source surviving input mutation and512
additional typed deliveries in256 cycles passed. Whole owning parameter/wire checks, independent
peer ACKs, held owning metadata/noalloc Take and stale captured epoch refusal after host reset passed.
All noalloc batch refusal/unique peers-tags/field bounds/structural checks/125..65536 exact charges/
configured budget,64 actual owners/exact4MiB source copies, finite Backpressure attempts, Cancel
preserving held event/fence/admitted work and terminal method/direction/registry/epoch refusals passed.
Both Begin/Pump actual allocation sweeps preserve whole source/scheduler/attempt-cursor/peer/channel
and exact retry; terminal unsigned cycle/tag and noalloc cleanup passed. Separate compiled process
matched768 independent batch scenarios: Python round-robin/skip-done/finite-attempt/frozen charge-
release/cancel/owning event/full unsigned ledger, separately authored FNV registry/schema/complete
typed arguments/nested PRSN/NRE1/NRC1 accepted wire+ACK, large-empty-opaque params and actual typed
consumers. Actual shared single server port/UDP-DTLS/two clients/three OS peers passed explicit
numeric admission/router pumping/fresh per-link private stdin PSKs, full independent registry-method-
epoch-ID-target-parameter bytes/actual typed decode. Paused client0 decode-ACK allows client1 complete
first; exact frozen retry waits actual per-peer ACK, host effects/Commit explicit, complete input/raw
fragment retained under pressure. All4 outbound calls fully handled/remotely ACKed before child0
closure; child1 then completed a fresh actual C2S RPC/default ownership denial+trusted same-input
retry/typed host effects-Commit/exact remote ACK before parent invalidated the remaining child and
retired owning queues. Actual loss/queue pressure/MTU and deterministic loopback/RMC older completed
message before newly ready message on release passed without a sleep-based value/order oracle.
Ten ZIP/source/recipe/jobs/JUnit/logs/SDK/all retained-new proofs and395 canonical hashes(200 inputs)/
five source controls verified in the [source-bound receipt](../../Tests/Hardening/rpc-fanout-native-acceptance-2026-12-06.json). Network14 Core-only/eight
stripping/no-reverse/dependencies/C ABI/NRE1-PRSN-NRC1 unchanged. No local configure/compiler/codegen/
native execution. Native fixtures Linux only; focused Windows/macOS separate. Host owns auth/routes/
current target-generation-ownership/typed handling/effects/Commit/epochs/lifetimes/IO. No implicit
callbacks/IO/effects/ACK or cross-peer transaction. Full global hosting/function AST/attributes/
requestreply/nonLinux/physical/production/full RPC-replication and parent remain open.

## Caller-clock RPC receive admission

RpcDispatchStream retains its old four-argument constructor symbol and unlimited default. An
additive five-argument constructor copies/sorts immutable RpcAdmissionRule entries: method0 is
this peer's aggregate, nonzero scopes must be registered methods; absent scopes are unlimited.
At most65 unique scopes(aggregate+64methods), calls per_second/burst1..65535, bytes per_second
1..4194304/burst125..4194304. Preflight all bounds/scopes/duplicates before rule copy. Local
policy is excluded from the existing registry hash; C ABI, NRE1/PRSN/NRC1, generated bindings,
old enum values, Network14 Core-only/eight source-stripping/no-reverse graphs remain unchanged.

New RateLimited is appended to RpcConsumeResult. Canonical outer identity/registry/method/role/
trusted ownership/nested schema preflight precedes a nonallocating aggregate+method eligibility
check, before decoded allocation. Charge one call and the full complete NRE1 message bytes to
both applicable scopes once, only after the existing reliable event receive succeeds. Refusal
or allocation failure changes no admission clock/credits/fractions/counters, stream/channel or
caller-owned input. ACKs, stale calls and pending-commit handling keep existing behavior without
quota accounting. Caller retains the same complete rate-limited message for ordered retry; do
not discard it or block control ACK draining behind it. A message larger than a configured byte
burst never becomes eligible; host chooses an explicit rejection/disconnection/reset policy.

AdvanceAdmissionClock(milliseconds) is explicit, monotonic, noexcept and allocation-free: backward
returns false unchanged, equal is a no-op; it reads no system clock and never advances channel/
transport IO. Integer thousandths retain fractional credit; clipping a full bucket drops excess.
Saturation precedes multiplication to handle uint64 MAX elapsed without overflow or floating point.
AdmissionRules is immutable borrowed storage for the stream lifetime; AdmissionState is an owning
optional scalar snapshot with remaining whole/fractional credit and saturating epoch-local admitted
call/byte counters. Serialize stream/clock/input access. Successful strictly newer channel-first
Reset refills bursts and clears fractions/clock/counters; failed Reset preserves all state.

Admission is not typed application acceptance. Host still TakeCall, decodes generated parameters,
checks live target generation/ownership, applies or intentionally rejects effects once, then Commit;
ACK pressure retries Commit without replaying effects. Typed rejection after admission consumes
credit; no refund. No callbacks, automatic IO/workers, authentication, global listener/transport
policing or request/reply behavior is added.

[Receive admission validation](../../Tests/Network/rpc-admission-validation.md) passed ✅1394 required executions at `02294af7` in
[manual Action 47639369254](https://github.com/jimlee1972/Nexora/actions/runs/47639369254):1140 regular+254 focused, zero selected skips/failures/errors.
All4nativeLinux compiled retained actual Clang-generated typed bindings into both new consumers;
shared actual compiler/header/reflection/fixture/binding and OpenSSL SDK identities verified.
512 actual typed calls passed independent full nested wire/aggregate-method full-byte charges,
noalloc quota refusals/default ownership denial/same-input retry/stale and ACK no charge/explicit
host Take-decode-Commit-actual ACK, clock-only refill/MAX saturation/owning snapshots/epoch reset.
65 copied scopes/extreme valid rates-bursts/all bounds/fraction333-334ms/byte-ceiling boundaries/
unlisted-method independence/duplex ACK with exhausted held call/typed rejection charged/preflight
priority and both complete constructor/receive allocation-failure sweeps passed with whole input/
channel/stream/quota-clock-counter strong retry.768 independent Python Fraction scenarios matched
2304 exact observations of whole-thousandth credits/counters/status/pending obligations/equal-
backward-MAX caller clocks/permanently oversized calls/full independently authored FNV schemas-
registry/nested PRSN-NRE1-NRC1 bytes+actual ACK through compiled paired channels/typed consumers.
Actual UDP-DTLS duplex/two OS peers/50000-empty typed args/default-owner denial/trusted same-input
retry/host commit-release barriers/owning old calls/epoch2 reset-ready/loss-pressure-MTU/fresh
private stdin PSKs passed caller-clock rate-limited retries; bounded complete Data staging drains
control ACKs independently. Host remains responsible for ordered complete-input retention, current
target-generation/ownership/typed handling/effects or intentional rejection once and explicit Commit;
typed rejection never refunds admission. Ten ZIP/source/recipe/jobs/JUnit/logs/SDK/all retained-new
proofs and401 canonical hashes(206 inputs)/five source controls independently verified in the
[source-bound receipt](../../Tests/Hardening/rpc-admission-native-acceptance-2026-12-06.json). Network14 Core-only/eight stripping/no-reverse/dependencies/
C ABI/old constructor/old enum values/registry/NRE1-PRSN-NRC1/codegen identities unchanged. No local
configure/compiler/codegen/native execution. Native fixtures Linux; focused Windows/macOS separate.
No global listener/transport policing/auth/implicit IO/clocks/workers/callbacks/effects/ACK. Full global
hosting/function AST/attributes/requestreply/nonLinux/physical/production/full RPC and parent open.

## Authored and compressed root rotation tracks

RootRotationTrack owns2..4096 copied RootRotationKey entries with strictly increasing finite times
from exactly0 to duration1e-6..86400seconds. Finite quaternions with norm>1e-12 are normalized in
double precision, rounded to float, then canonicalized by first nonzero W/Z/Y/X positive with
positive zeros. Adjacent keys interpolate along the shortest arc; exact half-turn ties follow that
canonical key hemisphere. Build and copy assignment stage ownership before publication; invalid
input or allocation failure preserves the previous complete track. Move between distinct objects leaves an unbound source.
Fingerprint hashes version1/duration/count/canonical normalized time-quaternion bytes in little-
endian FNV-1a; source identity only, without new NPS1 serialization/signing/cooking/ABI promises.

BuildFromPoseStorage synchronously samples joint0 at each actual uniform compressed frame endpoint;
one frame produces stationary keys0/duration. It preserves the input NPS1 and owns its extracted
curve across source replacement/destruction. Bind-time decoding/allocation may visit up to1,048,576
samples; do not perform it on a latency-sensitive tick. Invalid source/duration or failure preserves
the previous binding. Animation keeps its existing9sources/Foundation-only dependencies; no module,
SDK, reverse dependency, stable C ABI or NPS1 change. Implementation extends RootTranslationTrack.cpp.

Delta(begin,end,looping) is an allocation-free immutable unit quaternion, expressed for local right
multiplication: next_orientation=current_orientation*delta. With S(t)=inverse(Q0)*Q(t) and
C=S(duration), its unwrapped orientation is Q0*C^cycle*S(phase). Delta removes the initial authored
orientation and composes noncommuting cycles in order: inverse(S(begin))*C^crossed_cycles*S(end).
Times must be finite/nonnegative/monotonic; nonloops end<=duration and loops end<=duration*1,000,000.
Equal admitted times yield identity. Two key searches and at most20 binary-power steps bound work
independently of crossed cycles. Output orientation does not retain spin winding/angular velocity.
Copy/move/invalid/noexcept sampling and canonical signed-zero/large quaternion policies are explicit.

Host serializes mutation/sampling and owns world-axis conversion, root-motion clocks, seeks,
teleports, character current orientation/scale and once-only application. No automatic actor mutation,
visual root-rotation stripping, translation rotation/SE3 composition, collision response, event/
state authority, target-rotation warping, IO/callbacks/jobs or GPU upload is inferred. Applying the
extracted rotation while retaining the same visible root rotation can double-apply it; the host must
explicitly choose its in-place pose/orientation policy. Existing translation-only consumers remain.

[Root rotation validation](../../Tests/Animation/root-rotation-validation.md) passed ✅1400 required executions at `a36b573d` in
[manual Action 47641863751](https://github.com/jimlee1972/Nexora/actions/runs/47641863751):1146regular+254focused, zero selected skips/failures/errors.
Both Linux client link modes passed3new native cases:2048analytic yaw intervals,2048noncommuting
split/ordered-cycle compositions, million-cycle endpoint,2048independent raw signed NPS1 quaternion
interval references/actual compressed joint0/source bytes unchanged/owning copy-move/fingerprint/
single-frame stationary curves. Limits passed4096keys/maximum1,048,576compressed samples/minmax
duration/million cycles/invalid-time-quaternion-norm bounds/noalloc refusal-sampling-fingerprint,
post-rounding canonical hemisphere/signed zeros/huge quaternion normalization, complete Build/
extraction/copy assignment allocation sweeps preserving whole source/duration/fingerprint/delta.
1024compiled-producer scenarios matched independent Python3x3rotation matrices/Rodrigues shortest-
arc interpolation/integer matrix powers/absolute orientation intervals, noncommuting axes/loop seams/
million cycles/equal-negative-reversed-overlimit clocks, unit canonical full quaternion/null refusal,
raw NPS1 magic-version-joint-frame-totalbytes/signed root coefficients and independently authored
canonical normalized float-key FNV identities. Animation9Foundation-only sources/bridge3/eight actual
target/source stripping/no-reverse graphs remain; headless native scope is graph/stripping only.
Ten ZIP metadata/digests/source/recipes/jobs/JUnit/logs/SDK/all retained-new exact proofs/shared
actual compiler identities and404canonical hashes(23inputs)/five source controls independently
verified in the [source-bound receipt](../../Tests/Hardening/root-rotation-native-acceptance-2026-12-06.json). No new SDK/module/dependency/stable C ABI/NPS1.
No local configure/compiler/codegen/native execution. Root-rotation native scope is Linux clients;
Windows/macOS focused regressions are separate. Host owns clock/axes/current orientation/once-only
apply/in-place visible-root policy; no actor/motor/world mutation, translation-SE3/target warp,
collision/events/IO/jobs/GPU implicit. Runtime orientation/visual-root integration/rotation warping/
SE3/GPU/reverse/winding/nonLinux/physical/production/full V2-M8 and parent remain open.

## Frozen root rotation target windows

RootRotationWarp optionally owns a copied RootRotationTrack and a fixed positive-length unwrapped
window[B,E]. Both endpoints must lie in the inherited nonloop/million-cycle clock domain. The host
supplies world_start/world_target orientations for those window endpoints, finite norm>1e-12;
double normalization accepts large finite float coefficients without overflow. Bind validates all
input and samples before source copy, then publishes only no-throw moves/scalars. Invalid input or
allocation failure preserves the entire previous source/window/correction. Copy owns its source;
move between distinct objects leaves the old owner unbound. Serialize mutation/sampling externally.

Let A(t)=source.Delta(0,t), with authored initial orientation removed. Freeze the shortest canonical
left correction L=A(B)*inverse(world_start)*world_target*inverse(A(E)). Sample the orientation path
P(t)=Slerp(identity,L,w(t))*A(t), w=u*u*(3-2*u), u=clamp((t-B)/(E-B),0,1). Delta(begin,end) returns
inverse(P(begin))*P(end) as a local right-multiplied unit quaternion; the window-end orientation is
world_target when world_start truly corresponds to B. A left correction is required: wholly before/
after the window it cancels from local deltas, so these intervals delegate the exact authored delta
without replaying correction. Smoothstep adds zero correction angular velocity at the two edges;
authored key velocity discontinuities, acceleration/jerk and host speed limits are unaffected.

Sampling is immutable/noexcept/allocation-free, with two source samples/at most40 binary-power
steps independent of crossed cycles. Inherited finite nonnegative monotonic time bounds apply;
equal valid times yield identity, unbound/moved-from/invalid intervals yield nullopt. WindowBegin/
WindowEnd return0 when unbound; SourceFingerprint owns no borrowed views and identifies only the
source curve, excluding window/target, so it is not a complete binding identity or authentication.
Targets remain frozen until Bind; rebinding has no automatic continuity or moving-target policy.

The host owns current world orientation/anchor correspondence/clock/seek/teleport/once-only apply,
visual root-rotation stripping, scale/axis conversion and collision policy. No actor/world/motor
mutation, translation SE3 coupling, events/selection, angular speed limit, automatic retargeting,
IO/jobs/callbacks/GPU or target tracking is inferred. The standalone track remains unchanged.
Animation keeps9Foundation-only sources/bridge3/eight target-source stripping/no-reverse graphs;
implementation extends existing RootTranslationTrack.cpp, no SDK/module/C ABI/NPS1 changes.

[Rotation warp validation](../../Tests/Animation/rotation-warp-validation.md) passed ✅1406 required executions at `72651d85` in
[manual Action 47644806452](https://github.com/jimlee1972/Nexora/actions/runs/47644806452):1152regular+254focused, zero selected skips/failures/errors.
Both Linux clients passed3new cases:2048noncommuting interval/split compositions, world deadline
target alignment, exact authored before/after increments/no target replay, vanishing added edge
angular velocity, frozen source after caller replacement/owning copy-move/identity-halfturn/actual
compressed root rotations. Limits passed noalloc source-window-quaternion-clock refusals/metadata-
sampling, complete Bind/copy allocation sweeps preserving whole source-window-correction responses,
huge finite quaternion norms/4096keys/million-cycle window/smallest positive double window.
1024compiled-producer scenarios matched independent Python3x3matrices/Rodrigues/integer powers/
left-correction path inverse-interval oracle, full unit canonical quaternion/null results/world
endpoint target/exact outside quaternion values/binding metadata/independent canonical-key FNV/raw
NPS1 magic-version-joint-frame-length-signed root coefficients, including invalid bindings/zero
targets/equal-negative-reversed-overlimit clocks/singleframe/million-cycle halfturn. Animation9
Foundation-only sources/bridge3/eight actual stripping/no-reverse graphs retained; headless checks
graph/stripping only. Ten ZIP/source/recipes/jobs/JUnit/logs/SDK/all retained-new exact proofs/shared
compiler identities and407canonical hashes(26inputs)/five controls independently verified in the
[source-bound receipt](../../Tests/Hardening/rotation-warp-native-acceptance-2026-12-06.json). No local configure/compiler/codegen/native execution, no new
SDK/module/dependencies/C ABI/NPS1. Native warp scope Linux clients; Windows/macOS focused separate.
Host owns current orientation/anchor correspondence/clock/once-only apply/visible-root stripping/
SE3-collision-speed policy; no actor-world-motor mutation/automatic retarget/events/IO/jobs/GPU.
Runtime orientation/visible-root integration/SE3/dynamic retarget/GPU/nonLinux/physical/production/
full V2-M8 and parent remain open.

## Oriented character runtime with one-time root rotation

OrientedCharacterRuntime optionally composes the existing WarpedCharacterRuntime with an owned
RootRotationWarp and normalized reference local root quaternion. Bind stages copied sources,
skeleton/reference/history reset before publishing; invalid input/allocation failure preserves the
old owner. Accepted tick identity survives Bind and Seek. Curves/poses/skeleton/units/world anchors
must correspond by host assertion. Copy owns all history/curves; clone matching CharacterState and
world orientation separately. Strong copy assignment stages a complete owner. Move between distinct
objects resets source metadata to unbound(Time0/no LastTick). No actor/orientation storage is retained.

Tick takes host-owned CharacterState and finite unit world quaternion(norm within1e-5). It computes
candidate clip time/rotation interval/canonical positive-time orientation and bounded<=512 copied
pose input before the existing Tick's final fallible gate. Original raw root quaternion must be
finite/nonzero before replacing only its local rotation with the bound reference; other TRS/schema/
matrices still validate through the existing pose consumer. Incoming and previous transition targets
use that same stripping policy, so visible-root rotation/history never reapply the authored turn.
Child pose/inertial residuals/scales/palette remain ordinary CPU output. The old primitive/APIs stay.

After the existing motor/pose/actor Tick succeeds, only statically proven no-throw frame moves,
scalar orientation publication and optional return remain. Validation/allocation failure preserves
actor/orientation/pose-motor history/clock/tick; retry may reuse the same tick. This is all-or-nothing
caller-thread publication, not concurrent atomic memory: serialize all owner/actor/orientation access.
No whole owner/4096-key source copy is introduced per Tick. Successful positive ready ticks right-
multiply the root rotation exactly once; output world_rotation matches the host orientation and
root_rotation is consumed metadata, not a second application command. Translation root motion is
also already applied by the existing motor. World axes/yaw of translation are not rotated again.

Bootstrap and post-seek/rebind require a zero-second Tick. Zero-time updates preserve actor and
orientation exactly; missing collision streaming consumes a tick but freezes clip time/visible
pose/orientation, clears velocity and accumulates no catch-up turn. Seek validates both source
clock domains but never teleports or realigns world placement/orientation. Host owns anchor
correspondence after seeking/teleport. RetargetTranslation explicitly changes only the copied
translation window using actual actor position; rotation stays frozen. BeginTransition retains the
existing visible interruption/velocity history policy with a constant local root rotation.

The controller's Y-up capsule is unchanged. Collision limits translation while accepted rotation
continues on its own authored clock; no angular rigid-body collision, SE3 coupling, dynamic rotation
retargeting, gravity/events/state selection, GPU/IO/jobs or World mutation is implicit. The explicit
World SetTransforms reference publishes resolved position/orientation while preserving scale; it is
a separate host transaction, not part of Tick rollback. Existing9Foundation-only Animation sources/
3bridge sources/eight stripping/no-reverse graphs/C ABI/NPS1 remain. Implementation extends
WarpedCharacterRuntime.cpp without a new module/SDK/dependency.

[Oriented character validation](../../Tests/Runtime/oriented-character-validation.md) passed ✅1412 required executions at `ad96a66a` in
[manual Action 47649358340](https://github.com/jimlee1972/Nexora/actions/runs/47649358340):1158regular+254focused, zero selected skips/failures/errors.
Both Linux clients passed3new cases:2048actual compressed pose/translation-rotation warp/motor-floor
ticks, independent raw NPS1 root yaw/translation references, once-applied world orientation and
visible root-in-place matrices, owning palettes/copy-move/streaming hold/no catch-up/zero-time/
transition-interruption/seek-rebind fences, actual wall and explicit World publication preserving
position/quaternion/scale. Limits passed512joints/513refusal, invalid-unit/raw-root/matrix-overflow/
actual motor-overflow rollback, complete Bind/Tick/transition/copy allocation sweeps with whole
actor/orientation/history/clock/fence rollback and same-tick retry matching pristine owner,
normalized root reference/translation-only retarget/lost positive clock increments.
1024compiled-producer scenarios4096observations matched independent Python3x3matrices/Rodrigues/
integer-power root path and raw NPS1 root coefficients/child TRS decoder: consumed interval delta/
world orientation, root-in-place/full child CPU skinning palettes, analytic actual-motor positions/
hold clocks/tick IDs/exact zero-time/deadline targets/full scaled actual World matrices.
Animation9Foundation-only sources/bridge3/eight actual stripping/no-reverse graphs retained;
headless graph/stripping only. Ten ZIP/source/recipes/jobs/JUnit/logs/SDK/all retained-new exact
proofs/shared compiler identities and412canonical hashes(37inputs)/five source controls verified
in the [source-bound receipt](../../Tests/Hardening/oriented-character-native-acceptance-2026-12-06.json). No local configure/compiler/codegen/native execution;
no new SDK/module/dependency/stable C ABI/NPS1. Native oriented-character scope Linux clients;
Windows/macOS focused regressions are separate. Host serializes state, owns matching actor/
orientation copies, anchor/seek placement and explicit World publication as a separate transaction.
Y-up capsule unchanged; collision-limited translation and accepted rotation remain independent.
Rotation retarget/SE3/angular physics/production graph-cook/GPU/nonLinux/physical/production/full
V2-M8 and parent remain open.


## Explicit active rotation target rebasing

RootRotationWarp::Retarget(seconds, actual_world_orientation, world_target) explicitly rebases
the remaining window, retaining the owned source and original deadline. Require a bound track,
finite clock at/after the latest window start and before its deadline, and finite quaternions of
norm>1e-12; normalize safely in double. Let A(t)=source.Delta(0,t). Recompute the shortest canonical
LEFT correction L=A(seconds)*inverse(actual_world_orientation)*world_target*inverse(A(deadline)).
The new smoothstep correction starts at identity, so there is no immediate turn; future local
right-multiplied deltas reach the copied target at the original deadline when host anchor/axis/
units assertions hold. Repeated same-clock calls replace the target; no queued corrections accrue.

All validation and math precede scalar publication. Retarget is noexcept/allocation-free and never
copies the owned source keys; refusal preserves the whole binding. WindowBegin and MinimumTime
become seconds; WindowEnd and source-only fingerprint remain unchanged. Earlier Delta intervals,
including equal retired times, are refused. Bind resets MinimumTime to0 and restores the original
source domain; copies own the rebased binding and moved-from instances remain unbound. C++ consumers
must rebuild for the extended class layout; the stable C ABI/NPS1/module graph remain unchanged.

OrientedCharacterRuntime::RetargetRotation(actual_unit_world_orientation, target) applies this
policy at its current accepted Time. Current orientation must be finite/unit within1e-5; target
uses the primitive normalization contract. No actor/orientation, translation warp, tick, clock,
motor/visible pose/inertial history or World state is mutated. Retarget may replace the latest
target while StreamingPending at frozen Time; holds/zero-time updates preserve exact orientation
and resume without catch-up. Earlier Seek fails before altering history; Bind restores the source
clock domain while retaining the accepted tick fence and zero-time bootstrap requirement.

This provides C0 orientation continuity. Added angular correction starts from zero velocity after
each successful rebase; prior correction angular velocity is not preserved. Hosts own angular
velocity/acceleration/speed policy, target cadence/current-orientation correspondence/teleports and
external serialization. Translation and rotation Retarget calls are separate transactions. The
Y-up collision capsule remains unchanged, collision-limited translation is independent, and World
publication remains an explicit separate host transaction. No angular collision/SE3, automatic
tracking, graph/event/cook, GPU, IO/jobs, non-Linux/physical/production/full V2-M8 acceptance implied.

[Rotation retarget validation](../../Tests/Runtime/rotation-retarget-validation.md) passed ✅1418 required executions at `08a39758` in
[manual Action 47652071617](https://github.com/jimlee1972/Nexora/actions/runs/47652071617):1164regular+254focused, zero selected skips/failures/errors.
Both Linux clients passed3new cases:2048actual compressed pose/warp/motor-floor/World replays,
noncommuting sources/no immediate turn/original deadline/retired clocks/exact authored post-window
increments/source identity/owning copy-move/held clock/same-clock latest target/zero-time/no catch-up/
root-in-place palettes/scale preservation. Limits passed invalid-unbound-expired-retrograde clocks/
quaternions preserving the whole binding, noalloc primitive and unit-current wrapper/4096keys/
millioncycles/huge finite norms/smallest positive remaining window, complete retargeted Tick
allocation sweeps preserving actor/orientation/pose history/clock/tick/rebased binding and same-tick
retry, retired Seek/rebind tick fence/zero bootstrap.1024compiled producer scenarios7168observations
matched independent3x3matrices/Rodrigues/integer powers/rebased LEFT path/raw NPS1 root coefficients/
child quantized TRS: consumed local deltas/world orientation/latest target/deadline/authored post
increments/hold clocks/tick IDs/exact zero-time/actual motor positions/root-in-place/full child CPU
palettes/full actual scaled World matrices. Existing Animation9Foundation-only sources/bridge3/
eight stripping graphs/old proofs remain; headless graph only. Ten ZIP/source/recipes/jobs/JUnit/
logs/SDK/all retained-new exact proofs/shared compiler identities and414canonical hashes(39inputs)/
five source controls verified in [source-bound receipt](../../Tests/Hardening/rotation-retarget-native-acceptance-2026-12-06.json). No local configure/compiler/
codegen/native execution; no SDK/module/dependency/stable C ABI/NPS1 change. C++ consumers rebuild
the extended warp layout. Native retarget scope Linux clients; Windows/macOS focused separate.
C0 orientation continuity only: added angular correction restarts at zero velocity, prior correction
velocity is not preserved. Host owns actual-orientation correspondence/anchors/cadence/speed and
external serialization; translation/rotation retarget and World publication are separate transactions.
Y-up capsule unchanged. Angular velocity continuity/SE3/angular physics/production graph-cook/GPU/
nonLinux/physical/production/full V2-M8 and parent remain open.


## Correction angular velocity across rotation retargets

RootRotationWarp::RetargetContinuous explicitly preserves the correction BODY angular velocity at
the accepted clip clock, retaining the source and original deadline. RootRotationWarp::Retarget
continues providing its existing C0 reset policy; Bind and C0 Retarget discard any inherited tangent.
Zero-tangent samples retain the existing frozen path. Source-only fingerprint/retired MinimumTime/
clock bounds/owning copies/moved-from refusal remain; C++ consumers rebuild the extended layout.

For normalized remaining time u, the correction log is
r(u)=axis*angle*u*u*(3-2*u)+tangent*u*(1-u)*(1-u). The endpoint log stays shortest/canonical, while
the Hermite trajectory may overshoot it. The old correction body derivative is Jr(r)*dr/du, where theta=length(r) and
Jr(r)*v=v-a*(r cross v)+b*r cross(r cross v), a=(1-cos(theta))/theta^2,
b=(theta-sin(theta))/theta^3. Stable small-angle series avoid cancellation. New tangent equals the
remaining/old duration ratio times that derivative: form the ratio first instead of manufacturing
an overflowing absolute velocity for tiny windows. The old and new correction body velocities
agree at the rebase; its deadline derivative is zero. Repeated noncommuting target changes require
the right Jacobian, rather than preserving a log-coordinate derivative.

RetargetContinuous is noexcept/allocation-free, with bounded source sampling and constant scalar
math, no owning source copy. Validate bound clock at/after latest window begin/before original
deadline and finite endpoint quaternions norm>1e-12; normalize in double. Prepare endpoint/tangent
math before scalar publication. Invalid requests retain the entire old binding, including its
interior samples/tangent/minimum clock. Copies own the tangent; Bind restores the original domain.
Authored intervals after the deadline remain exact and never replay the target correction.

OrientedCharacterRuntime::RetargetRotationContinuous applies this policy at its accepted Time,
requiring unit current orientation(norm within1e-5). It changes no actor/orientation, translation,
tick, clock, pose/motor/inertial history or World. Streaming holds freeze placement/clip time and
accept the latest target; the clip-clock derivative is retained, no wall-clock catch-up accrues.
Zero-time updates preserve exact orientation and seek/rebind tick/bootstrap fences remain.

Continuity concerns the requested correction in clip time. Full requested rotation is continuous
in velocity when the authored source and host anchor are themselves continuous at that clock;
source-key velocity jumps, pause/resume/teleport and collision policy remain host-owned. No speed,
acceleration/jerk limit or winding guarantee is added. The Y-up capsule is unchanged; translation
retarget and explicit World publication remain separate transactions. No automatic target tracker,
graph/event/cook/GPU/IO/jobs or physical/production/full V2-M8 acceptance is inferred.

[Continuous rotation validation](../../Tests/Runtime/continuous-rotation-validation.md) passed ✅1424 required executions at `0f286770` in
[manual Action 47655681968](https://github.com/jimlee1972/Nexora/actions/runs/47655681968):1170regular+254focused, zero selected skips/failures/errors.
Both Linux clients passed3new cases: independent one-sided endpoint angular-rate extrapolation/
repeated noncommuting axes/right-Jacobian cases/C0 negative control/tiny-angle and halfturn rates;
2048actual compressed pose/warps/motor-floor/World replays, original deadline/retired clocks/source
identity/owning clones/hold/latest sameclock/zero-time/no catch-up/root-in-place palettes/scales.
Limits passed noalloc/noexcept4096keys/millioncycles/huge quaternion norms/smallest window/nonzero
inherited correction rate in subnormal duration using ratio-first preparation,4096same-clock
updates/old C0-Bind resets/invalid clock-unit-quaternion midpoint and endpoint binding rollback/
complete retargeted Tick allocation sweeps/whole actor-orientation-history-clock-tick-tangent retry/
seek-rebind-bootstrap fences.1024compiled producer scenarios7168observations matched independent
3x3Rodrigues/fourth-order numerical matrix BODY derivatives/raw NPS1 root coefficients and child
TRS: inherited tangents/full interval-world paths/deadline/authored post increments/hold clocks/
tick IDs/exact zero-time/motor positions/root-in-place/full child CPU palettes/full scaled actual
World matrices. The reference imports no production Jacobian or quaternion products.
All old proofs/Animation9Foundation-only sources/bridge3/eight stripping graphs retained; headless
graph only. Ten ZIP/source/recipes/jobs/JUnit/logs/SDK/new-retained exact proofs/shared compiler
identities/416canonical41domain hashes/five source controls verified in [receipt](../../Tests/Hardening/continuous-rotation-native-acceptance-2026-12-06.json).
No local configure/compiler/codegen/native execution or new SDK/module/dependency/stable C ABI/
NPS1. C++ consumers rebuild the extended layout. Native continuous-rotation scope Linux clients;
Windows/macOS focused separate. Correction body angular velocity is continuous in clip time; full
requested root rate requires authored-smooth source and continuous host anchors. Source key jumps,
pause/resume/teleports/overshoot/speed-acceleration-jerk/winding/SE3/angular physics/graph-cook/GPU/
nonLinux/physical/production/full V2-M8 and parent remain open. Host state, Y-up capsule, separate
translation retarget and explicit World publication retain their existing contracts.


## Transactional translation and rotation target updates

OrientedCharacterRuntime::RetargetTransform(actual_state, actual_world_orientation, world_position,
world_rotation) replaces both remaining targets in one caller-thread transaction. It preserves
requested translation correction velocity and rotation correction BODY angular velocity through
the existing Hermite and continuous Lie-Hermite policies. Each warp keeps its original deadline;
a shared interaction deadline/curve-pose-axis-unit/actual-state correspondence is a host binding
assertion. The new API adds no implicit SE3 coupling or second rotation of world translation.

Preflight finite actual/target positions, unit current orientation(norm within1e-5), finite target
quaternion norm>1e-12 and the active rotation clock/minimum/deadline before allocation. Copy only
the bounded owned rotation warp, prepare its continuous rebase, then call the existing strong
translation Retarget as the LAST fallible gate. After position publication, a statically no-throw
rotation move finishes the pair. Do not clone the whole pose/motor owner or add a per-Tick source
copy. This is serialized caller-thread all-or-nothing publication, not concurrent atomic memory.

RetargetTransform may allocate bounded rotation and translation source copies; it is not noexcept.
Allocation exceptions propagate before publication. Later translation-domain/finite-float endpoint
refusals may follow allocation. Every refusal/exception retains both bindings, tangents, minimum
clocks, accepted tick and pose/motor/inertial history. Retry may use the same clock/tick. Early
scalar/rotation-clock refusals do not allocate. Actual CharacterState/current orientation are
borrowed only for the call and never mutated or stored. World publication remains a separate host
transaction. Existing individual component APIs and class layouts remain unchanged.

StreamingPending freezes pose/time/placement, clears velocity and permits replacing the latest
target pair at that frozen clip clock; no wall-time catch-up or queued correction accrues. Zero
time preserves exact placement/orientation. Successful rebase retires earlier Seek clocks; Bind
restores its supplied domains while retaining accepted tick identity/zero-time bootstrap policy.
Collision still resolves translation and can prevent reaching its target; accepted rotation keeps
its own clock. Neither deadline extends, and no collision error is replayed or teleported away.
The Y-up capsule, source-key jumps, requested-vs-actual velocity policy, overshoot/speed/acceleration/
jerk/winding and external synchronization remain host-owned. No angular physics/SE3, automatic
tracking/graph/event/cook/GPU/IO/jobs or full V2-M8 acceptance is implied.

[Transform retarget validation](../../Tests/Runtime/transform-retarget-validation.md) passed ✅1430 required executions at `af189155` in
[manual Action 47659387307](https://github.com/jimlee1972/Nexora/actions/runs/47659387307):1176regular+254focused, zero selected skips/failures/errors.
Both Linux clients passed3new cases:2048actual compressed character/motor/World replays;
whole-pair publication/no immediate movement/original deadlines/hold/latest-pair/zero-time/
no catch-up/retired seeks/owning clones/root-in-place/full palettes/scales/exact authored post.
Real wall preserves collision authority independently of orientation. Limits passed early
finite-unit-rotation-clock guards, late position overflow/expiry after rotation preparation,
independent component deadlines, complete two-source allocation sweeps/whole old binding and
tangent rollback/same-clock retry, full Tick allocation retry/history-clock-tick/bootstrap fences.
1024compiled producer scenarios7168observations matched independent double-vector Hermite and
fourth-order matrix BODY-derivative Lie-Hermite references/raw NPS1/full CPU palettes/consumed
motion/full scaled actual World matrices. All old proofs/Animation9Foundation-only sources/
bridge3/eight stripping graphs retained; headless graph only. Ten ZIP/source/recipes/jobs/JUnit/
logs/SDK/new-retained exact proofs/shared compiler identities/418canonical43domain hashes/five
source controls verified in [receipt](../../Tests/Hardening/transform-retarget-native-acceptance-2026-12-06.json). No local configure/compiler/codegen/native
execution or SDK/module/dependency/stable C ABI/NPS1/layout change. The setter may allocate
bounded source copies: rotation is staged, existing strong translation retarget is the last
fallible gate, then rotation publishes by no-throw move. Caller-thread transaction requires
external serialization; it is not concurrent atomic memory. Each component retains its own
deadline and requested correction velocity; a common deadline is a host binding assertion.
Actual state/orientation remain host-owned, World publication separate. SE3/angular physics/
graph-cook/GPU/nonLinux/physical/production/full V2-M8 and parent remain open.


## Authored clip rotation authority

AuthoredCharacterClip optionally selects AuthoredRootRotationSource::None (default, no track),
SeparateTrack (required exact-duration RootRotationTrack), or CompressedPoseRotation (no input
track, derive joint-zero keys during Bind). Invalid enum/source combinations, mismatched duration
or more than4096 compressed frames refuse the whole binding. Separate tracks retain the existing
2..4096-key bound. Catalog rotation sources are owned and immutable/shared by Clone; original
clips may be destroyed. Existing aggregate sample/event limits remain. Source/pose/rig/units and
trajectory correspondence remain host authoring assertions, not an inferred asset-cook format.

Explicit TickOriented borrows the actual host unit world quaternion (norm within1e-5), consumes
the selected incoming interval's local-right RootRotationTrack delta once and returns root_rotation
as already-consumed diagnostic. Switch/restart/marker entry uses the incoming accepted start;
outgoing rotations do not crossfade into gameplay authority. Loops compose complete source cycles,
nonloops clamp and apply their endpoint once. Visual root rotation is validated then locked to
identity before pose sampling/history/inertial transition targets, including previous target
samples and additive output. Child TRS and full CPU palettes retain existing visual correction.

Translation still uses the explicit caller-supplied Y-up yaw and actual StandardCharacterMotor/
controller with external velocity. The world quaternion never implicitly changes translation yaw
or rotates the translation twice. Collision can limit position while orientation progresses; no
SE3/angular physics or automatic tracking is inferred. The host publishes actual World position/
orientation separately and preserves its scale. Actor and orientation are borrowed only for Tick;
there is no stored reference, callback, job, I/O, wait, GPU or reverse module dependency.

Legacy Tick keeps its public signature and default no-rotation behavior. It refuses a selected
rotation-enabled clip so rotation authority cannot silently disappear. A ready zero-time bootstrap
fixes legacy/oriented playback style until Seek/Reset/Bind; mixing entries refuses without consuming
the tick. These operations retain accepted tick identity and require a fresh ready zero sample.
Oriented playback with None produces no gameplay rotation but still strips visual root rotation.
Zero-time and held updates preserve host quaternion bits and return identity rotation. Holds keep
old selection/pose/clock, empty root/events and clear motor velocity; requested switches are only
validated, never queued. Resume consumes its new interval with no wall-time catch-up.

Tick stages mutable owner, actor, orientation, events, palettes/layers and retained visible output
before publication. Invalid source/clock/quota/TRS/palette/motor math or allocation exceptions keep
the complete prior owner, correction/history, actor/quaternion and tick. Same-tick retry is valid.
The existing synchronous path may allocate; no realtime/noalloc claim. Caller serialization remains
required. New C++ clip/frame fields require consumers to rebuild; stable C ABI/NPS1/module graph,
Foundation-only Animation math, bridge3 sources/eight stripping graphs remain unchanged.

[Authored rotation validation](../../Tests/Runtime/authored-rotation-validation.md) passed ✅1436 required executions at `9e526538` in
[manual Action 47662719009](https://github.com/jimlee1972/Nexora/actions/runs/47662719009):1182regular+254focused, zero selected skips/failures/errors.
Both Linux clients passed3new cases:2048actual compressed/separate source character/motor/World
replays covering selected incoming interval/loop composition/nonloop endpoint once/interruption/
clones/hold/zero/no catch-up/root stripping/marker entry/additive/collision/scales/seek fences.
Limits passed source admission/4096frame boundary/unit preflight/style epoch/bootstrap, complete
Bind and transition Tick allocation sweeps/whole-state history-event-orientation rollback/same-tick
retry, event quota/motor overflow/reset-rebind fences/moves.1024compiled producer scenarios9216
observations matched independent matrix interpolation/integer powers with nonidentity clip origin,
raw NPS1 root-child TRS/separate noncommuting source/selected switch-restart-loop-clamp/event interval
enumeration/explicit yaw translation/actual motor/full CPU palettes/full scaled actual World.
No production quaternion products imported. All old proofs/Animation9Foundation-only sources/
bridge3/eight stripping graphs retained; headless graph only. Ten ZIP/source/recipes/jobs/JUnit/
logs/SDK/new-retained exact proofs/shared compiler identities/420canonical45domain hashes/five
source controls verified in [receipt](../../Tests/Hardening/authored-rotation-native-acceptance-2026-12-06.json). No local configure/compiler/codegen/native
execution. Catalog sources are immutable/shared; Tick stages mutable owner/actor/quaternion/events/
palettes/layers before no-throw publication and may allocate. Actual world orientation is host-owned,
translation yaw remains explicit and independent, World publication separate. C++ clip/frame
consumers rebuild; stable C ABI/NPS1/Animation math/module graph unchanged. NonLinux oriented/
physical/production/automatic graph-cook/GPU/full V2-M8 and parent remain open.


## Oriented typed character state playback

AuthoredCharacterStateMachine::TickOriented explicitly borrows the actual host unit world quaternion
and routes the existing typed state decisions through AuthoredCharacterPlayer::TickOriented. Its
finite norm must be within1e-5 of one; invalid orientation refuses before allocation or edge
evaluation. State/transition/residency, cycle count, typed inputs/participating Trigger latches,
player history, actor and orientation publish only after the complete playback frame succeeds.
The player receives staged actor/quaternion values, never the host orientation directly. Invalid
clock/style/source/TRS/quota/motor work or allocation exception preserves the entire previous
graph/playback/actor/orientation/tick, and a valid retry may use that same unconsumed tick.

The deterministic typed priority/ID rules, exact Int64 comparisons, one transition per ready tick,
minimum residency/prior completion/normalized exit-cycle checks and marker entry semantics stay
unchanged. Only Trigger conditions on the successfully chosen edge consume; an eligible losing
AnyState edge leaves its latch pending. Ready zero-time transitions may commit state/triggers but
preserve host quaternion bits and consume identity root rotation. Bootstrap evaluates no edges.
Holds consume their tick, freeze state/residency/cycles/clip/pose/orientation, retain all latches,
clear motor velocity and return empty root/events; no queued transition or wall-time catch-up.

Selected incoming clips retain the player's owned None/separate/compressed rotation sources,
local-right interval authority/root stripping, loop/nonloop endpoint policy, marker synchronization,
additive clocks and visual interruption history. Gameplay rotation does not blend outgoing clips.
Translation still uses explicit caller-supplied yaw/external velocity and the actual Y-up character
motor/controller. Collision can block translation while rotation advances. No implicit quaternion-
to-yaw/SE3/angular-physics or second root application is introduced; returned playback root values
are already-consumed diagnostics. World transform publication and preserved scale remain explicit
host work, separate from the graph transaction.

Legacy Tick keeps its signature and default behavior. Player style remains fixed after readyzero
bootstrap; mixing legacy/oriented entries refuses without graph/trigger/actor mutation. The state
machine exposes style reset through Reset or newer-generation Bind, retaining accepted tick fences
and requiring a new readyzero sample. Reset restores authored defaults/initial state and clears
triggers/history. Clone owns independent mutable graph/player/latch/history snapshots while sharing
only immutable tables/catalogs; orientation is host-owned, not stored or borrowed beyond the call.

Bind/Clone/Tick remain allocating synchronous caller-thread work with external serialization, no
jobs/callbacks/I/O/waits/GPU. No new source format/module/dependency/feature option/public data layout/
stable C ABI change. Animation math, existing player implementation, bridge3 source composition and
eight stripping graphs stay unchanged; this adds no general graph compiler/serialization/cook.

[Oriented state validation](../../Tests/Runtime/state-rotation-validation.md) passed ✅1442 required executions at `7ac65e5b` in
[manual Action 47665898177](https://github.com/jimlee1972/Nexora/actions/runs/47665898177):1188regular+254focused, zero selected skips/failures/errors.
Both Linux clients passed3new cases:2048typed graph versus explicit-player compressed/separate
source replays with actual motor/World; exact Int64/priority/minimum residency/normalized exit/
marker entry/participating and losing triggers/AnyState reentry/completion/zero/hold/no catch-up/
interruption/clones/additive/root stripping/scales/reset fences. Real wall preserves translation
collision authority independently of orientation. Limits passed unit/unbound noalloc guards,
complete graph/player marker-transition allocation sweeps/typed-input-latch-history-quaternion-
actor-state-clock-tick rollback/same-tick retry, late quota/motor refusal/style/reset-rebind fences/
moves.1024compiled scenarios10240observations matched independent scalar graph predicates/priority/
residency/normalized exits/marker entry/trigger latches/completion and raw NPS1/matrix interpolation/
integer-cycle powers/separate noncommuting rotation/event enumeration/explicit-yaw actual motor/
full CPU palettes/full actual scaled World references. Process uses zero visual blends; native
explicit-player controls cover active interruptions/additive history. No production quaternion
products imported. All old proofs/Animation9Foundation-only sources/bridge3/eight stripping graphs
retained; headless graph only. Ten ZIP/source/recipes/jobs/JUnit/logs/SDK/new-retained exact proofs/
shared compiler identities/422canonical47domain hashes/five source controls verified in
[receipt](../../Tests/Hardening/state-rotation-native-acceptance-2026-12-06.json). No local configure/compiler/codegen/native execution. Unit orientation
preflights before allocation; staged graph/player actor/quaternion publishes only with full success.
Caller serialization/allocating history copies remain; World publication separate, translation yaw
explicit. Legacy signature/public data layouts/typed decision-cycle-trigger logic/Animation math/
Runtime/existing player implementation/module graph/C ABI unchanged. NonLinux oriented-state/
physical/production/general graph-cook/GPU/full V2-M8 and parent remain open.


## Transactional character root World publication

AuthoredCharacterStateMachine::TickWorld explicitly composes oriented graph/player/actual motor
work with one World root Entity transform write. World/root ID/actual actor and unit world quaternion
are borrowed only for this call; no mapping or World vector pointer is retained. Destination must
exist, have parent0 and satisfy current World TRS validation. Invalid/unbound/zero-missing ID/parented
destination/corrupt TRS/unit quaternion refuses before allocation. Parented local-to-world or shear
decomposition is outside this entry; the host owns World/entity/actor association and serialization
with lifecycle/hierarchy mutation.

The destination transform is copied on the stack before staging. Its exact per-axis scale is
preserved, including negative/nonuniform values. Supplied actual actor position and world orientation
are authoritative for publication; prior destination position/orientation need not match them.
An accepted zero/held sample can therefore synchronize stale visual placement without moving the
actor or advancing the clip. World normalizes its double quaternion representation by its existing
policy; zero/hold host quaternion bits remain exact. Scale never implicitly rescales capsule shape,
root displacement or external velocity. Only the root transform changes; child local TRS/components,
hierarchy and siblings stay untouched, while descendant world matrices inherit exact affine motion.

TickWorld reuses the existing one graph/player mutable staging path, without another graph Clone
or any World copy. Owning pose/events/layers/output and next graph residency/cycles/trigger states
prepare first. Existing strong World::SetTransforms is the LAST fallible gate; after it succeeds,
only statically no-throw graph/actor/orientation publication and owning frame return remain. World
false/exception retains the whole previous graph, typed inputs/latches, history/clock/tick, actor,
orientation and World. Same-tick retry is valid. Scene Unloading can refuse at that final gate even
after complete playback preparation. Such refusal does not consume a hold tick, clear host velocity,
spend triggers or advance graph state; external lifecycle changes already requested by the host are
not undone. Unloaded/missing destinations refuse at preflight.

Actual collision-resolved position, including accepted external velocity, is published. Requested
root motion/error is never teleported, replayed or applied again. Translation yaw remains explicit,
orientation local-right root authority/stripping stays with the existing player. Returned root/event
packets are owning outputs of already-applied motion; event callbacks remain host-dispatched only
after accepting the returned frame. This adds no SE3/angular physics, automatic yaw/scale conversion,
callbacks/jobs/I/O/GPU, general graph compiler/cook or new source/scene wire format.

Legacy Tick/TickOriented retain their signatures and separate-publication contracts. TickWorld and
TickOriented share the existing oriented playback style; legacy/oriented style changes still need
Reset/newer Bind and a fresh readyzero bootstrap, retaining accepted tick fences. Clone shares only
immutable tables/catalogs and owns independent mutable graph/player/history; it can publish to an
independent host-supplied World. Caller serialization is required across graph/actor/quaternion and
World; this is not concurrent atomic memory. The allocating O(graph+joints+scene entities) reference
does not claim noalloc/realtime execution. Runtime/World writer/player/Animation math/public data
layouts/stable C ABI/modules/bridge3 sources/eight stripping graphs are unchanged.

[Character World validation](../../Tests/Runtime/state-world-validation.md) passed ✅1448 required executions at `9a646464` in
[manual Action 47670622378](https://github.com/jimlee1972/Nexora/actions/runs/47670622378):1194regular+254focused, zero selected skips/failures/errors.
Both Linux clients passed3new cases:2048graph versus explicit-publication actual motor/Play World
replays; root/child exact affine/sibling metadata/full scene snapshots/mirrored nonuniform scale/
stale initial visual placement/marker-layer-clone-hold-zero/interruption/AnyState/reset fences.
Real wall/external velocity publish actual resolved actor position without scaling or replaying
requested motion. Limits passed unit/ID/parent/TRS/unbound/unloaded noalloc guards, exhaustive
transition allocation sweeps/whole Scene-graph-latch-actor-quaternion-history-clock-tick rollback/
same-tick retry. Counted control TickOriented allocations witness at least3failures at the final
World gate after full graph preparation. Late Unloading retains old publication; an explicit live
destination retries that same tick. Quota/motor/style/reset-rebind/shared-oriented-style guards pass.
1024compiled scenarios10240observations match independent scalar graph/trigger/residency/raw NPS1/
matrix interpolation-cycle/event/explicit-yaw actual motor/full CPU palettes/full root World/child
local TRS/exact descendant affine including mirrored nonuniform shear/sibling TRS-components/active
lifecycle references. Producer uses TickWorld only, no separate publisher. Process zero visual
blends; native controls cover active interruption/additive history. No production quaternion
products imported. All old proofs/Animation9Foundation-only sources/bridge3/eight stripping graphs
retained; headless graph only. Ten ZIP/source/recipes/jobs/JUnit/logs/SDK/new-retained exact proofs/
shared compiler identities/424canonical49domain hashes/five source controls verified in
[receipt](../../Tests/Hardening/state-world-native-acceptance-2026-12-06.json). No local configure/compiler/codegen/native execution. Existing one graph/
player staging and strong World writer suffice; no extra graph Clone/World copy/stored World borrow.
Root-only caller-thread transaction needs external serialization and host identity association;
World normalizes quaternion representation while zero/hold host bits and exact scene scale survive.
Legacy signatures/public layouts/typed core/Runtime writer/player/Animation math/module graph/C ABI
unchanged. Nonroot/nonLinux adapter/physical/production/general graph-cook/GPU/full V2-M8 and parent
remain open.


## Hosted CPU animation Runtime acceptance

The existing manually initiated [focused Action](../../.github/workflows/gpu-skinning.yml)
now explicitly enables Gameplay Simulation and AnimationIntegration in its Linux/Windows/macOS
Modular/Monolithic profiles. Nine existing native producers run18model/process cases for root
rotation, rotation warp, oriented character ownership, C0/C1 rotation retarget, paired transform
retarget, authored/state oriented playback and transactional root World publication. Each process
uses independent scalar graph/raw NPS1/matrix/motor/palette/World references. Model controls cover
active interruption/additive history, streaming holds, zero transitions, actual collision and
publication ownership; process scenarios retain their documented visual-blend limits.

[CPU platform validation](../../Tests/Runtime/cpu-platform-validation.md) passed ✅1556 required
executions at `e309b5ed` in [manual Action 47676011714](https://github.com/jimlee1972/Nexora/actions/runs/47676011714):1194regular+362focused,
zero selected skips/failures/errors. All six Linux/Windows/macOS Modular/Monolithic focused profiles
passed18new CPU model/independent-process cases(108additionalexecutions), alongside every earlier
native software GPU/offline Apple Metal gate. Regular Linux limit/allocation sweeps/whole graph-
Scene rollback/same-tick retry and eight stripping graphs remain accepted. Exact18CPU proof maps,
71domain/432canonical source hashes, native registry, actual C++ compiler metadata/probe/driver
identity, nine producer identities and all ten ZIP/source/recipes/jobs/JUnit/logs/SDK/new-retained
proofs/shared compiler evidence independently verified in [receipt](../../Tests/Hardening/cpu-platform-native-acceptance-2026-12-06.json). Compiler/producer
hashes are measured runner identities, not a fully pinned or independently rebuilt toolchain.
Three diagnostic runs47673899966/47674789640/47675445744 are retained; final corrected-head
acceptance passed. Portability
prepares owning optional results before final actor/World gates, then only statically nothrow
optional moves/frame assignment; no extra graph Clone/World copy or changed public layouts/APIs.
Four unchanged state-machine constexpr limits use individual MSVC-safe declarations.
Exact existing PR988 GameplayAudio declaration split is attributed; its original claim stays open.
Two unchanged asset-key hash bodies move to always-built Runtime source, allowing the actual
Windows DLL to link with Asset Pipeline OFF; no optional asset implementation/resource I/O enabled.
No local configure/compiler/codegen/native execution. NonLinux allocation-fault interception,
physical performance, production graph/cook/catalogs, nonroot World publication, GPU authority/
full V2-M8 and broad parent remain open.


## Monolithic CPU allocation fault acceptance

The [manual CPU fault reference](../../.github/workflows/cpu-animation-faults.yml) statically links
the existing nine producers with Animation/AnimationIntegration/Runtime on Linux, Windows and
macOS. Its9existing limit cases require actual bad_alloc handling and full actor/orientation/
graph/trigger/history/World rollback plus same-tick retry. StateWorld independently counts positive
control TickOriented allocations and requires at least3final World-stage allocation failures after
full graph preparation; global-new injection must actually reach the statically linked engines.
Root ownership, size/quota/clock/unit/style/seek-rebind/late lifecycle refusals remain unchanged.

[Monolithic fault validation](../../Tests/Runtime/cpu-fault-validation.md) passed ✅1583 required
executions at `810bde0f` in [manual Action 47678759290](https://github.com/jimlee1972/Nexora/actions/runs/47678759290):1194regular+362focused+27faults,
zero selected skips/failures/errors. Three Linux/Windows/macOS Monolithic CPU profiles passed all9
existing allocation/limit suites each, preserving actor/q/graph/triggers/history/whole Scene/tick
on refusal or bad_alloc and retrying the same tick. StateWorld counts positive control allocations
and requires at least3late final-World allocation failures after full graph preparation. Root
source/bind/copy/extraction, oriented owner/motor/matrix, C0-C1 and paired transform retarget,
authored catalogs/style/quota/seek, typed graph marker/latches and late Unloading remain covered.
All previous ten jobs1556cases/stripping/CPU models-processes/actual software GPU/offline Apple
Metal/SDK/compiler/proof gates retained. Thirteen ZIP/source/recipes/jobs/JUnit/logs/new-retained
exact proofs/435canonical75domain hashes/five source controls independently verified in
[receipt](../../Tests/Hardening/cpu-fault-native-acceptance-2026-12-06.json). Actual Monolithic/cache/host/asset stripping, nine producer identities,
real C++ compiler probe/raw metadata/driver identity and no-skip registries match. Measured tool
identities are not a fully pinned or independently rebuilt toolchain. No Engine/native fixture/
API/layout/math/module/dependency/warning/oracle changes, no local configure/compiler/native
execution. Scope is ordinary C++ global-new paths in these Monolithic profiles. NonLinux Modular
DLL/dylib interception, arbitrary malloc/aligned/system allocations, physical/production/general
animation graph-cook-GPU/full V2-M8 and broad parent remain open.


## Opt-in selected Motion Matching root rotation

The [selected-rotation contract and validation](../../Tests/MotionMatching/matched-rotation-validation.md)
adds default-false `MotionMatchingConfig::extract_root_rotation`. Bind copies compressed root rotations
into immutable bounded RootRotationTracks; `UpdateOriented` returns only the selected incoming local-right
interval and strips visual root rotation before transition/history/palette evaluation. The character
`TickOriented` applies it once to a finite unit host quaternion, with explicit yaw and actual collision
retaining independent translation authority. Zero, streaming hold and repeated clamped endpoints preserve
host quaternion bits. All fallible owning output preparation precedes actor/q/playback/motor/tick publication;
query/quota/math/allocation refusal supports same-tick retry. Reset/Bind keep tick fences and zero bootstrap.
Legacy signatures/default config retain visual-root behavior and reject mixed styles. The observed consumer
rejects this config until an explicit oriented observation contract exists. Query feature semantics remain
caller-authored; no automatic heading conversion is inferred.

Public C++ config/frame and nested frame/owner sizes change; rebuild C++ consumers together. Stable C ABI,
NPS1/NXMF1 formats/source stamps, Animation/math, module edges and root CMake remain unchanged. Existing
source stamps include compressed root quaternion bytes. The new mode inherits RootRotationTrack limits;
all inputs are owned, clones share only immutable bound data, and all calls remain synchronous, externally
serialized caller-thread work. No jobs, I/O, callbacks or GPU authority is added.

Native cloud validation passed ✅ at `0cb5e90c` in [manual Action 47683816580](https://github.com/jimlee1972/Nexora/actions/runs/47683816580): 1,604 required executions (1,200 regular + 374 focused + 30 Monolithic faults), 13 successful selected jobs, zero selected skips/failures/errors. Thirteen source-bound ZIPs, all new/retained exact proof maps, recipes, JUnit/registries/logs, SDK/compiler identities and 437 canonical hashes (91 selected-rotation inputs) were independently verified. See the [source-bound receipt](../../Tests/Hardening/matched-rotation-native-acceptance-2026-12-06.json). Physical/Metal device/quality/performance,
observed oriented feedback, transactional MotionMatching World publication and full Motion Matching/M8
remain open; explicit host World publication in the process fixture is only a consumer witness.


## Transactional Motion Matching World publication

The [MotionMatching World integration](../../Tests/MotionMatching/matched-world-validation.md)
adds `MotionMatchingCharacterRuntime::TickWorld` to the existing optional Runtime bridge. It uses
oriented playback and an explicitly supplied World/root entity, actor, unit host quaternion and query.
The destination must exist, be parentless and have valid TRS. Preflight copies its transform without
retaining any entity/vector borrow. Actor position after actual collision and the accepted host
orientation replace only root position/rotation; destination scale, hierarchy, child local TRS,
sibling components and scene lifecycle are preserved. World keeps its existing normalized quaternion
representation; zero/hold/clamped-endpoint host quaternion bits remain untouched.

The same one playback clone, output/visible snapshots and motor staging are reused. Both ready and
streaming-hold paths prepare all fallible output work before existing `World::SetTransforms`, the last
fallible gate. Only no-throw owner/actor/q/tick publication and prepared optional return follow. World
lifecycle refusal or allocation failure preserves World plus owner/actor/q/history/clock/tick, allowing
the same tick to retry against an explicitly supplied live destination. Holds ignore the query and
freeze playback; a failed held World write must also preserve the old actor velocity/tick.

The host serializes owner/actor/World/physics access and owns their association and lifetimes. This is
a synchronous caller-thread transaction, not memory-atomic publication, physical angular collision,
SE(3) coupling or automatic yaw/navigation. Only parentless roots are supported; children use the
existing exact World affine resolution, including shear. No World clone, second root authority,
callback, job, persistent World pointer or GPU work is introduced. Public layouts, stable C ABI,
NPS1/NXMF1/source stamps, pure selection/math, module dependencies and root CMake remain unchanged.
The additive C++ entry point requires linking a matching rebuilt bridge.

Native cloud validation passed ✅ at `666e602a` in [manual Action 47687285152](https://github.com/jimlee1972/Nexora/actions/runs/47687285152): 1,625 required executions (1,206 regular + 386 focused + 33 Monolithic faults), 13 successful selected jobs, zero selected skips/failures/errors. Thirteen source-bound ZIPs, all new/retained exact proofs, recipes, JUnit/registries/logs, SDK/compiler identities and 439 canonical hashes (93 World-publication inputs) were independently verified. See the [source-bound receipt](../../Tests/Hardening/matched-world-native-acceptance-2026-12-06.json). Existing selected-rotation acceptance
at `0cb5e90c` remains scoped to that source; its manual World fixture was not this transactional method.
Observed oriented feedback, non-root publication, physical/quality/performance/GPU matching and full
M8/GFX/parent remain open. Physical acceptance continues to be skipped by user instruction.


## Root-neutral observed Motion Matching

The [oriented observation contract and validation](../../Tests/MotionMatching/oriented-observation-validation.md)
adds default-false `MotionFeatureLayout::strip_root_rotation`. The baker and observer evaluate the
same hierarchical joint positions/velocities with only a validated root quaternion replaced by
identity. Root translation/scale, other joints, selected-joint ordering, finite differences and
caller-supplied model-space trajectory horizons retain their existing validation/meaning. Raw root
quaternions must be finite with norm above1e-12 before neutralization; invalid input is never hidden.
The existing two full rig endpoint evaluations per baked record and work quotas remain.

Default authored-root tables still encode exact legacy NXMF v1/flags0 bytes. Neutral tables explicitly
encode NXMF v2/flags1 using the same64-byte header and bounded payload equation. Load requires exactly
one of those pairs; unknown versions/flags, legacy reserved1, mutated v2/flags0, CRC/size/layout/source
errors refuse transactionally. Old readers safely refuse v2. Numeric PoseDatabase FNV/schema/sample
identity remains unchanged and does not authenticate the mode; packet bytes/variant identify layout
semantics and outer content verification remains responsible for authenticity. NPS1/source-stamp
algorithms and stable C ABI remain unchanged. The new C++ layout descriptor field requires rebuilding
C++ consumers even where padding happens to preserve its size.

Observed Bind requires root extraction to equal the baked/loaded layout mode before allocation.
`TickOriented` and `TickWorld` compose observation of the preceding visible pose over its retained
interval with actual selected playback/root rotation/motor work. Supplied unit host orientation and
explicit translation yaw retain independent authority; desired trajectories already use the bound
neutral model axes. No world-to-query heading conversion, rotation feature column or SE(3) physics
is inferred. Legacy Tick remains available with authored-root mode; cross-style calls refuse.

The existing two-level observer/character staging is retained. Visible pose/interval and the owning
optional result finish before the last fallible World.SetTransforms; inner TickWorld is deliberately
not used because it would publish before outer preparation. Ready or held World/allocation/query/
quota/motor failure preserves scene/observer/character/actor/q/history/clock/both fences. Holds ignore
invalid query, freeze observation/visible interval and clear root/events without catch-up. Seed reset,
newer bind, zero bootstrap, strict ticks, independent Clone and owning output survive source teardown.
All calls remain synchronous, externally serialized, without callbacks/jobs/I/O/GPU or persistent
World/entity borrows. Pure selector/Animation math/Runtime writer/module graph/root CMake remain.

Native cloud validation passed ✅ at `fd75c391` in [manual Action 47693449727](https://github.com/jimlee1972/Nexora/actions/runs/47693449727): 1,646 required executions (1,212 regular + 398 focused + 36 Monolithic faults), 13 successful selected jobs, zero selected skips/failures/errors. Thirteen source-bound ZIPs, all new/retained exact proofs, recipes, JUnit/registries/logs, SDK/compiler identities and 441 canonical hashes (95 oriented-observation inputs) independently verified. See the [source-bound receipt](../../Tests/Hardening/oriented-observation-native-acceptance-2026-12-06.json). Previous source123 World acceptance
and earlier legacy feature acceptance stay scoped to their receipts. Non-root/general production,
GPU/quality/performance/physical/full M8/GFX and parent remain open; physical acceptance stays skipped.
