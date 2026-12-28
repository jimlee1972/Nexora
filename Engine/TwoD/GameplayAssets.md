# Bounded gameplay asset IO and residency

`NexoraGameplayAssetsApiV1` is an optional, independently negotiated service appended to
services V1 after image UI. Original, SP-01 and SP-02 service prefixes remain complete and
unchanged. Check the returned `struct_size` before reading `get_assets_api`; Zig uses
`nx.getAssets(services)`. Old hosts remain usable without this optional capability. Content V1
and its C/Zig wire are unchanged. Clip payloads additionally admit source schema 2 through the
existing kind 2 path; see [source animation](README.md#source-animation-clips).

## Catalog, requests and ownership

The host freezes an ordered catalog of at most 4096 files. `describe_catalog(index)` returns
kind and file length without reading the payload; an unavailable index returns `UNSUPPORTED`.
Kinds 1/2 are existing cooked Atlas/Clip containers, 3 is opaque game-owned bytes, and 4 is a
cooked Sprite source (`sprite_source`, `.nx2sprite` schema 1 payload). C names these
`NEXORA_ASSET_CATALOG_*`; Zig uses `assets.catalog_*`. Catalog kind 4 is distinct from
content registry kind 3. No existing table, descriptor stride or kind value changes. The standalone
Player exposes only deferred entries, in descriptor order. Preloaded entries are not catalog
indices. Paths never cross this C ABI. The trusted host reader enforces package containment,
rechecks file size and performs a bounded read of 1 byte through 64 MiB. A missing
optional voice is a zero-length kind-3 placeholder. Its index stays stable and request returns
`UNSUPPORTED` without allocating a ticket or reserving memory.

Without an index, `request` reserves its full file length and returns a monotonically increasing, nonzero ticket.
At most 64 requests and 64 MiB of default reservations exist simultaneously. A full queue/budget
returns `UNSUPPORTED` without publishing a ticket. Requests progress QUEUED → LOADING → READY or
FAILED. `poll` only copies state; call success does not mean asset success. Check phase/result.
Each owner-thread Tick groups newly submitted tickets into one batch. Older batches take
precedence. Within each batch the service schedules Atlases, Sprite sources, Clips and finally
opaque files, preserving ticket order within a kind. Submit all required entries before the same
Tick in any order, or load prerequisites in earlier batches. Unindexed catalogs never add implicit requests.
An absent prerequisite at publication fails the dependent with `UNSUPPORTED`. A later batch
cannot repair that ticket. Retry explicitly. A batch does not roll back successful siblings.

Two slots can concurrently call copies of the reader, verify cooked hashes, types, UUIDs and
dependency lists, and decode private results. Reader captures must support concurrent use.
Workers never call gameplay code. Tick polls without waiting for unfinished reads, publishes at
most one result in scheduling order and refills free slots. A slow earlier request can delay a
faster result. Cancelled reads retain a slot and their reservation until drained but cannot block
publication in the other slot. Publication rechecks occupied IDs, live dependencies, trim,
regions and registry budgets. Source Clips require exact sorted unique source dependency edges.
The publication limit does not bound draw-time upload cost or guarantee frame latency.

Catalog loads reject a UUID already active in the registry, rather than replacing another
owner's preloaded or manually registered asset. After a successful Atlas/Clip/source request, its UUID
belongs to the registry independently of the ticket. `release_request` forgets a completed
request; it does **not** unload its content. Explicit `remove_asset(high, low)` unloads a UUID.
Removing an Atlas with resident dependent Clips or sources returns `LIFECYCLE` atomically. Remove dependents
before their Atlas. Missing/stale tickets and missing UUIDs return `UNSUPPORTED`. Tickets never
alias later requests within the service lifetime; do not carry them to another service owner.

Releasing queued requests cancels them immediately. Releasing an in-flight request invalidates
its ticket immediately but retains the file reservation until that worker drains; its result
is discarded without publication. A caller cannot create unbounded abandoned readers by
cancel/retry. Failed requests release their reservation but retain copied error state until
`release_request`. Ready opaque bytes retain their reservation and payload until release.
`copy_bytes` copies a READY kind-3 payload; null/zero probes its length, and a short nonnull
buffer returns `UNSUPPORTED`, publishes only required length and preserves buffer contents.
Opaque bytes are not decoded, hash-authenticated or installed into UI/audio automatically.
Zig validates their own format and owns subsequent font/image/audio registrations and cleanup.

## Indexed requests

The optional C++ constructor takes one immutable metadata record per deferred catalog entry.
Opaque entries have an empty record. The standalone Player supplies this table when the
[streaming settings](../../Apps/TwoDPlayer/README.md#indexed-streaming) are present. The C and Zig
tables are unchanged. The owner rejects duplicate IDs, conflicts with preloaded content,
more than 65,536 dependency edges and unresolved or incompatible edges. Clips can depend on
Sprite sources or an Atlas. A Sprite source can only depend on an Atlas.

A request snapshots its missing prerequisites in postorder. One ticket advances through these
files sequentially and reserves the maximum file length in its plan. The reported byte length
and catalog index always describe the requested root. Two tickets can overlap. Each worker
borrows the stable index until joined, checks the cooked identity and edges against that index,
and performs normal payload validation. Each Tick publishes at most one step. Already resident
prerequisites are reused. The ticket remains LOADING until the root succeeds or a step fails.
Only root success returns its UUID. Cancellation discards unfinished work. Published prerequisites
survive a later failure or cancellation because other tickets can share them. The game still owns
explicit CPU content removal, in Clip, source, Atlas order. Removing a dependency mid-request
can cause publication to fail. A new request recomputes missing dependencies.

## Budgets and native retirement

`GameplayContent::Limits` defaults to 256 active identities, 64 MiB active decoded storage and
128 MiB active-plus-retired storage. Hosts may configure up to 4096 identities, 1 GiB active
and 2 GiB live storage. New data must fit active and live budgets before publication; replacement
reserves the old generation plus the entire new generation. Budget failures preserve the old
registry and outputs. Retired metadata is bounded to 65536 generations between collection calls.
All defaults retain the old 64 MiB active limit; deferred files do not expand it implicitly.

Removing/replacing an entry records its immutable owner weakly. Old resolver results and
extracted frames keep their Atlas/Clip/source alive according to the
[source ownership contract](GameplayContent.md#optional-sprite-source-registry-table). A source
snapshot alone does not own an Atlas. `CollectRetiredTextures` returns each expired
Atlas texture ID exactly once, and drops expired Clip/source metadata. Before native acquire, the
standalone Player collects up to eight expired content texture IDs per frame. It forwards them
to `ReleaseSpriteTextures` and checks the result. Re-entry uses
a fresh process-wide texture generation, never a recycled ID. A retained old frame therefore
cannot accidentally reference a new chapter's pixels. Custom hosts must connect this collection
and native release path too; resource removal alone does not release a GPU cache.

`get_usage` reports active identities, conservative retired generations/bytes (including expired
owners awaiting collection), request count, reservation bytes and the observed high-water decoded
content count. `texture_bytes` is the RGBA payload of potentially resident active/retired Atlases,
not measured device allocation. IO/codec workspace can temporarily coexist with decoded content;
allow up to four times each of the two concurrent file sizes in addition to content/reservations. This
logical budget excludes allocator overhead, reader stacks, World/pool state, UI, PCM audio and
backend upload buffers. It is **not** total-process RSS or physical VRAM evidence. Staging may be
configured to 1..128 MiB, but each file stays at most 64 MiB and the two slots share this staging limit.

Games own transition policy: stop references/animation, preserve gameplay events, despawn or
recycle instances, remove Clips/Atlases, allow snapshots/native retirement to drain, then load
the next chapter. Removal does not silently destroy World entities, pool instances, Tilemap
cells or game events. A configured pool can hold 1..100000 copied instances; default is still
1024. Shared extraction/draw/texture limits remain unchanged, including 128 textures per prepared
packet and the existing codec limits. Larger capacity does not establish performance acceptance.

## Threads, failures and shutdown

All public callbacks and registry mutations run on their construction thread. Wrong-thread calls
return `LIFECYCLE`; C callbacks contain exceptions. Null/malformed arguments return
`INVALID_ARGUMENT`; ordinary rejected outputs remain unchanged except documented length probes.
The caller provides valid aligned, nonaliasing memory; this ABI cannot validate arbitrary native
addresses. Table/context and reader services remain alive through module Stop/Destroy. The host
must stop all modules, call `GameplayAssets::Shutdown` to join/discard pending IO, and only then
shut down borrowed VFS/engine services. Destruction also joins both pending reads. Local IO is not
forcibly interrupted; cancellation/shutdown can wait for the underlying read to return. No worker
can outlive those services or publish after shutdown.

## Verification boundary

The indexed cases cover Clip-only requests, shared staging limits, mismatched cooked identities
and cycles. The Player manifest and export cases cover index decoding, malformed budgets,
oversized pages, cache hits, working-set limits and LRU replay. Native execution is pending.

The parallel batch and cancellation cases in `twod.gameplay_assets` cover reverse-order requests,
blocked reads, later-batch fairness, ordered publication, reader exceptions, reservation retention,
shutdown and capped texture collection. Static syntax checks passed. Native execution and
performance measurements for these changes are pending.

`twod.gameplay_assets` checks copied state, original/SP-01/SP-02 canaries, actual background reads,
corrupt cooked admission, opaque probes/copies, wrong threads and cancellation reservations.
It also exercises kind-4 source identity/dependency/type/hash checks, Atlas-first requests,
region/trim rejection, duplicate protection and immutable source/Atlas retention.
`twod.sprite_catalog_export` runs an independent C ABI module from a relocated package after
deleting its authored inputs: canonical source cooking, preloaded source metadata, real deferred
IO, missing dependencies, opaque kind-3 copies, dependency-ordered removal and corrupted package
rejection are checked. `twod.sprite_source_catalog_player` uses the accepted optional C/Zig source
API with actual preloaded files. Its raw initial source/Atlas are removed before Zig compilation;
the relocated Player checks scene/pool metadata, source/Atlas replacement and Linux native pixels.
The original module-embedded fixture remains intact. Main Editor authoring stays separate. See
the [catalog evidence](../../Tools/Build/evidence/EditorWorkflow/ED-WF-06-SpriteCatalog-Linux-2026-11-12.md).
`twod.asset_residency_stress` repeats five 2048² Atlases (>80 MiB decoded) through eight complete
load/unload rounds with retained-generation checks and zero final resource counters. It samples
actual process RSS/working set when available and rejects more than 32 MiB growth in the final
four samples above the first four warm-up samples; unavailable readings are labeled, never zero
evidence. That tolerance and short workload are a regression check, not a production RAM budget. The independent
Zig transition module uses a >80 MiB exported package, asynchronous local IO, 1800 pool instances,
dependency-ordered unloading and 30 real Animator events across 15 diagnostic transitions.
The native pixel test additionally checks 2048² upload, retained-frame draw, retirement and fresh
generation re-entry. Platform evidence must identify which tests actually ran; compilation alone
does not accept native GPU behavior. Final game art, target-PC RAM/VRAM/frame-time peaks and complete
combat/pickup/scene-transition acceptance remain separate gates.
