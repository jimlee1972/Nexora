# Live motion feature observations

Selected cloud reference accepted ✅ at `7fcea7cbd12d5568d430d12240d6cffdcfc843b9` in
[manual Action 47515663604](https://github.com/jimlee1972/Nexora/actions/runs/47515663604): 404 regular plus 254 focused, 658 required executions,
zero selected skips/failures/errors. Eight CPU profiles passed independent hierarchy/1024-cadence,
limits, history/refusal/clone proofs. Both regular Linux clients passed loaded-table 2048 real
visible-pose feedback/character/physics replay with independent scalar queries and staged query/motor
failure same-tick retry. Ten downloaded artifact identities and 142 canonical source hashes (31
observer inputs) independently verified in the [source-bound receipt](../Hardening/motion-feature-observer-native-acceptance-2026-12-05.json). The manually initiated cloud recipes select two pure observer suites
in both regular Linux clients and six Linux/Windows/macOS focused profiles. Both regular clients
also select actual loaded-table/2048-character/physics feedback driven by observed visible pose
queries. Accepted 658 required executions:404 regular (159client/43headless in each link mode),
254 focused (52native in four Linux/Windows profiles;23macOS CPU/offline Metal in two profiles).
No local native configure/build/test is run; physical/Metal device, quality, realtime/performance,
GPU matching, production cooking and full V2-M8 acceptance remain open.

## Observation contract

MotionFeatureObserver stays within the existing two-source optional MotionMatching module. Bind
requires a strictly newer nonzero generation, a built or loaded MotionFeatureBaker and actual
source-matched parents/clips. It owns copied layout/schema version/rig evaluation metadata and
at most32 previous selected global points; it does not retain clip payloads, packet/table owners
or observation inputs. It is noncopyable/nonmovable; Clone explicitly creates an independent owning
binding/baseline/capture-tick snapshot for transactional host composition. Empty Clone stays unbound.

Observe validates one actual local TRS pose for the bound1..512-joint rig, evaluates an in-place
global hierarchy with identity inverse binds, collects the selected1..32 joints in layout order,
then uses the same root-relative feature extractor as the baker. Root rotation and nonuniform
scale affect joint positions; actual root translation is validated and locked to zero, with each
observation's root origin removed before differencing. Input must describe the same model axes.
The caller supplies finite root-relative offsets at the layout's0..16 future horizons. Up to240
features are positions, measured joint-relative velocity and desired trajectory in existing order.
The backward bake step is used only as a harmless positive divisor when both endpoint positions
are identical for a zero-time capture; positive observations use the supplied actual interval.

The first capture after Bind/ResetHistory requires0 seconds. Later intervals are0 or[1e-6,1]
seconds; nonfinite/outside intervals refuse. Zero-time capture emits zero velocity and replaces
the baseline, so a paused visual change does not become an infinite or catch-up velocity. Subsequent
positive time measures from that accepted baseline. Capture ticks strictly increase; ResetHistory
and successful Bind preserve the accepted tick fence while requiring a new zero-time bootstrap.
Failed observation/bind or allocation exceptions preserve all prior state, layout views and ticks.
Standard allocation exceptions may propagate before publication.

Each output owns its feature vector and generation/schema/capture tick. Query(required,forbidden)
returns the existing PoseQuery borrowing that frame's vector; keep the frame alive through use.
Frames survive later captures/reset/rebind/observer destruction. Layout borrows observer metadata
through successful Bind/destruction. Generation/schema/coordinate/semantic compatibility and capture
cadence remain host responsibilities; the observer never searches, samples a clip or moves an actor.

To compose with fallible character work, Clone the observer, capture/query on the clone, call the
existing atomic character Tick, and publish the clone only after Tick succeeds. A streaming hold
does not require or consume a new observation. The next real observation uses the actual interval
between the supplied visible poses; it must not invent an interval from completion/capture tick IDs.
Reset/teleport explicitly resets the observation owner and playback as appropriate. No hidden actor
authority, implicit observer rollback or navigation/action orchestration is introduced.

All methods/destruction are externally serialized caller-thread work, non-reentrant, with no jobs,
I/O, GPU or waits. Bind performs existing bounded source hashing. Each Observe stages a copy of a
bound empty evaluator, evaluates O(rig) TRS/matrices and allocates vectors before atomically replacing
O(selected) history; Clone copies bounded metadata/history, not a65536-record table. These are logical
bounds, not latency or realtime claims. Existing NXMF1/NPS1/PoseDatabase encodings, SDK/module graph
and stable C ABI are unchanged; public C++ consumers must rebuild.

## Selected proofs

The pure model compares root Rz90/nonuniform scale and a scaled three-joint hierarchy against an
independent scalar formula, including deliberately reordered selected joints, whole-root translation
and1024 nonuniform/zero observation intervals. It checks loaded source admission/teardown, owning
query views, independent Clone and zero-time reset with nonrewinding capture ticks.

The limits suite covers unbound/old/zero/new generation, source mismatch and failed bind preserving
borrowed layout/history; first-time/zero/subminimum/nonfinite/out-of-bound intervals; wrong counts,
invalid root/TRS/trajectory and actual palette overflow; exact same-tick retry against an untouched
clone; full512-joint/32-selected/16-horizon/240-feature admission and both positive interval endpoints.

The actual character suite reuses the loaded-table reference and independently packs queries from
the separate reference character's visible corrected local poses and scalar measured velocities.
Both run2048 real selection/inertial/event/motor/physics steps, yaw/external velocity, streaming
holds and pauses. Each produced query must equal the scalar packer before full frame/actor comparison.
A staged observation precedes real motor overflow, is discarded on refusal, then the same tick is
retried from unchanged observation/playback history. Explicit reset/zero bootstrap, wall collision
and no error replay are retained. Focused CPU tests alone do not claim character integration on
Windows/macOS. Existing packet/process, baker and native GPU/offline Metal regressions stay separate.
