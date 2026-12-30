# Optional 2D rigid bodies

`Nexora::Physics2D` owns full Box2D 3.1.1 rigid-body simulation behind engine value types.
The official archive is pinned by SHA-256 in CMake; the [MIT license](Box2D-MIT.txt) ships in
runtime/SDK distribution licenses. Dependencies are Foundation and private Box2D. Runtime and
Presentation do not depend on this module. The private Box2D C target compiles separately from
consumer IPO, avoiding GCC whole-program diagnostics about count-excluded proxy tails; engine
and client O3/LTO/warnings-as-errors remain enabled. `NEXORA_ENABLE_PHYSICS_2D=OFF` removes it; TwoD can
retain lightweight collision/query services. Public consumers never include native Box2D types.

Bodies may be static, kinematic or dynamic, with circles, oriented boxes, capsules, validated
convex polygons (3–8 vertices), and static/kinematic chains (4–64 vertices). Each body supports
up to 64 fixtures. Density, friction, restitution, rolling resistance, surface speed, 64-bit
category/mask filters, group filtering and sensors are per fixture. Mass, inertia, local center,
linear/angular velocity, forces, impulses, torque, damping, gravity scaling, sleeping, fixed
rotation and bullet CCD are available. Empty-fixture bodies are valid transform owners.

Distance, Revolute, Prismatic, Weld, Wheel, Motor, Mouse and Filter joints support their applicable
springs, limits, motors and reaction reads. Raycasts, overlaps and shape sweeps return copied,
deterministically ordered hits; sweeps include initial overlap. Queries support body exclusion,
collision filtering and optional sensors. Matching positive groups override zero category/mask
bits consistently in contacts, sensors and all queries. Private native proxies stay discoverable;
engine-owned filtering preserves the original logical bits without exposing a user solver callback. Copied ContactBegin/End, SensorBegin/End and Hit events
use stable logical body/fixture pairs; no user callback executes inside the solver.

Every World serializes calls on its construction thread and owns backend state. Generational
body/joint handles include an owner token. Destroying a body retires its attached joints. Staged
replacement validates fixtures and connected joints before publication. Reload forks preserve
logical handles, public body/joint state, pending forces, step phase and logical contact pairs,
while owning separate Box2D storage. Unchanged sleeping contact pairs survive reconstruction
until native manifolds are available; teleport, disable, fixture replacement and collision-blocking
joint edits invalidate that carry state. Destruction still produces the logical end edge.
This is not a bitwise serialization of private solver/contact
or sleep caches. Warm starting is disabled; resting-fork regression uses a numerical tolerance.

The default clock is 1/60 s, four substeps and at most eight catch-up steps. Invalid/nonfinite or
excessive deltas reject before advancement. Core C++ worlds can configure their clock; integrated
hosts own the step and reject gameplay attempts to change it. Budgets are 4,096 bodies, 65,536
native shapes and 8,192 joints. Inputs reject invalid geometry, unsupported dynamic chains and
invalid/static-static joint pairs before passing them to Box2D.

[TwoD integration](../TwoD/AdvancedIntegration.md) maps exact supported World geometry, entity/pool
lifetime, loaded Tilemap collision cells and fixed updates to this owner. Solver poses publish
through atomic bulk World transform writes, including parent-relative conversion. Dynamic bodies
require a planar rotation and a compatible uniformly scaled parent. Circles/capsules under affine
scale use a conservative largest singular scale; boxes/polygons retain transformed geometry.
Independent reload candidates own their mutable simulation. Body-only authored Play does not
require Sprite assets or a gameplay module.

NXB2 version 1 stores body/fixture definitions (64 KiB maximum). Scene NX2S schema 5+ and runtime
opaque body components preserve authoring; the main Inspector and 2D Studio support body edits,
Undo and read-only authority. Runtime-created joints remain owned by the simulation and are
retained in reload forks. C extension kind 4 (`gameplay_physics2d.h`) and Zig `physics2d.zig`
provide guarded gameplay access without exposing native pointers.

Acceptance is tracked in [the delivery plan](../../Roadmap/en/Advanced_Sprite_Plan.md).

## Player checkpoints

`World::Checkpoint` stores up to 64 MiB of logical state including the fixed-step remainder,
body and joint generations, pending loads, mass overrides, contacts and events.
`RestoreCheckpoint` validates the owner identities and reconstructs a separate
world before publishing it. Only the trusted replacement path
`RestorePlayerCheckpoint` can reclaim different body and joint identities.
Live owners and their reload forks retain exclusive reservations. A rejected
import keeps the previous World intact. New `NXH1` captures retain successful operations
including forks, replacements, mass, joints, input forces and step durations. A separate
single-worker Box2D world repeats these operations to recover contacts and sleep timers.
The resulting logical state and history must match the original bytes before publication.
Warm starting stays disabled as in ordinary simulation. Use a matching build and numeric
environment. No private Box2D memory is serialized.

The history uses up to 16 MiB within the existing 64 MiB bound and a work counter
of 64 million units including body, joint and shape slots per substep. When either
limit is reached or history was absent in a legacy capture, `Checkpoint` retains
logical-only compatibility. Use `CheckpointWithHistory` to require continuity.
A malformed or divergent history is rejected. Native acceptance is pending.
