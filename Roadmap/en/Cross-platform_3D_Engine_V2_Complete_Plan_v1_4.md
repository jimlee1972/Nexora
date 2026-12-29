# Cross-Platform 3D Engine — V2 Complete Planning Document

**Document Version: Master Draft v1.4**
**Engine Generation: V2.x — Scale-Up / Production**

> **Progress: 46%** (✅ V2-M0 through ✅ V2-M2 and ✅ V2-M4 through ✅ V2-M6 have passed their portable repository gates; V2-M3 and V2-M7 through V2-M12 remain open. V2-M7 and V2-M8 now have in-progress portable foundations but are not yet accepted. Native target evidence remains a separate gate.)

> This document is the **V2 Master Plan**. All V1 Contracts are inherited by default; only items explicitly marked “V2 supersede” in this document may change V1 behavior.
>
> The theme of V2 is not rewriting the engine, but expanding V1 to GPU-Driven, Large World V2, Networking / Dedicated Server, advanced AI / Navigation / Animation, Distributed Build, LiveOps, and Production Tooling.
>
> The complete V1 Master Baseline is included at the end of this document, allowing this file to be read independently.


**Document Version: Draft v1.0**
**Corresponding Engine Generation: V2.x**
**Baseline: Entered after V1 / Architecture Completion Baseline was completed and passed the Gate**
**Positioning: Scale-Up / GPU-Driven / Large World / Networking / Production Tooling**

> **V2 graphics scope extension (2026-10-16):** The [V2 Advanced Graphics Capability Plan](V2_Advanced_Graphics_Capability_Plan.md) adds V2-GFX-1 through V2-GFX-5 as open V2 final-acceptance gates: parallel command recording and CPU-overhead measurements, tessellation, Enhanced Barriers, DXR through DXR 1.2/SER, Mesh Shader, VRS, Sampler Feedback, Work Graphs, SM 6.9 and SM 6.10 Preview. Advanced paths are capability-dependent with tested fallbacks. The plan governs these additions over older scope matrices; they are not delivered functionality. The historical 46% is the original 6/13 milestone ratio, excluding this extension.
> **Validated bounded graphics paths (2026-10-17):** ✅ Native tessellation, Enhanced Barriers, MeshTriangle and per-draw VRS have merged with hosted native/fallback evidence; see the focused graphics plan. Node/ray programs remain under validation. All five full gates and physical performance acceptance remain open.

---

# I. V2 Positioning

The goal of V1 is:

```text
Be able to fully create, Build, Profile, and release a 3D game.
```

V2 does not redesign a new engine.

The goal of V2 is:

```text
Without breaking the core V1 architecture Contract,
elevate the engine from “capable of completing a general 3D game”
to:

Large seamless worlds
+
High-density GPU-driven Rendering
+
Multiplayer / Dedicated Server
+
Large-team content production
+
More mature Editor / Build Farm / LiveOps
+
More advanced AI / Animation / Navigation
```

V2 is not “turning on all Future features.”

V2 still follows:

```text
Profile-driven
Platform-aware
Budget-driven
Optional Framework
No hidden expensive path
```

---

# II. Core Contracts Unchanged by V2

The following V1 Contracts continue to apply in V2.

```text
C++20 Engine Core
```

```text
Gameplay
→ Zig Primary
→ Stable C ABI
```

```text
SharedPtr
→ only shared-lifetime smart-pointer alias
```

Do not add:

```text
UniquePtr Alias
WeakPtr Alias
```

Engine / GPU Resources continue to prioritize:

```text
Handle
ResourceID
EntityID
UUID
```

rather than cross-system shared ownership.

---

```text
SceneGraph
≠
SpatialWorld
≠
RenderWorld
≠
PhysicsWorld
≠
NavigationWorld
```

V2 does not recombine these into a single God Object.

---

```text
World
≠ Scene
≠ StreamingCell
```

V2 only adds stronger partition / streaming capabilities.

---

```text
Physics Gameplay Truth
→ CPU Authoritative / Jolt
```

V2 does not change to GPU-authoritative gameplay physics.

---

```text
Runtime UI
≠ Editor ImGui
```

Dear ImGui remains exclusive to the Editor / Debug Tool.

---

```text
Shader Source
→ Slang
```

V2 Renderer does not add:

```text
Handwritten HLSL path
Handwritten MSL path
Independent GLSL source
```

---

```text
RenderGraph
→ Owns pass dependency / resource state / transient lifetime
```

GPU-driven / async compute must not bypass RenderGraph to secretly submit commands.

---

```text
Bundle
→ Data / Asset only

Native Code
→ Never remote-downloaded as content bundle
```

V2 LiveOps does not change this security boundary.

---

# III. V2 Primary Goals

V2 is divided into eight primary directions:

```text
V2
├─ A. GPU-Driven Renderer
├─ B. Large World V2
├─ C. Networking / Dedicated Server
├─ D. Advanced Animation / AI / Navigation
├─ E. Production Editor / Collaboration Workflow
├─ F. Asset / DDC / Distributed Build
├─ G. Runtime Feature Expansion
└─ H. Production Hardening / LiveOps
```

---

# IV. V2 Scope Matrix

Symbols:

```text
✅ V2 committed
△ Conditional / profile-driven / optional plugin
❌ Explicitly not V2 core
```

## Rendering

```text
Compute Culling                         ✅
GPU Frustum Culling                     ✅
GPU Hi-Z Occlusion                      ✅
GPU LOD Selection                       ✅
GPU Material / Draw Classification      ✅
Indirect Draw                           ✅
GPU Driven Rendering                    ✅
GPU Instance Compaction                 ✅
Async Compute Scheduling                ✅
Compute Skinning                        ✅
GPU Pose Sampling for Crowd             ✅
Meshlet Runtime Path                    △ High-end profile
Mesh Shader Backend                     △ Capability-dependent
Virtual Texturing                       ✅ Terrain; △ General
Temporal Upscaler Interface             ✅
Hardware Ray Tracing                    △ Optional plugin/profile
Path Tracing                            ❌ V2 core
```

Planned V2 graphics additions (all open; acceptance is defined in the linked V2-GFX plan):

| Gate | Added rendering scope |
| --- | --- |
| V2-GFX-1 | Parallel recording, capability matrix, measured CPU overhead |
| V2-GFX-2 | Tessellation, Enhanced Barriers |
| V2-GFX-3 | DXR baseline through DXR 1.2, optional SER |
| V2-GFX-4 | Mesh Shader, VRS, Sampler Feedback, Ultimate coverage |
| V2-GFX-5 | Work Graphs, SM 6.9, SM 6.10 Preview |



## World / Streaming

```text
Adaptive Quadtree Cell Generation       ✅
Hierarchical Streaming Cell Groups      ✅
3D Volume Partition                     ✅
Octree                                  △ Profile-driven
World Origin Rebasing                   ✅
Large World Coordinate Full Runtime     ✅
HLOD V2 / Multi-tier                    ✅
Impostor Builder                        ✅
Cell Persistent State Integration       ✅
World Partition Build Commandlets       ✅
Scene Runtime Structural Patch          △ Restricted
Distributed MMO World Partition         △ Future / server R&D
```

## Networking

```text
Transport Abstraction                   ✅
Datagram Realtime Transport             ✅
Reliable / Unreliable Channels          ✅
Connection / Handshake                  ✅
Snapshot Replication                    ✅
Delta Compression                       ✅
Interest / Relevancy                    ✅
Dormancy                                ✅
Client Prediction                       ✅
Server Reconciliation                   ✅
Character Prediction Integration        ✅
Dedicated Server Build                  ✅
Headless Linux Server                   ✅
Replay / Network Capture                ✅
Rollback Islands                        △ Game-defined
Lobby API                               ✅ Interface
Matchmaking                             △ Provider Plugin
Voice Chat                              △ Provider Plugin
P2P NAT Traversal                       △ Provider Plugin
Full MMO Distributed Server Mesh        ❌ V2 core
```

## AI / Navigation

```text
Hierarchical Pathfinding                ✅
NavMesh Streaming V2                    ✅
Crowd System                            ✅
Navigation Query Budget                 ✅
Utility AI                              ✅
Behavior Tree V2                        ✅
AI Simulation LOD                       ✅
Perception Budget / LOD                 ✅
Influence / Cost Field                  ✅
GOAP                                    △ Optional module
Learned Policy Runtime Interface        ✅
ONNX Policy Backend                     △ Optional plugin
Self-play Training Interface            ✅ Tooling boundary
Engine-native ML Trainer                ❌ V2 core
```

## Editor / Tooling

```text
Clang AST Reflection Generator          ✅
Scene Diff / Merge                      ✅
Prefab Conflict / Rebase UI             ✅
Externalized World Entity Files         ✅
Partition / HLOD Build Commandlet       ✅
Remote Device Inspector                 ✅
Live Device Profiling                   ✅
Editor Automation / Headless Command    ✅
Shared DDC Client                       ✅
Source Control Provider Interface       ✅
Multi-user Realtime Collaborative Edit  △ Future
```

## Runtime UI / Web

```text
Flex-like Layout                        ✅
Advanced Grid Layout                    ✅
RichText                                ✅
Inline Image / Icon                     ✅
UI StyleSheet / Theme                   ✅
RenderTexture Surface UI                ✅
Offscreen WebView                       △ Platform-dependent
Runtime Accessibility Foundation        ✅
UI Animation Timeline integration       ✅
```

## Animation

```text
Compute Skinning                        ✅
GPU Animation Sampling                  ✅
Compressed Pose Storage                 ✅
Runtime Retarget V2                     ✅
Motion Warping                          ✅
Inertialization                         ✅
Sync Group                              ✅
Pose Search                             ✅
Motion Matching                         △ Optional framework
GPU Full Animation Graph Evaluation     △ Later V2.x
```

## Physics

```text
GPU Cloth Production Path               ✅
GPU Visual Debris                       ✅
Physics LOD                             ✅
Deferred Query V2                       ✅
Destruction / Fracture                  △ Optional module
GPU Broadphase                          △ Profile-driven R&D
GPU Authoritative RigidBody World       ❌
```

## Build / Content

```text
Content-addressable DDC                 ✅
Shared / Remote DDC                     ✅
Import Worker Process                   ✅
Distributed Shader Compile              ✅
Distributed HLOD Build                  ✅
Distributed Asset Cook                  ✅
Incremental Patch Build                 ✅
Binary DataTable Runtime Format         ✅
Memory-mapped Runtime Table             ✅
Live Data Overlay                       ✅
Native Code Remote Update               ❌
```

---

# V. V2 Renderer: GPU-Driven Rendering

The V1 Renderer already has:

```text
RenderGraph
Forward+
Material System
GPU Instancing
LOD
Culling Foundation
Resource Registry
Bindless-first
```

V2 formally changes rendering submission to GPU-driven first.

## 5.1 Runtime Pipeline

```text
CPU World / Render Extraction
↓
GPU Scene Buffer
↓
GPU Frustum Culling
↓
GPU Hi-Z Occlusion
↓
GPU LOD Selection
↓
Material / PSO Classification
↓
Instance Compaction
↓
Indirect Command Generation
↓
Render Passes
```

The CPU no longer processes large numbers of draw items per frame:

```text
for every object
→ visibility check
→ select LOD
→ submit draw
```

The CPU’s primary tasks are:

```text
Update dirty GPU scene records
Build high-level view state
Dispatch culling
Submit indirect passes
```

---

# VI. GPU Scene

V2 establishes the formal:

```text
GPUScene
```

GPUScene stores compact rendering-relevant state:

```text
GPUSceneObject
├─ World / Render Relative Transform
├─ Previous Transform
├─ Bounds
├─ Mesh ResourceIndex
├─ Material ResourceIndex
├─ Skinning Info
├─ LOD Info
├─ Visibility Flags
├─ Layer Mask
└─ Custom Render Data
```

Formal rules:

```text
Scene Entity
≠ GPUSceneObject
```

One Entity may produce:

```text
0
1
N
```

GPU scene records.

GPUScene uses stable runtime slots / generation handles.

Object Destroy:

```text
Mark Retired
↓
Fence-safe reclaim
```

GPU-visible slots must not be reused immediately.

---

# VII. GPU Culling

V2 provides at least:

```text
GPU Frustum Culling
GPU Distance Culling
GPU LOD Culling
Hi-Z Occlusion
```

Pipeline:

```text
GPUScene Bounds
+
Camera Frustum
+
Hi-Z
↓
Visible Instance List
↓
Compaction
```

Hi-Z:

```text
Previous / Current Depth
↓
Depth Pyramid
↓
Occlusion Test
```

The following must be handled:

```text
Camera teleport
Fast rotation
Occluder appearance
Large dynamic object
```

A conservative policy is used to avoid incorrect disappearance.

---

# VIII. Indirect Draw

The RHI exposes a unified abstraction:

```text
IndirectDrawBuffer
IndirectDrawCount
```

Backend:

```text
DX12
→ ExecuteIndirect

Vulkan
→ DrawIndirect / DrawIndirectCount

Metal
→ Indirect Command Buffer / equivalent capability path
```

Backend-native command signatures are not exposed to upper layers.

---

# IX. GPU LOD Selection

LOD no longer requires the CPU to decide for every instance.

Inputs:

```text
Bounds
Projected Screen Size
LOD Threshold
Quality Tier
Performance Bias
```

GPU:

```text
Select LOD
↓
Append to LOD-specific Draw Bin
```

Supports:

```text
Object LOD
Vegetation LOD
Skinned Mesh LOD
HLOD transition candidate
```

HLOD residency decisions are still managed by Streaming / World Partition.

The GPU only selects from already resident representations.

---

# X. Meshlet Pipeline

The V2 high-end profile may add:

```text
Mesh
↓
Cook
↓
Meshlet Builder
↓
Meshlet Bounds / Cone
↓
GPU Culling
↓
Mesh Shader or Indexed Fallback
```

Important:

```text
Meshlet Asset
≠ Requires Mesh Shader
```

Even when the platform has no Mesh Shader:

```text
Meshlet visibility result
→ indirect indexed draw
```

Therefore, the Asset Pipeline can be shared.

Mesh Shader is only:

```text
Capability-dependent optimization
```

It is not a required condition for V2 content compatibility.

---

# XI. Async Compute

The V2 RenderGraph adds queue-aware scheduling:

```text
Graphics Queue
Compute Queue
Copy Queue
```

Candidates:

```text
VFX Simulation
Skinning
Hi-Z
GPU Culling
Some PostProcess
VT Feedback Resolve
```

The RenderGraph Compiler is responsible for:

```text
Queue Assignment
Cross-Queue Dependency
Semaphore / Fence
Resource Ownership
Overlap Analysis
```

Subsystems must not independently:

```text
submit compute command
```

bypassing RenderGraph.

If async compute is slower on a given GPU:

```text
Quality / Device Profile
→ collapse to graphics queue
```

---

# XII. Temporal Upscaler Framework

V2 adds:

```text
ITemporalUpscaler
```

Inputs:

```text
Color
Depth
Velocity
Exposure
Reactive Mask
Jitter
Render Resolution
Display Resolution
```

Output:

```text
Display-resolution Color
```

At minimum, the built-in implementation provides:

```text
TAAU-like Engine Backend
```

Third parties:

```text
FSR / DLSS / XeSS style plugin
```

are determined by Plugin / License Policy.

Gameplay must not depend on a specific vendor upscaler.

---

# XIII. Virtual Texturing

V1 Terrain has already reserved VT.

V2 formally provides Terrain Virtual Texturing:

```text
Terrain Shader
↓
VT Feedback
↓
Feedback Resolve
↓
Virtual Tile Requests
↓
Async IO / Decode
↓
Physical Tile Cache
↓
Page Table
```

V2 Phase One:

```text
Terrain VT
✅
```

General Material Virtual Texturing:

```text
△
```

must first be profiled for:

- Content size.
- IO pressure.
- Mobile memory.
- Tile border cost.
- Shader sampling overhead.

---

# XIV. HLOD V2

V1 already has Offline HLOD.

V2 adds:

```text
Multi-tier HLOD
✅ Impostor
Material Atlas
Streaming-aware HLOD
GPU-driven HLOD selection hints
Incremental Distributed Build
```

Hierarchy:

```text
World
↓
Region HLOD
↓
SubRegion HLOD
↓
Cell HLOD
↓
Full Content
```

The V2 HLOD Builder supports:

```text
Static Mesh Merge
Material Merge
Texture Bake
Impostor
Vegetation Cluster Proxy
Custom Proxy
```

---

# XV. Large World V2

V2 upgrades the V1 foundation into a complete large-world runtime.

```text
Logical Scene
↓
World Partition Builder
↓
Stable Cell Identity
+
Adaptive Spatial Hierarchy
+
HLOD Hierarchy
+
Streaming Metadata
```

The V1 Character Terrain Streaming Boundary Contract (Occupied Cell Set → Physics Collision Pinned, `StreamingPending` Ground State) is formally extended to V2’s Adaptive Quadtree / CellGroup / 3D Volume Partition: regardless of how the underlying partition shape changes, for every minimum Cell unit covered by a Character’s Physical Footprint (Adaptive Cell, Octree Leaf, or Explicit Volume Cell), its Physics Collision Residency is always considered Pinned. The determination logic does not change because the partition changes from the V1 Stable Fixed Grid to the V2 Adaptive/3D structure.

---

# XVI. Adaptive Quadtree Cell Generation

V1:

```text
Stable Fixed Grid
+
Loose Quadtree Spatial Index
```

V2 may allow the cooker to create variable-resolution partitions according to density / content cost.

For example:

```text
Dense City
→ small cells

Forest
→ medium cells

Empty Region
→ large cells
```

However, it still maintains:

```text
QuadtreeNode
≠ Persistent Cell Identity
```

Using:

```text
Stable CellKey
```

Generated from:

```text
Scene UUID
Partition Domain
Logical Region
Stable Spatial Key
```

Partition rebuilds should not unnecessarily cause all Cell identities to be renumbered.

---

# XVII. Hierarchical Cell Group

V2 adds:

```text
CellGroup
```

Uses:

```text
Streaming
HLOD
Budget
Prefetch
Build Distribution
```

For example:

```text
Region
├─ CellGroup A
│  ├─ Cell 1
│  ├─ Cell 2
│  └─ Cell 3
└─ CellGroup B
```

CellGroup is not a Scene.

Nor is it a Bundle.

```text
CellGroup
→ Runtime / Build hierarchy node
```

---

# XVIII. 3D Volume Partition

V2 formally supports non-surface-based worlds:

```text
High-rise
Space
Underground multi-level
Flying world
```

Provides:

```text
VolumePartition
```

The V1 fixed XZ grid is no longer the only outdoor spatial mode.

The following may be used:

```text
3D Grid
Loose Octree
Explicit Volume
```

Octree:

```text
△
```

is determined by the project profile.

---

# XIX. World Origin Rebasing

V1 already uses a high-precision World Position foundation.

V2 formally adds:

```text
✅ World Origin Rebasing
```

However, this is a runtime optimization, not a gameplay-visible teleport.

Concept:

```text
Global WorldPosition
→ remains stable

Local Simulation Origin
→ shifts

Render Origin
→ camera-relative
```

All subsystems requiring origin-shift awareness:

```text
Physics
Navigation
Particles
Audio
Debug Draw
Editor Runtime Gizmo
```

use the World Coordinate Service.

Subsystems are prohibited from independently storing a float world origin under the assumption that it will never change.

---

# XX. Cell Persistent State

V2 deeply integrates Save with World Partition.

```text
Scene Asset
+
Persistent World State
+
Cell Runtime Delta
↓
Runtime Cell
```

For example:

```text
Chest opened
Boss dead
Door destroyed
Resource depleted
NPC moved
```

The timing of Persistent Delta capture and whether a Cell can be unloaded are two separate matters: even if a Cell meets the conditions for Persistent State capture, if that Cell remains within a Character’s Occupied Cell Set (see the Character Framework’s Terrain Streaming Boundary Contract), its Physics Collision must remain Pinned and must not be unloaded first. Persistent Delta can be captured and saved normally, but Runtime Collision Unload must wait until the Character leaves that Cell.

Before Cell unload:

```text
Extract Persistent Delta
↓
PersistentWorldState
↓
Unload
```

Reload:

```text
Scene Defaults
+
Persistent Delta
↓
Runtime State
```

The entire Runtime Memory Snapshot is not saved.

---

# XXI. World Partition Commandlets

Large worlds cannot require the entire World to be loaded into the Editor before Build.

V2 provides headless tools:

```text
WorldPartitionBuild
HLODBuild
NavBuild
ProbeBuild
Validation
CellCook
```

Supports:

```text
Region-only
Changed-only
Distributed
CI
```

---

# XXII. Networking Framework

Networking was deliberately not implemented in V1.

V2 formally establishes it while maintaining:

```text
Networking
≠ Gameplay Model
```

The Engine provides:

```text
Transport
Connection
Replication
Prediction
Interest
Replay
Server Runtime
```

The game defines:

```text
Match Rules
Lobby Rules
Gameplay Commands
Authority Policy
Specific Replicated State
```---

# XXIII. Transport Layer

Formal interface:

```text
INetTransport
```

V2 Built-in realtime transport:

```text
Datagram / UDP-oriented
```

Provided channels:

```text
Unreliable
UnreliableSequenced
ReliableOrdered
ReliableUnordered
```

Internals:

```text
Packet Sequence
Ack / AckBits
Fragmentation
Reassembly
Congestion / Rate Control
MTU policy
Timeout
Connection state
```

Encryption must not involve inventing cryptographic algorithms.

The security layer uses mature libraries / platform backends.

---

# XXIV. Connection Handshake

```text
Client
↓
Transport Connect
↓
Protocol Version
↓
Build ID
↓
Gameplay Protocol ID
↓
Content Manifest Compatibility
↓
Authentication Hook
↓
Connection Established
```

Mismatch:

```text
Reject with explicit reason
```

Different replication schemas must not be allowed to connect silently.

---

# XXV. Network Entity Identity

Formal:

```text
NetworkEntityID
≠ EntityID
≠ UUID
```

`EntityID`:

```text
Local Runtime Handle
```

`UUID`:

```text
Persistent Authoring Identity
```

`NetworkEntityID`:

```text
Connection / Session Replication Identity
```

Server spawn:

```text
Server Entity
↓
NetworkEntityID
↓
Client Entity Mapping
```

The client EntityID may be completely different.

---

# XXVI. Replication Schema

Use canonical reflection metadata codegen:

```text
Replicated Type
↓
Replication Schema
↓
Field IDs
↓
Serializer
↓
Delta Encoder
```

Attributes:

```text
Replicated
OwnerOnly
InitialOnly
ReliableEvent
Quantized
PredictionState
```

However, reflection metadata is only the schema source.

The hot path does not use slow reflection traversal.

Cook / Codegen:

```text
Metadata
↓
Generated Replication Codec
```

---

# XXVII. Snapshot Replication

Server:

```text
Authoritative World
↓
Interest Set
↓
Snapshot
↓
Delta against acknowledged baseline
↓
Packet
```

Client:

```text
Receive Snapshot
↓
Decode
↓
Network State Buffer
↓
Interpolation / Reconciliation
↓
Presentation
```

Snapshot Tick and Render Frame are decoupled.

---

# XXVIII. Interest Management

Directly integrate:

```text
World Partition
Spatial Query
Gameplay Relevancy
Network Ownership
```

Not:

```text
replicate all entities to everyone
```

Interest Sources:

```text
Player
Camera
Party
Quest
Spectator
Server gameplay rule
```

Output:

```text
Relevant NetworkEntity Set
```

Support:

```text
Distance
Zone
Portal / Room
Team
Ownership
Custom Filter
```

---

# XXIX. Network Dormancy

When a remote object remains unchanged for an extended period:

```text
Dormant
```

Do not continuously send snapshot deltas.

Wake:

```text
State Change
Gameplay Event
Interest transition
Explicit Wake
```

Dormancy is separate from Scene streaming:

```text
Network Dormant
≠ Cell Unloaded
```

---

# XXX. Client Prediction

The Character Framework directly provides prediction hooks:

```text
InputCommand
↓
CharacterMotor
↓
Predicted State
```

Server:

```text
Same command
↓
Authoritative result
```

Client:

```text
Authoritative State
↓
Compare
↓
Reconcile
↓
Replay pending InputCommands
```

CharacterController collision results are not required to be bitwise deterministic.

Use:

```text
State Correction
+
Re-simulation
```

rather than assuming floating-point results are completely identical across different CPUs / platforms.

---

# XXXI. Rollback Islands

V2 does not promise:

```text
Entire engine deterministic rollback
```

It may support:

```text
Rollback Simulation Island
```

For example:

```text
Fighting combat
Projectile logic
Small deterministic gameplay layer
```

These gameplay states must have:

```text
Explicit Snapshot
Deterministic Tick
Deterministic RNG
No uncontrolled wall-clock input
```

PhysicsWorld does not automatically become deterministic rollback state.

---

# XXXII. Dedicated Server

V2 formally establishes:

```text
Headless Server Build Profile
```

Default targets:

```text
Linux x64
Windows x64 optional
```

Server stripping:

```text
No Renderer
No Runtime UI
No GPU assets
No Editor
Minimal Audio or none
```

Retain:

```text
World
Scene
Physics
Navigation
Gameplay
Networking
DataTable
Save / persistence adapters
```

---

# XXXIII. Session / Lobby / Matchmaking Boundary

Engine Core provides:

```text
ISessionService
ILobbyService
IMatchmakingService
```

V2 Built-in:

```text
Local / LAN / Direct Connect reference backend
```

Cloud services:

```text
Steam
EOS
Console service
Custom backend
```

Implemented as Plugins.

Do not hard-code a single commercial service into Engine Core.

---

# XXXIV. Replay Framework V2

Upgrade the Input Replay foundation to:

```text
Gameplay Replay
Network Replay
```

Replay chunk:

```text
Header
Build ID
Schema Version
Initial State
Input / Network Frames
Events
Checkpoints
```

Uses:

```text
Bug Reproduction
Spectator
Network Debug
AI Training Data
Regression Test
```

---

# XXXV. Navigation V2

V1:

```text
Recast / Detour
Tile NavMesh
Async Query
Streaming
```

V2:

```text
NavigationWorld
├─ NavMesh Tiles
├─ Portal / Region Graph
├─ Cost Field
├─ Dynamic Obstacle Layer
├─ Crowd
└─ Query Scheduler
```

---

# XXXVI. Hierarchical Pathfinding

Long-distance:

```text
Start
↓
High-level Region / Portal Graph
↓
Target Region
↓
Local NavMesh Path
```

Avoid:

```text
Running A* over the entire continental NavMesh at once
```

High-level node:

```text
NavRegion
Room
World Partition Region
Portal
OffMesh Connection
```

---

# XXXVII. Navigation Query Scheduler

Nav queries do not allow all NPCs to perform arbitrary synchronous pathfinding.

Formal:

```text
NavigationQueryScheduler
```

Request:

```text
Priority
Start
Goal
AgentType
CostProfile
Deadline
MaxWork
```

Frame budget:

```text
Critical
High
Normal
Background
```

Completion may span multiple frames.

---

# XXXVIII. Crowd System

V2 establishes:

```text
CrowdAgentPool
```

Do not create large numbers of heavy per-agent objects.

Functions:

```text
Local Avoidance
Desired Velocity
Neighbor Sampling
Path Corridor
Density / Flow
Separation
```

Crowd output:

```text
Desired Motion
↓
CharacterIntent
↓
CharacterMotor
```

Crowd does not directly modify the Character transform.

---

# XXXIX. AI Framework V2

V1:

```text
Perception
Blackboard
Behavior Tree
AI LOD
```

V2 adds:

```text
Utility AI
Influence Field
Hierarchical AI
Learned Policy Interface
Self-play Tooling Boundary
```

Still maintain:

```text
Engine does not force one decision model
```

---

# XL. Utility AI

Provide a data-oriented scoring framework:

```text
Consideration
↓
Score
↓
Curve / Normalize
↓
Action Score
↓
Select
```

Hot path:

```text
Batch Evaluate
```

Do not force every Consideration to use a virtual object.

The Editor can visualize:

```text
Action
├─ Consideration
├─ Weight
├─ Curve
└─ Runtime Score
```

---

# XLI. GOAP

GOAP:

```text
△ Optional Module
```

Reasons:

- Suitable for specific strategy / simulation-oriented games.
- Planning cost and debugging overhead are higher.
- It should not impose a burden on every AI project.

Interface:

```text
WorldState
Action Preconditions
Effects
Cost
Planner
```

It can be built on the same Blackboard / Action execution framework.

---

# XLII. AI Perception Budget

Perception:

```text
Sight
Hearing
Damage
Area Trigger
Gameplay Signal
```

V2 formally adds:

```text
Perception LOD
```

For example:

```text
Near
→ full sight query

Mid
→ reduced frequency

Far
→ coarse spatial / event-only

Dormant
→ no active perception
```

Physics queries use batch APIs.

---

# XLIII. Influence / Cost Field

Large-scale strategy and RPG AI may use:

```text
InfluenceField
ThreatField
CoverCostField
HeatMap
```

The underlying representation may be:

```text
Grid
Tile
Sparse Region
```

Do not hard-bind it to NavMesh polygons.

Navigation can read:

```text
Dynamic Cost Provider
```

---

# XLIV. Learned Policy Interface

Establish:

```text
IAIPolicy
```

Input:

```text
ObservationBuffer
PolicyState
```

Output:

```text
Action / Intent
```

Engine Core does not know whether it is:

```text
Neural Network
Behavior Tree
Rule Table
```

Policy backends may be:

```text
Native
ONNX plugin
External trainer bridge
```

---

# XLV. Self-Play Training Boundary

V2 does not place a complete trainer inside the Shipping Runtime.

Formal:

```text
Engine Simulation
↓
Training Bridge
↓
Observation
↓
External Trainer
↓
Action
↓
Engine Simulation
```

Support:

```text
Headless Simulation
Multiple Worlds per Process
Accelerated Simulation Time
Deterministic Seed
Episode Reset
Metrics
Replay Capture
```

The trainer may use:

```text
Python
JAX
PyTorch
Other
```

Do not hard-code it.

The resulting policy can be converted to:

```text
Engine-native data
or
ONNX
```

---

# XLVI. Animation V2

V1 already has:

```text
Animation Graph
State Machine
CPU Pose Evaluation
GPU Vertex Skinning
BAT Crowd Animation
```

V2:

```text
Compute Skinning
GPU Pose Sampling
Compressed Pose
Retarget V2
Motion Warping
Inertialization
Sync Group
Pose Search
```

---

# XLVII. Compute Skinning

```text
Bone Matrix Buffer
+
Bind Pose Vertex Buffer
↓
Compute Skinning
↓
Skinned Vertex Buffer
```

Suitable for cases requiring repeated reuse of skinned vertices:

```text
Depth
Shadow
Main
Outline
Motion Vector
```

The runtime selects based on:

```text
Pass Count
Vertex Count
GPU Capability
Memory Budget
```

Select:

```text
Vertex Skinning
or
Compute Skinning
```

Do not force all characters to use compute.

---

# XLVIII. GPU Pose Sampling

Large numbers of NPCs:

```text
Animation Clip Data
↓
GPU Sampling
↓
Bone Pose / Skin Matrix
↓
Skinning
```

Gameplay-authoritative elements:

```text
Root Motion
Animation Event
Hit Window
```

are still managed by CPU / Gameplay timing.

GPU event readback must not become gameplay authority.

---

# XLIX. Compressed Pose Storage

V2 may add:

```text
CompressedTRS
QuantizedTRS
DualQuaternion
```

Canonical runtime interface:

```text
AnimationPoseStorage
```

Consumers do not depend on the specific compression method.

Platform profiles may select different formats.

---

# L. Motion Warping

Character animation may use:

```text
Animation Root Motion
+
Target Transform
↓
Motion Warp
↓
Adjusted Root Motion
↓
CharacterMotor
↓
CharacterController Resolve
```

Use cases:

```text
Vault
Mantle
Execution
Attack alignment
Door interaction
Climb
```

Physics resolution remains the final authority.

---

# LI. Inertialization / Sync Group

The Animation Graph adds:

```text
SyncGroup
Marker Sync
Inertial Blend
```

Reduce:

```text
Long crossfade
Pose popping
Locomotion phase mismatch
```

---

# LII. Pose Search / Motion Matching

V2 establishes a general-purpose:

```text
PoseDatabase
FeatureExtractor
PoseSearch
```

Motion Matching:

```text
△ Optional Framework
```

Reasons:

- High asset authoring cost.
- Not suitable for every type of game.
- The Engine should support it, but it is not the only character animation workflow.

The Editor provides:

```text
Pose DB Builder
Feature Visualization
Query Debug
Trajectory Debug
```

---

# LIII. Physics V2

CPU Gameplay Truth remains Jolt.

V2 strengthens:

```text
Physics LOD
GPU Cloth
GPU Debris
Deferred Query
Destruction optional
```

---

# LIV. Physics LOD

Distance / importance:

```text
Near
→ Full Character / RigidBody

Mid
→ Reduced update / simplified collider

Far
→ Sleeping / proxy / no dynamic simulation
```

Switching must be managed by an explicit policy.

Important gameplay bodies must not be implicitly placed into approximation.

---

# LV. GPU Cloth V2

Upgrade the V1 foundation:

```text
Cloth Asset
↓
Cooked Constraint Data
↓
GPU Simulation
↓
Collision Proxy
↓
Skin / Render
```

Gameplay does not depend on cloth particle results.

Collision proxies may be:

```text
Capsule
Sphere
SDF
Simplified Mesh
```

---

# LVI. Destruction / Fracture

```text
△ Optional Module
```

Authoring:

```text
Mesh
↓
Fracture Tool
↓
Chunk Graph
↓
Cooked Destruction Asset
```

Runtime:

```text
Gameplay state
→ authoritative coarse destruction

Visual fragments
→ GPU / pooled simulation
```

Avoid making every fragment a Scene Entity.

---

# LVII. Runtime UI V2

V1 UI already has Retained Mode, Layout, Input, and WorldSpace.

V2 adds:

```text
Flex Layout
Advanced Grid
RichText
StyleSheet
Theme
Accessibility
RenderTexture Surface UI
Timeline Animation Integration
```

---

# LVIII. Flex-like Layout

Support:

```text
Row / Column
Grow
Shrink
Basis
Gap
Wrap
Alignment
Justify
```

However, do not directly reproduce the complete CSS runtime.

The Engine defines:

```text
UIFlexStyle
```

Cook into compact computed style data.

---

# LIX. Advanced Grid Layout

Support:

```text
Fixed Track
Auto Track
Fraction Track
Row / Column Span
Gap
```

Used for:

```text
Inventory
Skill grid
Settings
Complex panel
```

---

# LX. RichText

V2:

```text
RichTextElement
```

Support:

```text
Style span
Color
Font
Size
Inline Image
Icon
Link
Localization parameter
```

Parsing occurs in the content/build or cache layer to avoid parsing markup every frame.

---

# LXI. UI StyleSheet / Theme

```text
UIStyleSheet
↓
Selector / StyleClass
↓
Computed Style
```

Do not pursue full browser CSS.

Support:

```text
Type
Class
State
Theme Variable
```

For example:

```text
.primary-button
.danger
:hover
:disabled
```

Cook / runtime perform fast style resolution.

---

# LXII. RenderTexture Surface UI

V1:

```text
WorldSpace Direct Geometry
```

V2 adds:

```text
UIDocument
↓
Offscreen UI Render
↓
RenderTexture
↓
Mesh / Material
```

Uses:

```text
Curved Screen
Monitor
Vehicle dashboard
3D terminal
```

Input:

```text
World Ray
↓
Mesh UV
↓
UIDocument coordinate
↓
Normal UI Hit Test
```

---

# LXIII. Offscreen WebView

```text
△ Platform-dependent
```

Architecture:

```text
WebView
↓
Offscreen Surface
↓
GPU Texture
↓
Runtime UI / World Mesh
```

If the platform's native WebView does not support reliable offscreen capture:

```text
Capability = Unsupported
```

Do not pretend to provide normal support using an extremely expensive CPU screenshot path.

---

# LXIV. Accessibility Foundation

V2 Runtime UI adds:

```text
Semantic Role
Accessible Name
Accessible Value
Focus Order
Text Scale
High Contrast Hook
Reduced Motion Hook
```

Platform adapters then connect to:

```text
iOS Accessibility
Android Accessibility
Desktop accessibility API
```

V2 is not required to implement every platform's complete feature set at once, but the runtime semantic tree must exist.

---

# LXV. Web / Native UI Input V2

Continue using:

```text
InputLayer → UILayer Matrix
```

Add:

```text
Accessibility Focus
Remote Control Focus
Multiple UI User
Surface UI Pointer
```

Native overlays and GPU UI must still use single-owner routing.

---

# LXVI. Audio V2

The audio runtime retains Backend abstraction.

V2:

```text
Room / Portal Acoustics
HRTF / Spatial Profile
Convolution Reverb
Advanced Occlusion
Audio Authoring Graph V2
Middleware Backend optional
```

---

# LXVII. Room / Portal Acoustics

Directly utilize the World Room / Portal graph:

```text
Listener Room
↓
Portal Path
↓
Transmission
↓
Occlusion
↓
Reverb Send
```

Avoid performing multiple physics raycasts per frame for every sound source.

Physics raycasts may be used for:

```text
Near-field refinement
```

---

# LXVIII. Audio DSP Graph

Provide a constrained, safe authoring graph:

```text
EQ
Filter
Compressor
Limiter
Delay
Reverb Send
Spatializer
```

Runtime audio thread:

```text
No allocation
No lock
No file IO
```

The rules remain unchanged.

---

# LXIX. Cinematic / Timeline Framework

V2 formally adds the complete system not yet established in V1:

```text
Timeline
```

This is not an Animation State Machine.

Timeline is:

```text
Time-based Multi-System Sequencing
```

---

# LXX. Timeline Asset

```text
TimelineAsset
├─ Camera Track
├─ Transform Track
├─ Animation Track
├─ Audio Track
├─ Event Track
├─ Material Track
├─ UI Track
├─ Data / Parameter Track
└─ Custom Plugin Track
```

Support:

```text
Scrub
Play
Pause
Seek
Loop
Section
Blend
Nested Timeline
```

---

# LXXI. Timeline Runtime

```text
TimelinePlayer
↓
Evaluate at Time
↓
Track Outputs
↓
Presentation Commands
```

Tracks do not directly hold raw engine pointers.

Use:

```text
ObjectBindingID
Entity UUID / Runtime Binding
PropertyID
Resource Handle
```

Editor scrubbing does not need to start the complete Gameplay simulation.

---

# LXXII. Camera Rig V2

The Camera Framework adds:

```text
CameraRig
├─ Follow
├─ LookAt
├─ Orbit
├─ Rail
├─ Shake
├─ Noise
├─ Collision
└─ Blend
```

Timeline can drive the Rig.

Gameplay can also drive it.

The Camera Rig is not hard-bound to Timeline.

---

# LXXIII. Editor V2

The V1 Editor can already create games.

V2 goals:

```text
Large Team
Large World
Diffable Content
Headless Automation
Remote Device Workflow
```

---

# LXXIV. Clang AST Reflection Generator

V1:

```text
Macro / constexpr producer
```

V2:

```text
Clang AST Header Tool
↓
Canonical Metadata Schema
```

Consumers remain unchanged:

```text
Serialization
Inspector
Prefab
Networking
AI Tool
Property Binding
```

Formal:

```text
Producer Changes
Consumer Contract Does Not
```

Tool output is deterministic.

CI:

```text
Duplicate TypeID
Duplicate PropertyID
Schema Break
Nondeterministic Output
```

All are hard failures.

---

# LXXV. Externalized World Entity Files

Large Scenes should not consist solely of one enormous monolithic authoring file.

V2 supports:

```text
Scene Header
+
External Entity Records
```

For example:

```text
Town.scene
Town/Entities/uuid-A.entity
Town/Entities/uuid-B.entity
...
```

Uses:

```text
Git merge conflict reduction
Large World partial load
Editor checkout
Incremental cook
```

After runtime cooking, they are still converted into compact cell blobs.

Do not let the shipping runtime scan hundreds of thousands of authoring entity files.

---

# LXXVI. Scene Diff / Merge

The V2 Editor provides structural diff:

```text
Entity Added / Removed
Component Added / Removed
Property Changed
Hierarchy Change
Reference Change
Prefab Override Change
```

It must not perform only plain-text diff.

Output:

```text
Ours
Theirs
Base
```

Support interactive merge.

---

# LXXVII. Prefab Conflict / Rebase UI

Prefab V2 tools:

```text
Prefab Asset Changed
↓
Instance Overrides
↓
Rebase
↓
Conflict Detection
```

The UI displays:

```text
Base
New Base
Instance Override
Resolved Value
```

Provide explicit handling for:

```text
Added child
Removed child
Component replacement
Property rename / migration
```

---

# LXXVIII. Editor Commandlet / Headless Mode

The Editor executable or tool executable supports:

```text
--headless
--command=<...>
```

Commands:

```text
Import
Cook
Validate
BuildHLOD
BuildNav
BuildProbe
RunTests
Package
GenerateReflection
```Let CI not depend on GUI automation.

---

# Seventy-Nine, Remote Device Inspector

Editor can connect to:

```text
Android device
iOS device
Desktop build
Dedicated server
```

View:

```text
Scene / Entity summary
Memory
Streaming
Input
Audio
Physics
Network
Profiler
Logs
CVars
```

Shipping builds are disabled by default or require a secure dev entitlement.

---

# Eighty, Source Control Provider

Editor is not hard-bound to Git.

```text
ISourceControlProvider
```

Can provide:

```text
Git
Perforce
Custom
None
```

Editor uses:

```text
Status
Checkout if required
Add
Delete
Move
Diff
History link
```

The Git workflow does not require checkout.

---

# Eighty-One, Asset Pipeline V2

V1:

```text
Importer
Cook
Asset DB
Bundle
Streaming
```

V2:

```text
Content-addressable DDC
Shared DDC
Import Worker
Distributed Cook
Incremental Patch
```

---

# Eighty-Two, Content-Addressable DDC

Key:

```text
Source Content Hash
Importer ID
Importer Version
Settings Hash
Platform
Feature Profile
Engine Build / Relevant Cooker Version
```

Value:

```text
Derived Artifact
Metadata
Dependency Hashes
```

Same input:

```text
→ same output key
```

---

# Eighty-Three, Shared / Remote DDC

Local:

```text
L1 Local Cache
```

Remote:

```text
L2 Shared DDC
```

Process:

```text
Lookup L1
↓ miss
Lookup L2
↓ miss
Build
↓
Store L1
↓
Upload L2
```

Remote DDC failure:

```text
Build still works locally
```

Network services must not become a single point of failure that makes development completely unavailable.

---

# Eighty-Four, Import Worker Process

High-risk importers:

```text
FBX
Image codec
Third-party converter
```

Can execute in an independent process:

```text
ImportWorker
```

Importer crash:

```text
Editor survives
↓
Import marked failed
↓
Previous valid runtime artifact preserved
```

---

# Eighty-Five, Distributed Build Worker

Unified worker protocol:

```text
Task
Input Hash
Tool Version
Platform Profile
Output Hash
```

Candidates:

```text
Shader Compile
Texture Cook
Mesh Cook
HLOD
Nav
Probe
DataTable
Package Chunk
```

Workers do not directly modify the authoritative state of the Asset DB.

The Coordinator verifies the output hash before committing.

---

# Eighty-Six, Incremental Patch Build

V2 Content Build:

```text
Previous Manifest
vs
Current Manifest
↓
Changed Assets
Changed Bundles
Changed Cells
Changed Tables
↓
Patch Manifest
```

Supports:

```text
Add
Replace
Retire
```

Does not perform native executable hot patching.

---

# Eighty-Seven, DataTable V2

V1 Runtime can use typed immutable tables.

V2:

```text
.tablebin
Packed Memory Block
Memory Mapping
Data Overlay
LiveOps Layer
```

---

# Eighty-Eight, Packed Runtime Table

```text
Header
Rows
Primary Index
Secondary Index
Sorted Views
Group Pool
Array Pool
String Pool
Derived Data
```

Can use:

```text
Single / Few allocations
or
Memory-mapped read-only block
```

C++ / Zig views do not expose STL pointers.

---

# Eighty-Nine, Data Overlay

Live configuration can use:

```text
Base Table
+
Patch Overlay
↓
Resolved Table Generation
```

Still follows:

```text
Immutable after finalize
```

Update:

```text
Build N+1
↓
Validate
↓
Atomic Registry Swap
↓
Old Generation remains pinned until refs drain
```

In-place row mutation that causes a thread race is not allowed.

---

# Ninety, General Serialization V2

The cooked binary format is upgraded to:

```text
Relocatable
Versioned
Endian-defined
Pointer-free
```

Goals:

```text
Fast load
Memory map where appropriate
Skip unknown optional section
Schema migration at cook/editor
```

Shipping runtime does not bear the responsibility of migrating arbitrary historical authoring formats.

---

# Ninety-One, File System / IO V2

Add:

```text
IO Batch
Read Coalescing
Priority Inheritance
Cancellation
Streaming Trace
Optional Direct IO backend
```

Asset Streaming can submit:

```text
IORequestBatch
```

rather than issuing a large number of tiny read syscalls.

---

# Ninety-Two, Package / Plugin V2

Project package system:

```text
Package Manifest
Version
Dependency
Optional Feature
Platform Filter
Editor-only
Runtime
```

Lock:

```text
Project.lock
```

Guarantees that CI and other development machines use the same plugin / package versions.

---

# Ninety-Three, Platform V2

Add officially:

```text
Linux Headless
Linux Desktop △
```

Headless Linux:

```text
✅ V2 Networking / Server required
```

Linux Desktop:

```text
△
```

Enable the Vulkan desktop backend if required by the product.

WebGPU / WASM:

```text
△ R&D
```

Not included in the V2 release gate.

Console:

```text
△ SDK / business-dependent
```

The Engine interface remains portable, but completion is not pretended without an SDK.

---

# Ninety-Four, Save / Cloud V2

V1 Save:

```text
Local Slot
Profile
Migration
Atomic Write
Recovery
```

V2:

```text
Cloud Save Adapter
Conflict Metadata
Cross-device Revision
Server-authoritative Boundary
```

The cloud backend is implemented as a plugin.

The core only defines:

```text
Revision
Timestamp
DeviceID
Content Hash
Conflict State
```

Engine does not automatically choose which save wins.

Gameplay / Product policy determines this.

---

# Ninety-Five, Localization V2

V1 has completed the locale / ICU foundation.

V2 adds:

```text
Remote Localization Pack
DLC Locale Bundle
Localized Voice Pack
Pseudo Localization
Localization Coverage Report
```

CI:

```text
Missing Key
Unused Key
Missing Font Glyph
Placeholder mismatch
Plural form missing
```

---

# Ninety-Six, Profiler / Diagnostics V2

V2 turns the profiler into a cross-process / remote tool.

```text
Trace Producer
↓
Local Ring
↓
Stream / File
↓
Editor Profiler
```

Events:

```text
CPU Span
Job
GPU Pass
RenderGraph
IO
Asset
Streaming
Network
Physics
Animation
AI
Audio
Memory
```

---

# Ninety-Seven, Unified Trace ID

Used across subsystems:

```text
FrameID
WorldID
EntityID when safe
JobID
AssetID
CellID
NetworkEntityID
```

For example, a single hitch can be traced through:

```text
Cell Requested
↓
IO
↓
Decompress
↓
GPU Upload
↓
HLOD Switch
↓
Frame Spike
```

---

# Ninety-Eight, Runtime Developer Console V2

V1 developer console upgraded with:

```text
Command
CVar
Watch
Remote Command
Role / Permission
```

Remote server build:

```text
Readonly
Developer
Admin
```

Permissions must be restrictable.

Shipping default:

```text
disabled
or
authenticated restricted mode
```

---

# Ninety-Nine, LiveOps / Remote Content

V2 officially supports:

```text
Remote Content Manifest
DataTable Overlay
Localization Pack
Asset Bundle Patch
Event Configuration
```

Still prohibited:

```text
Native DLL / dylib / executable remote content update
```

Gameplay native module updates still require a normal App / executable update.

---

# One Hundred, Feature Flag System

V2 Project Settings adds:

```text
FeatureFlag
```

Types:

```text
Build-time
Cook-time
Runtime Data-driven
Server-authoritative
```

Feature flags should not be scattered throughout gameplay as arbitrary strings.

They can be managed through schemas / IDs.

---

# One Hundred One, Security Boundary

Because Network / LiveOps are added in V2, formally establish:

```text
Untrusted Network Data
Untrusted Remote Content Manifest
Untrusted Web Content
Untrusted Save / User Data
```

All parsers:

```text
Bounds Checked
Size Limited
Version Checked
No raw pointer serialization
```

Remote manifests must have:

```text
Signature / Integrity verification
```

Specific cryptographic implementations use mature libraries; cryptographic primitives must not be implemented from scratch.

---

# One Hundred Two, Performance Budget V2

Each Platform Profile includes more than a Quality Tier.

Add:

```text
PerformanceBudgetProfile
├─ CPU Frame Budget
├─ GPU Frame Budget
├─ Draw Budget
├─ Visible Instance Budget
├─ Animation Budget
├─ Physics Budget
├─ AI Budget
├─ Navigation Budget
├─ RAM
├─ VRAM
├─ Streaming IO
└─ Network Bandwidth
```

Subsystems can:

```text
Request
Observe
Degrade
Recover
```

rather than hardcoding independently.

---

# One Hundred Three, Scalability Governor

V2 can add:

```text
ScalabilityGovernor
```

Inputs:

```text
GPU time
CPU time
Memory Pressure
Thermal
Battery
Frame target
```

Outputs:

```text
Dynamic Resolution
Shadow Budget
Vegetation Distance
VFX Budget
Animation LOD
AI LOD
Streaming aggressiveness
```

However:

```text
Gameplay Authority
```

must not be arbitrarily changed by presentation scalability.

---

# One Hundred Four, Thermal / Mobile V2

Mobile can use:

```text
Thermal State
Battery State
Sustained GPU Time
```

to enter:

```text
Normal
Warm
Hot
Critical
```

The Performance Profile provides the downgrade policy.

Avoid lowering settings only after FPS has dropped.

---

# One Hundred Five, Editor Quality / Device Preview

Editor can:

```text
Preview Device Profile
```

For example:

```text
Android Low
Android High
iPhone class
Desktop Mid
Desktop Ultra
```

Preview:

```text
Texture Residency
Shadow
LOD
UI Safe Area
Dynamic Resolution target
Feature Strip
```

This is not limited to changing a single graphics quality dropdown.

---

# One Hundred Six, V2 Project Migration

V1 Project upgrade to V2:

```text
Project Copy / Branch
↓
Migration Scan
↓
Scene / Prefab / Metadata Migration
↓
Rebuild DDC
↓
Rebuild HLOD / Nav / Shader
↓
Validation
```

Do not directly overwrite the only project copy.

Editor provides:

```text
Migration Report
```

Listing:

```text
Changed Schema
Deprecated Setting
Plugin ABI mismatch
Missing migration
Rebuild required
```

---

# One Hundred Seven, ABI / Plugin Migration

The V2 major version may update the internal ABI.

However, Plugins handshake using:

```text
Plugin API Version
Engine ABI Hash
Build Configuration
Platform
Architecture
```

Mismatch:

```text
Reject Load
```

It must not be discovered only after a crash.

Stable C Gameplay ABI:

```text
Maintain versioned compatibility strategy
```

However, a major schema does not guarantee that binary recompilation is completely unnecessary.

---


---

# V2 Construction Milestones（Implementation Milestones）

> V2 is established on the premise that **all V1 Gates have passed**.
> V2 does not rewrite the core; the construction focus is first to stabilize “Production Metadata / Toolchain,” then expand toward GPU-Driven, Large World, Networking, and advanced Gameplay Frameworks.

## ✅ V2-M0 — V1 → V2 Migration / Production Baseline

> **Repository status: accepted (portable gate).** `Tools/Migration/ScanV1Project.py` audits the canonical module schema, gameplay ABI, plugin manifests, and required Development/Shipping profiles. Its stable content fingerprint is the reference-project snapshot and regression-baseline identity; `build.v2_migration_scanner` proves deterministic output and actionable failure reporting. Native target performance remains a target-host gate.


Construction:

```text
V1 Project Migration Scanner
Plugin / Package ABI Audit
Schema Audit
Build Profile Audit
Performance Baseline
Reference Project Snapshot
```

**Gate:**

```text
✓ V1 Project can still build normally without enabling any V2 feature
✓ Migration Report can list schema / plugin / rebuild requirements
✓ V1 benchmark becomes the V2 regression baseline
```

---

## ✅ V2-M1 — Clang Reflection / DDC / Headless Toolchain

> **Repository status: accepted (portable gate).** `Tools/Production/NexoraTool.py` emits sorted
> canonical metadata from Clang's JSON AST, stores immutable content-addressed artifacts, isolates
> each import in a worker process, and exposes CI-safe validate/import/cook commandlets. Versioned
> external entity manifests and deterministic structural JSON diffs provide the scene foundation;
> `build.v2_production_toolchain` covers deterministic output, worker crashes, cache reuse, and the
> headless cook path.

Do first:

```text
Clang AST Reflection Generator
Canonical Metadata Output
Content-addressable DDC
Import Worker Process
Headless Commandlet
Externalized World Entity Files
Structural Scene Diff foundation
```

Reason: Subsequent Networking Schema, Distributed Cook, and Large World Build all depend on stable metadata and headless tools.

**Gate:**

```text
✓ Reflection output deterministic
✓ Import worker crash does not bring down the Editor
✓ Headless Cook / Validate can run in CI
✓ DDC same input → same artifact hash
```

---

## ✅ V2-M2 — GPUScene / Render Extraction V2

Construction:

```text
GPUScene
Stable GPU Object Slot
Dirty Update
Previous Transform
Bounds
Mesh / Material ResourceIndex
Visibility Flags
LOD Metadata
Fence-safe retirement
```

Do not implement complete GPU culling yet.

**Gate:**

```text
✓ CPU extraction can stably update GPUScene
✓ Destroy / reuse does not produce GPU stale slots
✓ CPU reference path and GPUScene rendering can be compared
```

Delivered evidence: `GPUScene` provides stable generational object slots, categorized deterministic
dirty uploads, current/previous transforms, bounds, mesh/material resource indices, visibility and
LOD metadata, and fence-safe retirement. Its deterministic CPU reference snapshot permits complete
identity and render-data comparison before GPU culling is enabled. Contract tests cover create,
update, destroy/reuse, stale handles, dirty batches, transform history, fence reclamation, and the
reference snapshot.

---

## V2-M3 — GPU-Driven Rendering

Current evidence: the deterministic CPU reference implements frustum/distance/LOD culling,
conservative Hi-Z with explicit invalidation, visible-instance compaction, material/mesh/LOD
classification, and indirect-command generation. The portable command contract now records compute
dispatch and indirect drawing, compares backend output with the CPU reference, tracks normal-path
readback diagnostics, and makes RenderGraph emit explicit compute/graphics ownership barriers.
Linux Vulkan now has the complete frustum/distance/LOD/Hi-Z/compaction/classification/indirect-generation implementation. Its Slang-enabled RenderGraph test runs on Mesa lavapipe, requires native backend availability, and compares all bounded output against the CPU reference before indirect drawing. GitHub Actions run `36609837931` passed the full Linux Development configure/build/CTest gate as well as the Linux shipping, package/evidence, sanitizer, and TSan build-contract job; Phase 2 Linux Vulkan acceptance is complete. The indirect record is fixed once as a shared C++/Slang 36-byte ABI with a common Vulkan/D3D12/Metal non-indexed draw prefix; backends may not redefine it. D3D12 execution now has a local Windows target-host comparison record; Metal execution and full target-tier parity remain open.
[V2-M3_GPU_Driven_Native_Execution_Plan.md](V2-M3_GPU_Driven_Native_Execution_Plan.md) plans the
remaining work in phases, verified against the actual per-backend `Dispatch`/`DrawIndirect`
coverage in source; Phases 1a/1b and Linux Vulkan Phase 2 are accepted, while D3D12 target execution is recorded on the local Windows host and Metal target execution remains open.

Order:

```text
Compute Frustum Culling
↓
GPU Distance / LOD
↓
Hi-Z
↓
Instance Compaction
↓
Material / PSO Classification
↓
Indirect Command Generation
↓
Async Compute Integration
```

Then add:

```text
Temporal Upscaler Interface
Compute Skinning
Meshlet metadata
```

**Gate:**

- ✅ The portable command path batches large instance sets instead of issuing one CPU draw per
      object.
- [ ] Native DX12 / Vulkan / Metal target-tier parity is demonstrated on target hosts.
- ✅ Contract diagnostics verify that the normal portable path performs no GPU readback.
- ✅ RenderGraph owns queue transitions, barriers, and resource lifetime in the portable contract.
- ✅ The CPU fallback performs deterministic correctness comparison with recorded backend output.

Checked items are repository-level contract evidence. V2-M3 is accepted only after the remaining
native target-host parity item passes; therefore the milestone stays open and overall V2 progress remains 46%.

---

## ✅ V2-M4 — Large World V2

The portable implementation now delivers deterministic adaptive hierarchy generation, CellGroups, fixed-grid/explicit 3D volume partitioning, quantized origin rebasing that preserves absolute gameplay identity, ready-gated HLOD V2/deterministic impostors, persistent delta materialization, and a changed-region headless partition commandlet. The Linux gates below provide repository acceptance evidence.

Construction:

```text
✅ Adaptive Quadtree Cell Generation
✅ Hierarchical Cell Group
✅ 3D Volume Partition
✅ World Origin Rebasing
✅ HLOD V2
✅ Impostor
✅ Persistent Cell Delta
✅ World Partition Commandlet
```

**Gate:**

```text
✅ Origin rebase is invisible to gameplay identity
✅ Partition build deterministic
✅ HLOD switch does not produce holes
✅ Persistent cell unload/reload state is correct
✅ Changed regions can be incrementally rebuilt
✅ Character does not lose Collision when crossing Adaptive/3D Partition Cell boundaries（Occupied Cell Pinned extended to V2 Partition）
```

---

## ✅ V2-M5 — Dedicated Server / Transport Foundation

Portable implementation now provides a `linux-headless` preset that configures only the renderer-free server closure, caller-owned loopback and simulated `INetTransport` pairs, a portable socket-provider boundary, UDP-oriented datagrams, protocol/build handshake rejection, explicit channel semantics, and deterministic seeded loss/latency/jitter simulation. The server owns fixed-step scheduling, bounded graceful drain, admission, per-client packet/byte budgets, ordered replay capture, and canonical state hashes. Headless acceptance covers a 4,096-input malformed corpus, exact simulation timing, deterministic traces, 10,000 reconnect/disconnect cycles, and both declared and configured-target dependency closures. ✅ Linux native reference transport now adds nonblocking IPv4/IPv6 UDP, bounded reliable ACK/retry/ordering, heartbeat liveness, and optional OpenSSL DTLS 1.2 PSK/AES-GCM. Separate-process tests cover real handshake, encrypted maximum-size application exchange and disconnect. Native tests also cover loss/reordering, backpressure/reconnect, identity rejection, tampering/replay and unavailable-backend rejection. See [native acceptance](../../Tests/Network/native-transport-acceptance.md). ✅ Connection wire v2 adds nonce-pair session isolation with four-stage challenge admission, idempotent duplicate controls, bounded retry/deadlines and failure on unavailable entropy. Portable, UDP and DTLS tests reject delayed old unreliable packets and control replay without resetting active inboxes or sequences, including recreated Connection objects. Both peers must upgrade; public freshness tags do not replace DTLS authentication. Additional target-platform acceptance, host/listener/key provisioning and production physics prediction integration remain open; this does not certify production deployment.

Do first:

```text
Headless Linux Profile
INetTransport
UDP-oriented transport
Connection
Handshake
Protocol Version
Build ID
Channel Semantics
Packet Simulation
```

Do not implement Prediction first.

**Gate:**

```text
✅ Linux headless server has no Renderer dependency
✅ Client / Server connect / disconnect is stable
✅ Loss / latency / jitter simulator is available
✅ Protocol mismatch clean reject
✅ Malformed handshakes are rejected without accepting user traffic
✅ Seeded simulation traces are deterministic in headless tests
✅ 10,000 reconnect / disconnect cycles reset per-session state
✅ Fixed-step ownership, bounded catch-up, admission, budgets, and graceful drain are deterministic
✅ Packet replay capture and canonical server state hash are repeatable
✅ Portable socket-provider contract precedes native adapters
```

---

## ✅ V2-M6 — Replication / Interest / Prediction / Replay

> **✅ Character physics prediction Linux reference accepted (2026-12-04):**
> Optional NetworkIntegration joins bounded session-scoped input history to actual Runtime motor,
> controller and collision state correction/replay. Strict server ticks/acks and canonical command/
> correction payloads preserve transactional publication. The existing motor no longer feeds
> resolved planar velocity back into locomotion, preventing walk acceleration and release drift. Network and Runtime retain independent
> dependency boundaries; the declared graph now has 33 acyclic modules. Native UDP/DTLS and eight
> profile graph/strip cases passed at `b02d442f` in manual Cloud Action `47255917761`:
> client35/headless16 per link mode, 102 required executions without skips/failures/errors. See
> [scope and validation](../../Tests/Runtime/character-prediction-validation.md). Full production
> physics, historical/dynamic-world rollback, Jolt, non-Linux/device and physical acceptance remain open.

✅ V2-M6 is complete for the portable reference scope: server-authoritative generational identities; versioned, cross-build-hashed schemas; deterministic snapshots; baseline delta compression; connection-scoped interest; dirty-generation dormancy with per-connection acknowledgement and re-entry baseline invalidation; sequenced client prediction; authoritative reconciliation with pending-input replay; and versioned network replay logs. Headless tests provide acceptance evidence for malformed/truncated rejection, baseline expiry, non-global interest, dormant wake-up, connection isolation, deterministic simulation under test latency, and replay-based reproduction. Additional native target-platform acceptance, production transport hosting/session integration and production physics backend prediction remain separate backend/integration gates.

Order:

```text
NetworkEntityID
↓
Replication Schema Codegen
↓
Snapshot
↓
Delta Compression
↓
Interest
↓
Dormancy
↓
Prediction
↓
Reconciliation
↓
Replay
```

**Gate:**

```text
✅ Client / Server local EntityID can be completely different
✅ Interest does not perform global replication
✅ Character prediction is playable under test latency
✅ Reconciliation can replay pending input
✅ Replay is sufficient to reproduce network bugs
```

---

## V2-M7 — Navigation / Crowd / AI V2

> **✅ Background policy jobs Linux reference accepted (2026-12-04):** Core-only JobPolicyRuntime
> owns synchronous providers, bounded active/latest-pending/retired work and immutable observations.
> Cancellation, strictly increasing reset/model epochs and ordered-agent checks suppress old results;
> source observation ticks survive completion and common-cache reuse. Portable gated-worker tests
> and actual CPU ONNX jobs passed in both closures at `b67594da` in manual Cloud Action
> `47267666841`:40client/21headless per link mode,122 executions without skips/failures/errors. See [contract and validation](../../Tests/AI/policy-jobs-validation.md).
> GPU, production model deployment, distributed training and full V2-M7 remain open.

> **✅ Real CPU ONNX policy Linux reference accepted (2026-12-04):**
> Optional AIInference owns actual CPU ONNX sessions, immutable model/config identity and validated
> dynamic-batch float32 observation/score tensors, mapping finite score argmax into common AIAction.
> Existing fallback caches now match ordered agents and policy ID/version. AI remains Core-only;
> the34-module graph retains renderer-free headless support. Real inference/self-play/failure and
> eight configured profiles plus missing-SDK refusal passed at `27ca7485` in manual Cloud
> Action `47260908312`: client38/headless19 per link mode,114 executions without skips/failures/errors;
> all four SDK receipts matched the pinned archive/file hashes.
> See [contract and validation](../../Tests/AI/onnx-policy-validation.md). GPU inference,
> trained-policy quality, production model provisioning and distributed training remain open.

> **✅ Runtime-cell navigation Linux reference accepted (2026-12-04):** The optional
> AIIntegration owner connects actual StreamingManager grants/occupied pins to cooked Core-job
> reads, with occupied/nearby deterministic quota, bounded retirement, stale path gates and
> explicit failed-load retry. Runtime and core AI acquire no reverse dependency. Both client link
> modes passed the new case in manual Build 47156396622 at `fb26d3b8`; the selected four-profile
> matrix passed 88 executions with no skips/failures (28 client / 16 headless per link mode). See
> [source-bound native evidence](../../Tests/Runtime/navmesh-cell-streaming-validation.md).
> Recast/import, dynamic revisions/obstacles and production V2-M7 gates remain open.

> **✅ Cooked mesh streaming Linux reference accepted (2026-12-04):** Versioned bounded triangle
> tiles, actual directory/Core read-decode jobs, common-edge portals, atomic topology replacement/
> unload and generation-checked surface corridors passed `ai.navmesh_streaming` in all four
> selected Linux profiles at the source above. File/cancellation/worker lifetime, quotas, seam gaps
> and same-size replacement staleness are covered; see
> [validation evidence](../../Tests/AI/navmesh-streaming-validation.md). Recast cooking, dynamic
> obstacles and production V2-M7 acceptance remain open.

> **Implementation status: In progress.** The first portable vertical slice adds a renderer-free
> `NexoraAI` module with hierarchical region/node routing, a hard-budget navigation query scheduler,
> generic influence/cost fields, intent-only local crowd avoidance, deterministic Utility AI,
> relevance-based perception/decision/navigation LOD with dormant far agents, a framework-neutral
> batched `IPolicyRuntime` sharing the common `AIAction`, and a synchronous self-play reset/step
> bridge. The `ai.v2_m7_navigation_crowd_policy` contract test queues 5,000 navigation requests
> against a 32-query-per-tick budget and checks 5,000 far-agent phase staggering. The optional
> `NexoraAIIntegration` module projects valid AI `CharacterIntent` locomotion into Runtime's
> horizontal motor input while preserving both modules' dependency boundaries.
> ✅ The Core JobSystem adapter now provides bounded async navigation dispatch, owned topology
> snapshots, queued/running cancellation and caller-thread stale/failure publication.
> `ai.navigation_jobs` checks concurrency/lifetime contracts and 5,000 queries on four workers; see
> [acceptance evidence](../../Tests/AI/navigation-jobs-acceptance.md) for validation status. Production
> NavMesh production streaming and model deployment/GPU inference remain open. A portable multi-world self-play
> coordinator now derives deterministic world seeds, bounds worlds serviced per tick, rotates service
> fairly, isolates per-world deferred-policy caches, and contains environment failures. Production
> training and distributed orchestration remain open, so V2-M7 is not yet accepted.

Construction:

```text
Hierarchical Navigation
Navigation Query Scheduler
Crowd
Utility AI
Perception LOD
Influence / Cost Field
Learned Policy Runtime Interface
Self-play Bridge
Budgeted Multi-world Self-play Orchestrator
```

**Gate:**

```text
✓ Thousands of AI agents do not perform synchronous pathfinding in the same frame
✓ Far AI can be throttled / dormant
✓ Crowd outputs CharacterIntent and does not directly modify Transform
✓ Learned Policy can be consumed through the same Action Interface
```

---

## V2-M8 — Animation V2

> **✅ Native compute skinning cloud reference accepted (2026-12-04):** Optional GpuSkinning
> consumes actual CharacterPoseRuntime affine palettes/four-influence meshes, packs inverse-transpose
> normals into a shared fixed ABI and dispatches real RHI compute with owning output/fence retention.
> Vulkan/DX12/Metal add bounded artifact/buffer admission; validation never simulates it. Animation
> remains Foundation-only and no root-motion authority moves to GPU. The39-module graph retains
> default-OFF/Shipping/headless stripping. Regular cloud174 cases and focused Linux/Windows native
> software/macOS C++/offline Metal28 cases passed at `211065da` in manual Action `47293750627`,
> 202 executions with zero selected skips/failures/errors. Four profiles executed real native software
> compute; two macOS profiles compiled actual offline Apple Metal shaders. See [contract and validation](../../Tests/GpuSkinning/gpu-skinning-validation.md).
> Metal device execution, physical quality/performance, GPU pose sampling, general draw/editor/cook/
> plugin integration and full V2-M8/GFX remain open.

> **✅ CPU Motion Matching Linux reference accepted (2026-12-04):** Optional
> MotionMatching owns canonical PoseSearch data, compressed clips/root tracks and CharacterPoseRuntime.
> Explicit cadence/hold/improvement/tag policy selects playback; interrupted inertial correction
> produces in-place CPU palettes while separate clip-space intervals preserve gameplay root authority.
> Tick/generation and transactional failure/reset guards prevent replay or partial publication.
> The35-module graph preserves both Foundation-only modules and Runtime independence. Native
> selection/history/root/motor cases passed both client link modes at `43180c58` in manual Cloud
> Action `47270731272`; ten optional graphs passed all four profiles,44client/22headless per link mode,
> 132 executions without skips/failures/errors.
> See [contract and validation](../../Tests/MotionMatching/motion-matching-validation.md). GPU,
> production cook/streaming/event adapters, locomotion quality and full Motion Matching/V2-M8 remain open.

> **✅ Frozen warp/Motor Linux reference accepted (2026-12-04):** Optional
> AnimationIntegration owns the frozen translation window, CPU pose history and root-authority
> motor. Strict tick identity, zero-time bootstrap/seek, StreamingPending freeze/resume and
> collision/error reporting preserve actual movement authority. An additive Motor refusal channel
> prevents invalid math from silently advancing animation time. Animation remains Foundation-only;
> Runtime has no reverse Animation dependency. The new native case and eight-profile graph/strip
> check passed at `88e80674` in manual Cloud Action `47249388487`: client31/headless16 in each
> link mode, 94 executions without skips/failures/errors. Flat-floor and supported-step probes
> preserve actual grounding. The 32-module graph remains acyclic. See
> [contract and validation](../../Tests/Runtime/warped-character-runtime-validation.md).
> Full V2-M8, adaptive/rotation/GPU warping and production graph/event/cook remain open.

> **Selected Linux CPU root translation/window acceptance (2026-12-03):** ✅
> `RootTranslationTrack` and `RootTranslationWarp` passed the actual character-consumer native
> case in both Modular/Monolithic client profiles on main `6401bd55`. The four-profile matrix
> passed 86 selected case executions with no skips/failures; see
> [acceptance scope](../../Tests/Animation/root-translation-validation.md).
> Rotation-track/adaptive warping, collision feedback, compressed clip-root extraction, production
> graph/event/cook, GPU and complete V2-M8 remain open.

> **CPU character pose consumer (2026-12-02):** ✅ `CharacterPoseRuntime` joins complete TRS
> sampling to visible-pose history, residual velocity, interruption/reset policy and CPU
> hierarchy/inverse-bind palettes. An explicit Runtime reference drives compressed synchronized
> Idle/Walk/Run into a skinning palette and an authored-root-motion motor, including fixed-input
> replay and teleport/reactivation. See [acceptance evidence](../../Tests/Animation/character-runtime-acceptance.md).
> Clip-root-curve extraction, production state/event/cook integration, motion warping and GPU gates
> remain open. V2-M8 and overall V2 progress are unchanged.

> **Portable inertial TRS blend slice (2026-10-08):** ✅ `InertialPoseBlend` owns local
> translation, principal rotation-vector, and log-scale offsets with caller-provided residual
> velocities. Quintic correction preserves initial residual position/velocity and reaches zero
> position/velocity/acceleration at a finite deadline. Failed updates preserve live time; output
> can consume synchronized compressed TRS graph poses. `animation.v2_m8_inertial_pose_blend` verifies
> initial velocity, dense independent polynomial references, rotations, moving targets, graph use,
> deadlines, overflow rejection and capacity. See [acceptance evidence](../../Tests/Animation/inertial-blend-acceptance.md).
> Production state/event integration, clip root-motion extraction, motion warping, GPU and authoring gates remain
> open. V2-M8 stays open; overall V2 progress remains 46%.

> **Portable synchronized TRS graph slice (2026-10-08):** ✅ `SynchronizedPoseGraph`
> connects owned QuantizedTRS clips to marker clocks and normalized weighted local TRS blending.
> Rotation blending aligns each joint to the leader hemisphere; the local retargeter consumes the
> complete result. Skeleton identity, joint counts, aggregate sample budgets, and failed-state
> preservation are validated. `animation.v2_m8_synchronized_trs_graph` covers marker-driven sampling,
> ownership/order, leadership, rotation, pause, numeric extremes, budget limits, and retarget use.
> See [acceptance evidence](../../Tests/Animation/pose-graph-acceptance.md). This is a portable visual
> blend graph; Production event/clip-root-motion adapters, marker authoring,
> motion warping, and GPU gates remain open. V2-M8 stays open; overall V2 progress remains 46%.

> **Portable marker synchronization slice (2026-10-08):** ✅ `SyncGroup` in `NexoraAnimation`
> owns bounded looping clocks, selects a deterministic weight leader, maps compatible cyclic named
> markers, and falls back to normalized phase for incompatible layouts. Weight changes preserve
> synchronized clocks; invalid updates preserve state. `animation.v2_m8_marker_sync` validates
> leadership, marker wrap, fallback, capacity, and numeric extremes; `build.animation_profiles`
> verifies all Animation sources are omitted when disabled. `AnimationGraph::Synchronize` provides a visual
> seek without publishing seek displacement as root motion, covered by `runtime.v1_m9_presentation`.
> Marker authoring, production state/event integration, clip root-motion extraction, motion warping, and GPU gates remain
> open. V2-M8 remains in progress and overall V2 progress remains 46%.

> **Portable compressed pose / local retarget slice (2026-10-07):** ✅ `NexoraAnimation`
> adds versioned little-endian QuantizedTRS storage, transactional bounded load/build,
> quaternion canonicalization, fractional-frame sampling, and explicit hierarchy-validated
> local bind-space retargeting. `animation.v2_m8_pose_storage_retarget` covers 8,192 poses,
> malformed data, numeric extremes, move safety, and retarget rejection; `build.animation_profiles`
> verifies enabled/stripped graphs in six profiles. See [the module contract](../../Engine/Animation/README.md)
> and [acceptance evidence](../../Tests/Animation/acceptance.md). GPU execution, motion warping,
> inertial history adapters, sync-group authoring/Runtime adapters, topology-changing retargeting, and editor/cook integration remain open.
> V2-M8 remains in progress and overall V2 progress remains 46%.

> **Portable Pose Search slice (2026-10-07):** ✅ `NexoraPoseSearch` provides a
> Foundation-only optional feature extractor, deterministic weighted pose database builder,
> canonical fingerprint, clip/time references, and exact tag-constrained search. Reordered input
> and signed zero produce identical artifacts; invalid rebuilds preserve the previous database.
> `animation.v2_m8_pose_search` checks 65,536 samples against an independent reference;
> `build.pose_search_profiles` verifies enabled/disabled target and source graphs in six profiles.
> Translation-only Pose Search features do not establish motion warping,
> inertialization, sync groups, GPU execution, editor tooling, or Motion Matching acceptance.
> V2-M8 remains in progress; overall V2 progress stays 46%.

Construction:

```text
Compute Skinning
GPU Pose Sampling
✅ Compressed Pose (portable QuantizedTRS storage)
Runtime Retarget V2 (✅ portable local bind-space mapping; production integration open)
Motion Warping
Inertialization (✅ portable TRS correction and CPU character history; production graph integration open)
Sync Group (✅ portable marker clocks and compressed TRS blend graph; authoring/Runtime adapters open)
Pose Search
Motion Matching optional
```

**Gate:**

```text
✓ Compute / Vertex Skinning can be selected through the profile
✓ GPU crowd animation does not become gameplay event authority
✓ Motion Warping is ultimately resolved through CharacterMotor / Controller
✅ Portable Pose Search database can be rebuilt deterministically (GPU/editor gates remain open)
```

---

## V2-M9 — Timeline / UI V2 / Audio / Media V2

> **✅ Presentation audio playback Linux reference accepted (2026-12-04):** Optional
> AudioPlayback connects actual AudioEngine event residency to the existing GameplayAudio PCM/WAV
> mixer/output, named gains, loop/pause/stop/natural completion and sampled RoomAudioGraph attenuation.
> Master-routed gains apply once; failed consumed blocks reap completed voices without replay on reopen.
> Bounded voice/bus/PCM generations and private logical/native mappings preserve existing C/Zig/native
> adapters. The38-module graph strips default-OFF/Presentation-OFF/Shipping/headless; real CPU sample/
> lifecycle/mixer/queue/residency/presentation cases passed both client link modes at `debffdbd` in
> manual Cloud Action `47282805815`; nine optional graphs passed all four profiles,59client/25headless
> per link mode,168 executions with zero skips/failures/errors. Submission counters
> are diagnostics rather than device/A-V clocks. See [contract and validation](../../Tests/AudioPlayback/audio-playback-validation.md).
> Physical sound/drivers, DSP/HRTF, streaming codecs, production quality and full V2-M9 remain open.

> **✅ Runtime paragraph layout Linux reference accepted (2026-12-04):** Optional
> RuntimeTextLayout adds actual ICU paragraph/line bidi, grapheme-safe script-run font fallback,
> greedy Unicode wrapping, alignment, original-byte shaped-cluster carets and owning multi-texture
> UiDrawData. Shared non-raster native shaping and document clip/density preparation preserve the
> existing RuntimeText path; Runtime/RuntimeText gain no reverse ICU/layout dependency. The37-module
> graph retains default-OFF/Shipping/headless stripping. Real-font bidi/wrap/caret and independent
> CPU packet/localization cases passed both client link modes at `23afae99` in manual Cloud Action
> `47280017991`; ten configured graphs passed all four profiles,51client/24headless per link mode,
> 150 executions with zero skips/failures/errors. Actual linked ICU versions matched retained SDK/font receipts.
> See [contract and validation](../../Tests/RuntimeTextLayout/paragraph-validation.md). GPU/display/mobile,
> richer controls/scripts/styles/metrics/editing, production quality and full V2-M9 remain open.

> **✅ CPU video decoder Linux reference accepted (2026-12-04):** Optional MediaDecoder
> adds real memory-only independent fMP4/H264 software FFmpeg decode into owning RGBA/PTS, bounded
> Core jobs, cancellation/reset/late-ticket guards and existing HTTP/VideoPlayer composition.
> Runtime and MediaStreaming acquire no reverse dependency. The36-module graph retains default-OFF/
> Shipping/headless stripping. Actual B-frame/pixel/PTS/quota/worker/HLS+DASH tests and ten configured
> optional graphs passed at `c9fb3875` in manual Cloud Action `47274392323`: both client link
> modes accepted actual codec/pipeline cases; all four profiles passed configured graphs,48client/23headless per link mode,
> 142 executions without skips/failures/errors. Actual linked FFmpeg versions matched retained SDK receipts. See [contract and validation](../../Tests/MediaDecoder/media-decoder-validation.md).
> Device textures/display/audio, GPU/mobile, production/live/DRM/quality and full V2-M9 remain open.

> **✅ Runtime text Linux reference accepted (2026-12-04):** Optional RuntimeText's actual
> HarfBuzz/FreeType explicit-run shaping, bounded RGBA atlas, localized document packets and CPU
> consumer passed both client link modes at `c9fb3875` in manual Cloud Action `47274392323`.
> The142-case matrix had no skips/failures/errors; see [source-bound validation](../../Tests/RuntimeText/runtime-text-validation.md).
> ✅ Optional RuntimeTextLayout now accepts bounded CPU paragraph bidi/script/font fallback, wrapping and cluster-caret
> mapping (150-case source-bound receipt above). Rich styles/typography/editing, GPU/display/mobile and full V2-M9 remain open.

> **✅ VOD transport Linux reference accepted (2026-12-04):** Optional MediaStreaming's actual
> curl HLS fMP4/static DASH catalogs, measured ABR, Core jobs and bounded seek-epoch VideoPlayer
> handoff passed policy and independent HTTP/FFmpeg/ffprobe cases in both client link modes at
> the source above. See [source-bound validation](../../Tests/MediaStreaming/media-streaming-validation.md).
> Actual independent H264 CPU decode has its separate accepted profile above; device textures/audio,
> live/DRM/general formats, production quality/SLO and full V2-M9 remain open.

> **Portable foundation in progress (2026-09-27):** `PresentationV2` now provides a deterministic
> Timeline data model with scrub/seek, priority Camera Rig, Flex/Grid layout, RichText routed through
> the existing `LocalizationTable`, StyleSheet/Theme resolution, accessibility semantics,
> world-ray → UV → UI projection, room/portal audio routing, and an HLS/DASH segment layer that
> preserves the V1 `VideoPlayer` decoded-frame contract. DRM and capture/encoder boundaries are
> compile-time optional and OFF by default. Production shaping/rendering, device audio, streaming
> production transport/ABR, DRM implementations, and capture codecs remain open, so V2-M9 is not yet accepted.

Construction:

```text
Timeline
Camera Rig
Flex Layout
Advanced Grid
RichText
StyleSheet / Theme
Surface UI
Accessibility foundation
Room / Portal Audio
Media Streaming HLS / DASH
DRM Provider Boundary
Capture / Encoder optional
```

**Gate:**

```text
✓ Timeline can scrub / seek
✓ Surface UI world ray → UV → UI hit is correct
✓ RichText uses the existing shaping / localization
✓ Media Streaming does not break the V1 local VideoPlayer contract
✓ DRM / Capture / Encoder can be completely stripped
```

---

## V2-M10 — Shared DDC / Distributed Build / LiveOps

> **Portable foundation in progress (2026-09-27):** the production commandlet now defines
> content-addressed artifacts, deterministic derivation/work IDs for shader/HLOD/cook jobs, a
> local-first Shared DDC fallback, transactional patch verification, generation pin/drain, data-only
> overlays/localization packs, and native executable rejection by extension and binary magic.
> `build.v2_production_toolchain` covers the headless contract. ✅ The Shared DDC reference service
> now adds bearer-authenticated HTTP, transactional persistent immutable storage with quotas, verified
> remote fill, and actual import/cook commandlet integration. `build.shared_ddc_service` covers
> independent processes, concurrent collision/deduplication, restart and outage fallback; see
> [acceptance evidence](../../Tools/Production/shared-ddc-acceptance.md). Remote clients require HTTPS
> outside numeric loopback. ✅ The raw-cook coordinator now admits deterministic jobs, leases bounded
> attempts to independent workers, rejects stale/cancelled results and atomically publishes artifacts
> with terminal state in the same persistent transaction. Restart/crash, expiry, concurrent admission
> and cancellation races are covered by `build.distributed_cook_workers`; see
> [worker evidence](../../Tools/Production/distributed-cook-acceptance.md). ✅ Fixed executors now
> produce actual CPU merged-mesh geometry and optional Slang compute SPIR-V through independent
> workers, with source/SDK/platform fingerprints and capability-filtered leases. Geometry preserves
> inverse-transpose normals, reflected winding and material groups; see
> [executor evidence](../../Tools/Production/production-executors-acceptance.md). Full asset/shader
> profiles, engine ingestion, worker fleet/hosted availability, retention administration, signing
> and production rollout remain open, so V2-M10 is not yet accepted.
>
> Signed LiveOps implementation is now present but pending user-requested manual acceptance:
> domain/context-bound Ed25519 manifests, immutable trusted-key actions, transactional durable
> generation activation, explicit health-gated forward rollback, persistent pins/drain and bounded
> payload/snapshot admission. The test matrix is authored, not executed; see
> [validation status](../../Tools/Production/signed-liveops-validation.md). Signing/rollout gates
> remain unmarked until runtime evidence exists.

Construction:

```text
Shared DDC
Distributed Shader Compile
Distributed HLOD
Distributed Cook
Patch Manifest
Data Overlay
Localization Pack
Remote Content Verification
```

**Gate:**

```text
✓ Development can continue locally when Remote DDC is down
✓ Two workers same input → same artifact hash
✓ Patch cannot activate before verification is complete
✓ Old generation pins until refs drain
✓ Remote content cannot carry native executable code
```

---

## V2-M11 — Remote Tools / Device Profiling / Production Diagnostics

> **Cloud implementation, acceptance pending (2026-12-02):** Network now has a mandatory-DTLS
> fixed-peer diagnostics adapter, authenticated registration/expiring endpoint directory, bounded
> fragmented records/collector retention and actual Linux process CPU/RSS/IO sampling. The new
> three-case matrix includes independent producer/collector processes, but has **not been built
> or executed** pending an explicit user-requested manual Action. See
> [validation status](../../Tests/Network/remote-diagnostics-validation.md). Production discovery,
> host instrumentation, other OS/device backends and V2-M11 acceptance remain open.

> **Portable foundation in progress (2026-09-27):** Core now owns a versioned remote-diagnostics
> wire schema and headless `TraceAggregator` for unified Trace IDs, streaming/network/memory/GPU/IO
> correlation, resource-consistent IO → cook artifact → GPU upload chains, and PluginID cost
> attribution. Android/iOS/Desktop/Server transport, discovery, authentication, and real host
> adapters still require target-host evidence, so V2-M11 is not yet accepted.

Construction:

```text
Remote Device Inspector
Remote Profiler
Unified Trace ID
Streaming Trace
Network Trace
Memory / GPU / IO correlation
Build Size / Feature report foundation
```

**Gate:**

```text
✓ Android / iOS / Desktop / Server can all be observed remotely
✓ A single streaming hitch can be traced across IO → cook artifact → GPU upload
✓ PluginID can be used for cost attribution
```

---

## V2-M12 — V2 Hardening / Reference Projects / Shipping

> **Selected Linux cloud matrix accepted (2026-12-03):** ✅ Merged main `6401bd55` passed
> client27/headless16 in both Modular/Monolithic modes: 86 selected executions, no skips/failures,
> with independently verified source/recipe/JUnit and client feature stripping. See
> [actual evidence](../../Tests/Hardening/cloud-native-acceptance-2026-12-03.md).
> This short integration profile does not close full M12/reference-project/24h/device/production gates.

> **Combined cloud candidate, runtime still pending (2026-12-02):** Pinned PR831–836 sources
> are assembled on one candidate with both optional native modules, preserved gates and a linked
> actual-file NavMesh → query/stale → authenticated diagnostics test. A manual-only four-job
> client/headless × Modular/Monolithic recipe requires exact test registration/no skips and client
> feature stripping. PR839 was merged externally; explicitly requested Build 46892197675 failed
> before compilation on stale provenance and missing CI routing. Those entry-point repairs are
> prepared for a fresh manual run; **native tests remain unexecuted**. See
> [candidate status](../../Tests/Hardening/cloud-integration-validation.md). Complete reference
> projects, 24h evidence and target-device/production acceptance remain open.

> **Post-merge inspection (2026-12-03):** PR844 is merged, but two additional production-file
> snapshots require the reviewed numeric-bind documentation/SQLite-fixture closure adjustments.
> Recent green Actions on `6ebdeaa5` cover separate regression/2D diagnostics, with no four-job
> cloud-matrix evidence. The [source repair and evidence](../../Tests/Hardening/cloud-integration-validation.md#post-merge-source-inspection-2026-12-03)
> await explicit manual acceptance at the corrected source; no M12 gate is closed.

> **Continuous headless harness prepared, pending manual acceptance (2026-12-02):** A Linux
> AI/Core/Network workload now combines actual job snapshots/region reload, DTLS echo/reconnect,
> mapping drain and process RSS/CPU/FD/thread measurements with one-process/two-clock evidence
> validation. Hosted smoke and persistent self-hosted 24h/collection manual Actions are prepared,
> but **no native or 24h run has executed**. See [validation status](../../Tests/Hardening/headless-soak-validation.md).
> Runner discovery returned HTTP 403; persistent runner availability is unverified. Complete
> reference projects, combined pending features and device/thermal/production gates remain open.

> **Portable foundation in progress (2026-09-27):** the five reference projects now have a
> machine-readable capability catalog, while the fast hardening gate covers bounded streaming-style
> samples, disconnect/reconnect mapping drain, known-good rollback, save corruption rejection,
> thermal-throttle evidence semantics, and V1-like footprint growth limits. This is deliberately not
> treated as the 24h+/physical-device acceptance gate; complete reference-project runs, long soaks,
> and real mobile thermal evidence remain open, so V2-M12 is not yet accepted.

Execute:

```text
Massive Outdoor
Indoor Portal Dungeon
Network Arena
Crowd City
Mobile Stress
```

Test for extended periods:

```text
Streaming Soak
Network Soak
Memory Pressure
Thermal
Patch Rollback
Save Corruption
Server Reconnect
```

**Gate:**

```text
✓ All V2 reference projects pass
✓ 24h+ streaming soak has no unbounded growth
✓ Network mapping has no leak after disconnect
✓ Patch rollback can return to known-good
✓ When V2 features are disabled, V1-like project footprint does not grow abnormally
```

---

## V2 Construction Dependency Graph

```text
M0 Migration / Baseline
 │
 ▼
M1 Reflection / DDC / Headless Tools
 │
 ├───────────────┐
 ▼               ▼
M2 GPUScene    M4 Large World foundation
 │
 ▼
M3 GPU Driven
 │
 ├───────────────┐
 ▼               ▼
M5 Transport   M7 AI/Nav foundation
 │               │
 ▼               ▼
M6 Replication M8 Animation V2
 │               │
 └───────┬───────┘
         ▼
M9 Timeline / UI / Audio / Media
         │
         ▼
M10 Distributed Build / LiveOps
         │
         ▼
M11 Remote Diagnostics
         │
         ▼
M12 Hardening / Shipping
```


# One Hundred Eight, V2 Development Phases

V2 should not all be developed in parallel at once.

Recommended order:

```text
V2-A Production Foundation
↓
V2-B GPU Driven
↓
V2-C Large World V2
↓
V2-D Networking
↓
V2-E Advanced Character / AI / Navigation
↓
V2-F Runtime / Cinematic / UI
↓
V2-G Distributed Build / LiveOps
↓
V2-H Hardening
```

---

# One Hundred Nine, Phase V2-A — Production Foundation

Contents:

```text
Clang AST Reflection
Content-addressable DDC
Import Worker
Headless Commandlet
Externalized World Entity Files
Scene Structural Diff
Prefab Rebase / Conflict UI
Remote Device Inspector foundation
Unified Trace IDs
```

Gate:

```text
Reflection generated deterministically
Large Scene can use external entity storage
Editor survives importer worker crash
Headless cook works in CI
Scene diff understands entity/component/property changes
Shared metadata consumer remains compatible
```

---

# One Hundred Ten, Phase V2-B — GPU Driven Renderer

Contents:

```text
GPUScene
Compute Frustum Culling
Hi-Z
GPU LOD
GPU Draw Classification
Indirect Draw
Async Compute
Compute Skinning
Temporal Upscaler API
```

Gate:

```text
100k+ static instances do not require one CPU draw submission each
GPU-driven path has backend parity on DX12 / Vulkan / Metal target tier
No hidden sync GPU readback in normal culling path
RenderGraph owns all transitions / queue sync
GPU culling can be disabled for debug and compared against CPU reference
```---

# 111. Phase V2-C — Large World V2

Contents:

```text
Adaptive Partition
Hierarchical Cell Group
3D Volume Partition
World Origin Rebasing
HLOD V2
Impostor Builder
Cell Persistent State
World Partition Commandlets
Distributed HLOD Build
```

Gate:

```text
Large test world streams for hours without cell leak
Origin rebasing does not visibly move gameplay world
Cell unload/reload preserves persistent gameplay delta
HLOD never leaves visible empty hole during switch
Partition build is deterministic
Changed region can rebuild without full world rebuild
```

---

# 112. Phase V2-D — Networking

Contents:

```text
Transport
Handshake
NetworkEntityID
Replication Schema
Snapshots
Interest
Dormancy
Prediction
Reconciliation
Dedicated Server
Replay
```

Gate:

```text
Client / Server can run different local EntityID mappings
Protocol mismatch rejects cleanly
Packet loss / jitter simulation supported
Character prediction remains playable under test latency
Server headless build contains no renderer dependency
Interest management prevents global replication
Replay can reproduce network session state sufficiently for debugging
```

---

# 113. Phase V2-E — AI / Navigation / Animation

Contents:

```text
Hierarchical Nav
Query Scheduler
Crowd
Utility AI
Perception LOD
Influence Field
Learned Policy API
Training Bridge
Motion Warping
Inertialization
Pose Search
GPU Pose Sampling
```

Gate:

```text
Thousands of AI do not synchronously pathfind in one frame
Far AI automatically reduces simulation cost
Crowd drives CharacterIntent, not transforms directly
Training simulation can run headless multiple worlds
GPU crowd animation does not become gameplay event authority
```

---

# 114. Phase V2-F — Runtime Feature Expansion

Contents:

```text
Timeline / Cinematic
Camera Rig
Flex / Grid UI
RichText
StyleSheet
Surface UI
Accessibility foundation
Room / Portal Audio
GPU Cloth production
```

Gate:

```text
Timeline can scrub in Editor
Camera / Animation / Audio tracks remain synchronized
Surface UI receives correct UV-mapped input
RichText uses existing localization / shaping pipeline
Audio portal routing works without per-source expensive raycast requirement
```

---

# 115. Phase V2-G — Distributed Build / LiveOps

Contents:

```text
Shared DDC
Distributed Cooker
Distributed Shader Build
Distributed HLOD
Patch Manifest
Data Overlay
Localization Pack
Remote Content Validation
```

Gate:

```text
Remote DDC outage does not stop local development
Two build machines produce matching artifact hash for same input
Patch cannot activate before full validation
Old generation remains usable until refs drain
Remote content cannot introduce executable native code
```

---

# 116. Phase V2-H — Hardening

Contents:

```text
Long-run streaming soak
Network soak
Memory pressure
Device loss
Thermal tests
Save corruption tests
Patch rollback
Server scale
Editor large-project scale
```

Gate:

```text
24h+ streaming soak without unbounded residency growth
Network disconnect/reconnect leaves no leaked entity mapping
Crash report includes build / module / trace metadata
Patch rollback returns to known valid content
Mobile thermal policy behaves deterministically by profile
```

---

# 117. V2 Reference Test Projects

V2 does not rely only on unit tests.

At least establish the following internal reference projects.

## Project A — Massive Outdoor

```text
Large Terrain
Vegetation
Town
HLOD
Adaptive Streaming
Vehicle-speed traversal
```

Validation:

```text
GPU Driven
VT
World Partition
HLOD
Origin
Streaming
```

## Project B — Indoor Dungeon

```text
Room / Portal
Multiple floors
Dynamic doors
Nav
Audio portal
AI
```

Validation:

```text
Portal streaming
Portal visibility
Audio
Hierarchical path
```

## Project C — Network Arena

```text
Dedicated Server
16~64 clients test bots
Prediction
Snapshot
Replay
```

Validate Networking.

## Project D — Crowd City

```text
Thousands of NPC
Crowd
AI LOD
GPU Animation
Utility AI
```

## Project E — Mobile Stress

```text
Android / iOS
Thermal
Memory Pressure
Touch UI
Streaming
GPU budget
```

---

# 118. V2 Performance Targets

Actual values are determined by hardware profiles; do not hard-code a single number as a cross-platform Contract.

However, V2 must establish benchmark classes.

For example, Desktop Reference:

```text
Large visible instance count
High draw-source count
Thousands of animated agents
Large streaming world
```

Mobile Reference:

```text
Thermal-stable sustained session
Memory budget respected
No emergency allocation storm
```

Each benchmark must record:

```text
Median
P95
P99
Peak RAM
Peak VRAM
IO Peak
Job Queue Stall
GPU Bubble
```

---

# 119. V2 CI Gates

Add:

```text
GPU Driven CPU fallback comparison
Partition deterministic build hash
HLOD deterministic hash
Network schema compatibility
Packet fuzz / malformed packet test
Save / patch corruption recovery
DDC deterministic artifact
Reflection generator deterministic output
Timeline serialization
Surface UI hit-test regression
Character Streaming Boundary under Adaptive/3D Partition + Origin Rebasing
```

---

# 120. V2 Fuzz / Robustness

For untrusted inputs:

```text
Network Packet
Save File
Remote Manifest
Data Overlay
WebView Message
```

Establish:

```text
Fuzz Test
Size Limit
Malformed Data Test
Timeout
```

Avoid allowing parsers / decoders to become crash surfaces.

---

# 121. V2 Memory Model

V2 adds extensive GPU / Network / Streaming systems, but must not therefore return to uncontrolled allocation.

Memory Tags:

```text
World
Scene
Streaming
GPUScene
Animation
Network
AI
Navigation
UI
Audio
DDC
Editor
```

The profiler can show:

```text
Current
Peak
Lifetime
Allocation Count
Fragmentation Estimate
```

GPU-driven temporary buffers:

```text
Frame / Ring / Pool
```

Do not use per-frame heap new/delete.

---

# 122. V2 Network Memory

Packet / Snapshot use:

```text
Packet Pool
Snapshot Arena
Bitstream Buffer Pool
```

The Network thread must not pass arbitrary STL object graphs across threads to gameplay.

Use:

```text
POD Message
Handle
Batch
```

---

# 123. V2 AI Memory

Blackboard / BT / Utility Runtime:

```text
Data-oriented Instance State
```

Static tree / utility definition:

```text
Shared immutable asset
```

Each NPC stores only:

```text
Runtime state
Blackboard values
Active node / action
```

Do not clone the entire graph object.

---

# 124. V2 Timeline Memory

Timeline Asset is immutable.

TimelinePlayer stores:

```text
Current Time
Binding Table
Track Runtime State
Active Section Cache
```

Do not duplicate all keyframe data.

---

# 125. V2 Threading

Adding new thread / task types does not mean adding new fixed OS Threads.

Continue using:

```text
Job System
IO Service
Render Thread / Backend needs
Audio Thread
Network IO thread/service
```

AI / Nav / HLOD runtime work:

```text
Jobs
```

Rather than one fixed thread each:

```text
AI Thread
Nav Thread
Streaming Thread
```

---

# 126. V2 Server Tick

Dedicated Server:

```text
Fixed Simulation Tick
```

Can be completely separated from client rendering.

The server has no:

```text
Render interpolation
GPU presentation
```

Configurable:

```text
Tick Rate
Max Catch-up
Network Snapshot Rate
AI Budget
Physics Budget
```

---

# 127. V2 Multi-World Server

Reserve capacity for AI training / server instances:

```text
Process
├─ World A
├─ World B
├─ World C
└─ ...
```

Each World:

```text
Own Entity Registry
PhysicsWorld
NavigationWorld
Gameplay state
Time
```

Shared:

```text
Immutable Assets
Data Tables
Global code
Optional resource cache
```

This simultaneously supports:

```text
Dungeon instances
Self-play simulation
Server instance hosting
```

---

# 128. V2 MMO Boundary

V2 Networking can support:

```text
Online RPG
Co-op
MOBA
Arena
Session-based game
Moderate persistent world server
```

However:

```text
Global seamless MMO shard
Cross-server handoff
Distributed authoritative simulation
Massive persistence cluster
```

Are not included in the V2 Core Definition of Done.

Only reserve:

```text
World Partition server hooks
NetworkEntity identity
Session transfer hooks
Persistent backend adapter
```

Avoid over-design.

---

# 129. V2 Database / Backend Boundary

The Engine does not include a game-backend database ORM.

Provide:

```text
IGamePersistenceBackend
```

Server gameplay can connect to:

```text
Custom Service
SQL service layer
Cloud backend
```

However, Engine Core does not directly allow gameplay threads to execute blocking SQL queries.

---

# 130. V2 Asset Security

Remote Bundle:

```text
Manifest
Hash
Signature
Size
Dependency
Version
```

Only after validation is complete may it enter:

```text
Verified Cache
```

Then:

```text
Atomic Activate
```

Broken Patch:

```text
Rollback
```

Fully integrate with existing generation pinning.

---

# 131. V2 Build Profiles

Build Profiles add:

```text
Client
DedicatedServer
Editor
Tool
Benchmark
TrainingHeadless
```

Each Profile can perform:

```text
Module Strip
Asset Strip
Shader Strip
Platform Feature
Logging Policy
Telemetry Policy
```

---

# 132. Training Headless Profile

```text
TrainingHeadless
```

Remove:

```text
Renderer
Runtime UI
Audio Output
Expensive presentation
```

Retain:

```text
Gameplay
Physics if needed
Navigation
AI
Data
Replay / Metrics
```

Can:

```text
Run faster than realtime
```

Provided that gameplay logic does not depend on wall clock.

---

# 133. V2 Determinism Policy

The Engine does not claim:

```text
All systems deterministic
```

Instead, define:

```text
Deterministic-capable subsystem
```

For example:

```text
DataTable
Gameplay RNG Service
Timer Tick
Selected AI logic
Rollback island
```

Uncontrollable:

```text
GPU Simulation
Rendering
Audio
General floating physics cross-platform
```

Make the distinction explicit.

---

# 134. V2 Random Service

Establish:

```text
RandomStream
```

Seed:

```text
World Seed
System Seed
Entity / Gameplay Seed
```

Support:

```text
Replay
AI Training
Test Reproduction
```

Gameplay should not extensively use process-global `rand()`.

---

# 135. V2 Testing API

Headless Test World:

```text
CreateWorld()
LoadScene()
StepFixedTicks(N)
InjectInput()
QueryState()
CaptureSnapshot()
DestroyWorld()
```

Used for:

```text
Gameplay regression
Network prediction
AI
Save
Scene lifecycle
```

---

# 136. V2 Editor Automation

Provide:

```text
EditorAutomation API
```

Capabilities:

```text
Open Project
Open Scene
Create Entity
Set Property
Run Import
Build
Capture Screenshot
Validate
Run Play Test
```

Available to:

```text
CI
Internal Tool
AI coding agent
Test harness
```

However, permissions must be explicit; do not expose unrestricted OS operations to runtime content.

---

# 137. V2 AI-Assisted Tooling Boundary

The Engine may allow AI tools to:

```text
Read Scene Metadata
Read Asset Metadata
Create Editor Command
Generate Config
Run Validation
```

However, AI does not directly modify private engine memory.

All mutations go through:

```text
Editor Command / Transaction
```

Therefore they are:

```text
Undoable
Auditable
Validatable
```

---

# 138. V2 Documentation Generation

Reflection / Settings / Console / Plugin metadata can generate:

```text
API Reference
Property Reference
CVar Reference
Project Settings Reference
```

Avoid keeping documentation and runtime schemas entirely synchronized manually.

---

# 139. V2 Deprecation Policy

API:

```text
Deprecated
↓
Warning
↓
Migration Guide
↓
Removal no earlier than planned major boundary
```

Asset schema:

```text
Migration function
```

C ABI:

```text
Versioned function table
```

Do not make silent behavior changes.

---

# 140. V2 Non-Goals

V2 explicitly does not make the following core requirements:

```text
❌ Full Unreal-style UObject ecosystem
❌ Full Unity-compatible API
❌ GPU-authoritative gameplay physics
❌ Mandatory ray tracing
❌ Mandatory Mesh Shader
❌ Entire-engine deterministic rollback
❌ Built-in commercial cloud platform lock-in
❌ Native executable remote hot update
❌ Full browser engine / Chromium replacement
❌ Built-in ML training framework
❌ Global distributed MMO server mesh
❌ Mandatory visual scripting language
```

If visual scripting is needed in the future:

```text
Plugin / Future
```

---

# 141. V2 Definition of Done

V2.0 may officially be called complete only if it at least satisfies:

```text
1. V1 Project can be upgraded through migration and recooked.
2. GPU-driven renderer is production usable on target desktop backends.
3. Mobile can use a compatible reduced path; all advanced GPU features are not required.
4. Large World V2 supports seamless streaming over long durations.
5. Adaptive partition / HLOD build is deterministic.
6. World origin shifts are invisible to gameplay identity.
7. Dedicated server supports headless builds.
8. Snapshot replication / interest / prediction are production usable.
9. Character prediction and reconciliation have a reference implementation.
10. Hierarchical navigation queries / crowd are production usable.
11. AI LOD / Utility AI are production usable.
12. Compute skinning / GPU crowd paths are production usable.
13. Timeline / cinematic can be fully authored / previewed / run at runtime.
14. Shared DDC and headless cook can be used in CI.
15. Scene / Prefab structural diff / merge can be used.
16. Remote device profiling can trace CPU/GPU/IO/Streaming/Network.
17. Asset patch / Data overlay support rollback.
18. No subsystem bypasses established lifetime / RenderGraph / ABI contracts.
19. All V2 reference projects pass CI / soak tests.
20. Documentation / migration / profiler / crash diagnostics support actual production.
```

---

# 142. Final V2 Architecture Summary

```text
                              Engine V2
                                  │
 ┌────────────────────────────────┼─────────────────────────────────┐
 │                                │                                 │
 ▼                                ▼                                 ▼
World Runtime                 GPU Runtime                       Toolchain
 │                                │                                 │
 ├─ Multi Scene                   ├─ GPUScene                       ├─ Clang Reflection
 ├─ Adaptive Partition            ├─ Compute Culling                ├─ Shared DDC
 ├─ HLOD V2                       ├─ Hi-Z                           ├─ Distributed Cook
 ├─ Origin Rebasing               ├─ GPU LOD                        ├─ HLOD Builder
 ├─ Persistent Cell State         ├─ Indirect Draw                  ├─ Scene Diff
 │                                ├─ Compute Skinning               └─ Commandlets
 │                                └─ Async Compute
 │
 ├─ PhysicsWorld
 ├─ NavigationWorld
 │   ├─ Hierarchical Nav
 │   └─ Crowd
 │
 ├─ AI
 │   ├─ BT
 │   ├─ Utility
 │   ├─ Policy Interface
 │   └─ Self-play Bridge
 │
 ├─ Networking
 │   ├─ Transport
 │   ├─ Snapshot
 │   ├─ Interest
 │   ├─ Prediction
 │   └─ Dedicated Server
 │
 ├─ Animation
 │   ├─ Pose Search
 │   ├─ Motion Warp
 │   └─ GPU Crowd
 │
 ├─ Runtime UI V2
 │   ├─ Flex / Grid
 │   ├─ RichText
 │   └─ Surface UI
 │
 └─ Timeline / Cinematic
```

---

# 143. Conceptual Difference Between V1 → V2

V1:

```text
“Can the engine fully make a game?”
```

V2:

```text
“Can the same architecture remain viable with a larger world, more content,
more characters, a larger team, multiplayer servers, and long-term operation?”
```

Therefore, the core of V2 is not simply adding more effects.

The true V2 is:

```text
Scale
+
Automation
+
Parallelism
+
Network
+
Large World
+
Production Reliability
```

---

# 144. V2 Highest-Priority Development Order

If V1.0 is stable, I recommend the following implementation priority:

```text
1. Clang Reflection + DDC + Headless Tooling
↓
2. GPUScene + Compute Culling + Indirect
↓
3. HLOD V2 + Adaptive World Partition
↓
4. World Origin + Persistent Cell State
↓
5. Dedicated Server + Transport
↓
6. Snapshot / Interest / Prediction
↓
7. Hierarchical Navigation + Crowd
↓
8. AI LOD + Utility AI
↓
9. Compute Skinning + GPU Pose
↓
10. Timeline / Camera Rig
↓
11. UI V2 / Surface UI
↓
12. Distributed Build + LiveOps
↓
13. Production Hardening
```

Reason:

```text
Toolchain / Metadata
```

must be stabilized first, so that later:

```text
Networking
Large World
Distributed Build
```

are not built on unstable schemas.

---

# 145. V2 Final Design Principles

V2 continues to follow the engine’s most important overall direction:

```text
The Engine provides Capability
rather than forcing a Gameplay Workflow.
```

```text
High-level Framework
→ Optional

Low-level Control
→ Always available
```

```text
Editor can be highly convenient
Runtime must remain Data-Oriented / Budgeted / Explicit
```

```text
Small Game
→ Does not need to pay the cost of Large World / Network / GPU Crowd

Large Game
→ Does not need to switch to another Engine Architecture
```

Therefore, the same Engine V2 can support:

```text
Small RPG
→ 1 World / Few Scenes / CPU submission path

Action RPG
→ Streaming / HLOD / advanced animation

Open World
→ Adaptive Partition / GPU Driven / HLOD V2

MOBA
→ Dedicated Server / Prediction / AI

Strategy / Simulation
→ Crowd / Utility AI / Influence Field

Online RPG
→ Snapshot / Interest / Persistent World State

Self-play Project
→ Headless Multi-World / Policy Bridge / Replay
```

There is no need to create a separate core for each game genre.


---


# V2 Media / Video Expansion

V1 has completed:

```text
Local Video Playback
MP4 / H.264 / AAC portable profile
Platform Hardware Decode
VideoTexture
UI.VideoElement
World-space Video
Subtitle
A/V Sync
VFS streaming
```

V2 will expand the Media Framework into optional Streaming / Capture / Encode / DRM capabilities.

## Media Plugin Structure

```text
Media.Core
Media.Video

Media.Streaming.Core
Media.Streaming.HLS
Media.Streaming.DASH

Media.DRM.Core
Media.DRM.Widevine          ← provider / platform dependent
Media.DRM.FairPlay          ← provider / platform dependent
Media.DRM.PlayReady         ← provider / platform dependent

Media.Capture
Media.Encoder
Media.Compositor

Media.WebRTC                ← Optional
Media.Editor
```All are Optional; ordinary games only need V1 `Media.Video`.

## Adaptive Streaming

Formal model:

```text
Manifest
↓
Variant / Representation Set
↓
ABR Controller
↓
Segment Scheduler
↓
HTTP Cache
↓
Demux
↓
Decoder
↓
VideoTexture / Audio.Core
```

Supported:

```text
HLS
MPEG-DASH
```

ABR inputs:

```text
Measured Throughput
Buffer Duration
Decode Capability
Display Size
Thermal / Performance Profile
User Quality Policy
```

Output:

```text
Selected Representation
```

Do not simply switch quality up or down immediately based on the most recent download speed.

At minimum, use:

```text
Throughput Smoothing
Buffer Safety Margin
Minimum Hold Time
Hysteresis
```

## Media Network Cache

```text
Segment Cache
├─ Memory Tier
└─ Disk Tier optional
```

Cache Key:

```text
URL / Content ID
Range
ETag / Version
DRM state where applicable
```

Do not merge this with Asset Bundle Cache under the same semantic ownership, but VFS / disk quota infrastructure may be shared.

## DRM Boundary

`Media.DRM.Core` defines only:

```text
License Request
Session
Key Status
Secure Decode Requirement
Error Translation
```

Actual Widevine / FairPlay / PlayReady implementations are all Provider Plugins.

The Engine must not implement the DRM crypto protocol itself.

## Capture

`Media.Capture` may provide:

```text
Camera Capture
Microphone Capture integration
Screen / RenderTarget Capture
```

Capture frame:

```text
CaptureSource
↓
Frame Queue
↓
Optional Processing
↓
Encoder / Gameplay Consumer
```

Capture callbacks must not send large heap objects across the Stable ABI every frame.

Use:

```text
FrameHandle
PlaneView
Timestamp
```

## Encoder

`Media.Encoder`:

```text
VideoFrame
+
Audio PCM
↓
Encoder
↓
Container Writer
```

Platform hardware encoders should be preferred.

Uses:

```text
Replay Export
User Recording
UGC Capture
Tooling
```

V2 does not require all platforms to have the same codec encoder.

## Media Compositor

Optional:

```text
Media.Compositor
```

Uses:

```text
Video + UI overlay
Video + Camera
Multi-video
Subtitle burn-in for export
Transition
```

Realtime game presentation should still primarily be handled by Renderer / UI composition; not all screens are required to pass through Media Compositor.

## WebRTC

```text
Media.WebRTC
△ Optional Provider
```

Used for:

```text
Low-latency remote video
Remote tool
Cloud rendering experiment
Voice/video communication
```

Not included in V2 Core DoD.

## V2 Media DoD

```text
✓ HLS / DASH framework can be enabled through Plugin
✓ ABR has a buffer-aware policy
✓ DRM is a Provider Plugin
✓ Video Capture / Encoder can be completely stripped from a general client
✓ Streaming / DRM does not change the basic local-playback contract of the V1 VideoPlayer
✓ Media cache can be observed by the profiler / quota manager
✓ Headless / Dedicated Server does not include Media by default
```


---

# V2 Plugin / Third-party SDK Detailed Contract（Normative）

# Cross-Platform 3D Engine — V2 Plugin / Feature Module Modularization Plan

**Document Version: Draft v1.1**
**Corresponding Engine Generation: V2.x**
**Premise: Continue using the V1 Plugin Contract without changing the core rules.**

---

# I. V2 Modularization Objectives

V2 adds substantial Production / Large World / Networking / GPU advanced functionality.

Therefore, the core principle is even more important:

```text
Large-scale Production capabilities
≠
All games must carry them
```

V2 must achieve:

```text
Small Game
→ Does not pay the cost of Networking / HLOD V2 / Vendor SDK / ML / Distributed Build

Large Game
→ Enable the required Feature Plugin
```

---

# II. V1 Contracts Still Used by V2

```text
Disabled Plugin
=
No Code
+
No Runtime Registration
+
No Asset Cooker
+
No Shader Variant
+
No Plugin Asset
+
No Runtime Dependency
```

Development:

```text
Dynamic / Modular
```

Shipping:

```text
Selected Plugins only
→ Static / Monolithic allowed
→ LTO / WPO
```

---

# III. V2 Core Does Not Add Heavyweight Optional Features

V2 Core still retains only:

```text
EngineCore
World / Scene
Entity / Transform
Memory
Job / Task Graph
Reflection Core
Serialization Core
Asset / VFS Core
Platform Core
Plugin Manager
RHI Core
RenderGraph Core
```

Networking, ML, RT, Timeline, and similar features are not promoted to permanently existing Core components.

---

# IV. Networking Plugins

```text
Network.Core
Network.Transport.UDP
Network.Replication
Network.Interest
Network.Prediction
Network.Replay
```

Single-player game:

```text
Network.*
→ strip all
```

Multiplayer games may select only what they need:

```text
Network.Core
Network.Transport.UDP
Network.Replication
```

Prediction / Replay are not necessarily required.

---

# V. Dedicated Server

Not an ordinary runtime feature, but:

```text
BuildProfile.DedicatedServer
```

Typical:

```text
Include:
World
Scene
Physics
Navigation
Gameplay
Networking
DataTable
Persistence

Strip:
Renderer
Runtime UI
Audio
VFX
Texture-heavy content
PostProcess
WebView
```

---

# VI. Online Provider Plugins

```text
Online.Core
Online.Steam
Online.EOS
Online.PlayFab
Online.Custom
```

Compile only the providers in use.

Engine Core must not bind to any commercial service.

---

# VII. Voice Chat Plugin

```text
VoiceChat.Core
VoiceChat.Provider.*
```

Completely Optional.

If unused:

```text
codec
capture
network voice
platform voice SDK
```

None of these enter the package.

---

# VIII. Cloud Save Plugins

```text
CloudSave.Core
CloudSave.Provider.*
```

Can be independent of Local Save.

---

# IX. Temporal Upscaler Plugins

```text
Upscaler.Core
Upscaler.EngineTAAU
Upscaler.FSR
Upscaler.DLSS
Upscaler.XeSS
```

A project may use:

```text
EngineTAAU only
```

No vendor SDK is required.

---

# X. Virtual Texturing Plugins

```text
RenderFeature.VirtualTexture
Terrain.VirtualTexture
Material.VirtualTexture
```

Can be layered.

For example:

```text
Terrain VT
✓

General Material VT
✕
```

---

# XI. Mesh Shader Plugin

```text
RenderFeature.MeshShader
```

Capability-dependent.

On unsupported platforms:

```text
Do not compile at all
```

Meshlet Asset can still use:

```text
Indexed Indirect fallback
```

---

# XII. GPU-Driven Renderer Features

Can be split into:

```text
RenderFeature.GPUScene
RenderFeature.GPUCulling
RenderFeature.HiZ
RenderFeature.Indirect
RenderFeature.AsyncCompute
```

However, if the project selects:

```text
GPUDrivenRenderer
```

it is recommended that a meta-plugin pull in the required dependencies.

For example:

```text
RenderFeature.GPUDriven
depends:
→ GPUScene
→ GPUCulling
→ Indirect
```

---

# XIII. Compute Skinning Plugin

```text
Animation.ComputeSkinning
```

Games with few characters:

```text
Vertex Skinning only
```

may omit it.

---

# XIV. GPU Pose Sampling Plugin

```text
Animation.GPUPose
```

Required only for large crowds.

General RPG:

```text
Optional
```

---

# XV. Pose Search / Motion Matching Plugins

```text
Animation.PoseSearch
Animation.MotionMatching
```

Motion Matching depends on:

```text
Animation.PoseSearch
```

Projects that do not use Motion Matching do not need to carry the Pose DB runtime / editor tooling at all.

---

# XVI. GPU Cloth Plugin

```text
Physics.GPUCloth
```

Dependencies:

```text
Physics.Core
RenderGraph
```

If cloth is not used:

```text
strip
```

---

# XVII. Destruction Plugin

```text
Physics.Destruction
Physics.FractureEditor
```

Runtime / Editor are separated.

Fracture editor:

```text
Editor-only
```

---

# XVIII. Timeline / Cinematic Plugins

```text
Timeline.Core
Timeline.Camera
Timeline.Animation
Timeline.Audio
Timeline.UI
Timeline.Editor
```

A pure gameplay project may omit them entirely.

If only simple camera cinematics are required:

```text
Timeline.Core
Timeline.Camera
```

is sufficient.

---

# XIX. Camera Rig Plugin

```text
Camera.Rig
Camera.Cinematic
```

Camera Core must not be tightly bound to complex cinematics.

---

# XX. Surface UI Plugin

```text
UI.Surface
```

Uses:

```text
3D Monitor
Curved Screen
Vehicle Dashboard
World Terminal
```

Ordinary Screen UI does not require it.

---

# XXI. Advanced UI Plugins

```text
UI.Flex
UI.AdvancedGrid
UI.RichText
UI.StyleSheet
UI.Accessibility
```

`UI.Runtime` may exist without carrying all advanced functionality.

---

# XXII. Offscreen WebView Plugin

```text
UI.WebView.Offscreen
```

Independent of:

```text
UI.WebView.NativeOverlay
```

On unsupported platforms:

```text
Capability = Unsupported
```

Do not implement a high-cost fake fallback.

---

# XXIII. AI Utility Plugin

```text
AI.Utility
```

Optional.

Can coexist with:

```text
AI.BehaviorTree
```

---

# XXIV. GOAP Plugin

```text
AI.GOAP
```

Optional.

Do not make all AI projects bear the planner cost.

---

# XXV. ML Policy Runtime Plugins

```text
AI.Policy
AI.Policy.ONNX
```

Add only when learned policies are used.

---

# XXVI. Self-play Training Bridge

```text
AI.TrainingBridge
```

Only for:

```text
Editor
TrainingHeadless
Tool
```

Shipping Client:

```text
strip
```

---

# XXVII. Shared DDC Plugin

```text
Tool.DDC.Remote
```

Only for:

```text
Editor
CI
Cooker
Build Farm
```

0 bytes in Shipping.

---

# XXVIII. Distributed Build Plugins

```text
Tool.DistributedBuild
Tool.ShaderWorker
Tool.HLODWorker
Tool.CookWorker
```

All are Tool-only.

---

# XXIX. Source Control Plugins

```text
Editor.SourceControl.Git
Editor.SourceControl.Perforce
```

Load only the required provider.

---

# XXX. Scene Externalization Plugin

```text
Editor.SceneExternalization
```

Authoring-only.

Cook:

```text
External Entity Files
↓
Runtime Cell Blob
```

Shipping does not need the external authoring parser.

---

# XXXI. World Partition V2 Modules

Recommended split:

```text
WorldPartition.Core
WorldPartition.AdaptiveQuadtree
WorldPartition.Volume3D
WorldPartition.HLOD
WorldPartition.Impostor
WorldPartition.Editor
WorldPartition.Commandlet
```

Small games:

```text
WorldPartition.*
→ can all be omitted
```

General large maps:

```text
Core
HLOD
```

Add the following only when adaptive partitioning is genuinely required:

```text
AdaptiveQuadtree
```

---

# XXXII. Origin Rebasing Plugin

```text
World.LargeCoordinate
World.OriginRebase
```

LargeCoordinate foundation can be a Core-compatible capability.

Actual Rebasing:

```text
Optional Feature
```

Small maps do not require it.

---

# XXXIII. HLOD V2 Plugins

```text
HLOD.Core
HLOD.MeshMerge
HLOD.TextureBake
HLOD.Impostor
HLOD.Editor
HLOD.Worker
```

Runtime only needs:

```text
HLOD.Core
```

Builder:

```text
Editor / Cooker / Worker only
```

---

# XXXIV. Advanced Navigation Plugins

```text
Navigation.Hierarchical
Navigation.Crowd
Navigation.InfluenceField
```

Can be independent.

For example, an RPG:

```text
Hierarchical + Crowd
```

A strategy game may use:

```text
InfluenceField
```

---

# XXXV. Profiler / Remote Tools

```text
Tool.RemoteInspector
Tool.RemoteProfiler
Tool.NetworkProfiler
Tool.StreamingProfiler
```

Development-only.

Shipping:

```text
strip
or
secure restricted diagnostics mode
```

---

# XXXVI. DataTable V2 Modules

```text
DataTable.BinaryRuntime
DataTable.MemoryMapped
DataTable.LiveOverlay
```

If LiveOps is not required:

```text
LiveOverlay
→ strip
```

---

# XXXVII. LiveOps Modules

```text
LiveOps.Manifest
LiveOps.BundlePatch
LiveOps.DataOverlay
LiveOps.LocalizationPack
```

A standalone boxed product may omit them entirely.

---

# XXXVIII. Plugin and Shader Cook

Especially important in V2:

```text
Enabled Render Plugin
+
Used Material Feature
+
Target GPU Capability
↓
Shader Variant Set
```

For example, if the following are not enabled:

```text
MeshShader
RayTracing
VirtualTexture
DLSS
```

the related shader entries / PSOs should not appear in the build.

---

# XXXIX. Plugin and Backend SDK

Third-party SDKs follow only their corresponding Plugin.

For example:

```text
DLSS SDK
→ Upscaler.DLSS

FMOD SDK
→ Audio.FMOD

EOS SDK
→ Online.EOS
```

It must be possible for a project that has not selected them to avoid downloading / compiling them entirely.

---

# XL. V2 Build Profiles

```text
Editor
DesktopClient
MobileClient
DedicatedServer
Benchmark
TrainingHeadless
Cooker
BuildWorker
```

Each profile may have a different Plugin set.

---

# XLI. Common V2 Combinations

### Open World RPG

```text
Physics.Jolt
Character
Navigation.RecastDetour
Navigation.Hierarchical
AI.BehaviorTree
AI.Utility optional
Audio.Miniaudio
UI.Runtime
Terrain
Vegetation
VFX
WorldPartition.Core
WorldPartition.HLOD
World.OriginRebase
RenderFeature.GPUDriven
Animation.ComputeSkinning
```

### MOBA Client

```text
Physics.Jolt
Character
Navigation
Audio
UI.Runtime
VFX
Network.Core
Network.Transport.UDP
Network.Replication
Network.Prediction
Network.Replay
```

### Dedicated Server

```text
World
Scene
Physics
Navigation
AI
Gameplay
DataTable
Network.*
Persistence
```

Strip:

```text
Renderer
UI
Audio
VFX
PostProcess
WebView
```

---

# XLII. V2 Definition of Done

```text
1. Networking can be completely removed from a single-player build.
2. Vendor upscaler SDKs exist only when the corresponding plugin is enabled.
3. HLOD builder / DDC / distributed worker do not enter the shipping client.
4. The DedicatedServer profile does not depend on Renderer / UI / Audio.
5. GPU Driven features can be enabled through a meta-plugin.
6. Motion Matching / GOAP / ML Policy can be independently toggled.
7. World Partition V2 does not force small-map projects to carry adaptive partitioning.
8. Shader families for disabled plugins do not enter the cook.
9. Provider SDK ownership belongs entirely to the provider plugin.
10. Project.lock can pin plugin / provider versions.
```

---


# XLIV. V2 Third-party Plugin SDK Extensions

V2 continues to use the V1:

```text
PluginHost
Stable C ABI
Service Registry
Extension Registry
Bridge Plugin
```

and adds large-scale Production Extension Points.

---

# XLV. Render Feature Plugin SDK

Third parties can register:

```text
Render Feature
RenderGraph Pass Factory
GPU Resource Declaration
Shader Family
Material Extension
Debug Visualization
```

Process:

```text
Third-party Render Plugin
↓
Register Pass Factory
↓
RenderGraph
↓
RHI
```

Prohibited:

```text
Plugin
→ arbitrary vkCmd*
→ arbitrary ID3D12GraphicsCommandList*
```

Bypassing RenderGraph.

RenderGraph still controls:

```text
Barrier
Lifetime
Aliasing
Queue
Dependency
Synchronization
```

---

# XLVI. Custom Navigation Backend

V2 may provide:

```text
INavigationBackend
```

Third parties may implement:

```text
Grid Navigation
Voxel Navigation
Flying Navigation
Custom Crowd Navigation
```

Public boundary:

```text
NavHandle
QueryBatch
POD Result
```

Do not expose Recast native pointers.

---

# XLVII. Custom AI Decision Plugin

Decision Models can be extended independently:

```text
AI.BehaviorTree
AI.Utility
AI.GOAP
AI.Policy
AI.CustomDecision
```

They only need to connect to:

```text
Blackboard
Perception Snapshot
Action Interface
CharacterIntent / Gameplay Command
```

The Engine does not require all AI to use the same graph.

---

# XLVIII. Timeline Track Plugin

Third parties may register:

```text
Custom Timeline Track
Custom Clip
Custom Binding Resolver
Custom Editor Drawer
```

For example:

```text
Weather Track
Quest Track
Dialogue Track
Camera Lens Track
Custom Gameplay Parameter Track
```

Track evaluation must not hold raw Engine pointers.

---

# XLIX. Network / Online Provider Bridge

V2 officially permits:

```text
Custom Transport
Custom Online Provider
Custom Matchmaking
Custom Lobby
Custom Voice
Custom Cloud Save
```

Through:

```text
Provider Service API
```

rather than by modifying Network Core.

---

# L. Distributed Build Worker Plugin

The Build Farm can register:

```text
Custom Build Task
Custom Worker Capability
Custom Artifact Validator
```

For example:

```text
World Generator
Custom Nav Bake
Proprietary Texture Cooker
ML Data Preprocessor
```

Workers only output artifacts and do not directly modify the authoritative Asset DB.

---

# LI. Remote Tool Plugin

The Editor can allow third parties to add:

```text
Remote Device Panel
Network Debug Panel
Custom Profiler Track
Server Console Panel
Streaming Visualization
```

Use the Unified Trace / Remote Inspector Public API.

---

# LII. Plugin Package / Dependency Lock

The V2 Project Package System can manage third-party Plugins:

```text
Plugin Package
├─ Manifest
├─ Binary / Source
├─ Editor Part
├─ Runtime Part
├─ ThirdParty
└─ License Metadata
```

`Project.lock` pins:

```text
Plugin Version
Provider Version
Dependency Version
```

CI and development machines must resolve to the same dependency graph.

---

# LIII. Plugin Build Variants

The same Plugin may provide:

```text
Editor
DesktopClient
MobileClient
DedicatedServer
TrainingHeadless
```

with different implementations / stripping.

For example:

```text
MyOnlinePlugin
├─ Client
└─ Server
```

Not all profiles are required to use the same binary.

---

# LIV. Plugin Profiling / Cost Attribution

The profiler adds:

```text
PluginID
```

as a trace dimension.

The following can be measured:

```text
CPU Time
Jobs
Memory
GPU Pass
IO
Network
Shader Families
Asset Residency
```

Therefore, it can answer:

```text
What is the actual cost of this third-party Plugin?
```

---

# LV. V2 Third-party Plugin Gate

Additional Gates:

```text
11. Third-party Render Features can be integrated through RenderGraph extensions.
12. Custom Navigation Backends can replace Recast without changing the Gameplay API.
13. Custom AI Decision Models can connect to the same Perception / Blackboard / Action framework.
14. Timeline can load third-party Tracks.
15. Online / Matchmaking / Voice / Cloud providers can use Bridge Plugins.
16. Build Workers can register custom cooker tasks.
17. Project.lock can pin third-party Plugin dependencies.
18. The profiler can track CPU / memory / GPU / IO costs by PluginID.
19. DedicatedServer / Client can use different build variants for the same Plugin.
20. Third-party Plugins cannot bypass the RenderGraph / ABI / lifetime contract.
```


# XLIII. V2 Final Principles

```text
Production Scale
→ Optional
```

```text
Multiplayer
→ Optional
```

```text
Large World
→ Optional
```

```text
Vendor SDK
→ Optional
```

```text
Toolchain Feature
→ Editor / Worker only
```

The stronger V2 becomes, the less it can allow all games to bear the cost together.


---

# V2 Complete Scope / Gate

Building on what was completed in V1, V2 formally adds:

```text
Renderer
✓ GPUScene
✓ Compute Culling
✓ Hi-Z
✓ GPU LOD
✓ Indirect Draw
✓ Async Compute
✓ Compute Skinning
✓ Temporal Upscaler Interface
△ Mesh Shader capability path
✓ Terrain Virtual Texturing
```

```text
Large World
✓ Adaptive Quadtree Cell Generation
✓ Hierarchical Cell Group
✓ 3D Volume Partition
✓ World Origin Rebasing
✓ HLOD V2 / Impostor
✓ Persistent Cell State
✓ Headless World Partition Commandlets
```

```text
Networking
✓ Transport
✓ Connection / Protocol Handshake
✓ Replication Schema
✓ Snapshot / Delta
✓ Interest / Dormancy
✓ Client Prediction / Reconciliation
✓ Dedicated Server
✓ Replay
✓ Lobby / Matchmaking Provider boundary
```

```text
AI / Navigation / Animation
✓ Hierarchical Navigation
✓ Crowd
✓ Query Budget
✓ Utility AI
✓ AI LOD
✓ Influence Field
✓ Learned Policy Interface
✓ Self-play Training Bridge
✓ Motion Warping
✓ Inertialization
✓ Pose Search
△ Motion Matching
```

```text
Production
✓ Clang AST Reflection Generator
✓ Externalized World Entity Files
✓ Scene Diff / Merge
✓ Prefab Rebase / Conflict UI
✓ Content-addressable DDC
✓ Shared DDC
✓ Import Worker
✓ Distributed Cook / Shader / HLOD
✓ Live Data Overlay
✓ Remote Device Inspector
✓ Headless Editor Commandlets
``````text
Runtime Expansion
✓ Timeline / Cinematic
✓ Camera Rig
✓ UI Flex / Advanced Grid / RichText / StyleSheet
✓ Surface UI
✓ Accessibility foundation
✓ Room / Portal audio
✓ Media Streaming foundation
△ Capture / Encoder by project profile
```

V3 begins only after V2 is complete.


---

# Appendix — V1 Contract Reference

The full text of the V1 Master Baseline is no longer reproduced in this document, to avoid divergence from the source documents and the need for repeated manual synchronization. V2 fully inherits all of V1’s Architecture Contracts (see “II. Core Contracts Unchanged in V2”). For the complete content, please refer to the source documents themselves:

```text
Cross-platform 3D Engine — V1 Complete Plan
→ Currently corresponds to Master Draft v1.2
→ Includes the Terrain Streaming Boundary Contract with the Character Framework

Cross-platform 3D Engine — V1 AI Implementation Technology and System Plan
→ Currently corresponds to AI Technical Draft v1.2
```

The detailed V1 Plugin / Third-party SDK / Video & Media Contracts and the two V1 Master Definition of Done appendices should likewise be consulted in the V1 documents themselves and are not reproduced here.

Recommended reading order: Before implementing or reviewing this document, first confirm whether the versions of the V1 documents listed above are the latest; this document (V2) describes only the additions and changes, and all existing systems not mentioned in this document shall be governed by the V1 documents.

PR633 native acceptance: both Windows314/314 suites execute bounded Work Graphs and pipeline/inline rays; all36 checks passed before squash merge. Linux365/365 and Metal304/304 compute fallbacks pass. See [the graphics plan](V2_Advanced_Graphics_Capability_Plan.md); full graphics gates remain open.

Modern compute follow-up: opt-in isolated Agility/WARP/DXC preview runtime and three bounded SM6.9/6.10 programs are under implementation; Windows native execution remains pending. See [the graphics plan](V2_Advanced_Graphics_Capability_Plan.md). Full gates stay open.

Bounded SER follow-up adds actual SM6.9 HitObject/Reorder/Invoke and separate OPTIONS22 actual-reordering reporting; native Windows proof remains pending. WARP does not prove thread reordering. See [the graphics plan](V2_Advanced_Graphics_Capability_Plan.md); full DXR/SER gates remain open.

DXR1.2 follow-up adds opt-in real two-state subdivision1 OMM-array/BLAS/TLAS construction and explicitly OMM-enabled traversal. All16 masks are checked against CPU and real explicit-microgeometry compute; Windows native proof remains pending. See [the graphics plan](V2_Advanced_Graphics_Capability_Plan.md); full gates stay open.

VRS Tier2 follow-up adds bounded immutable rate images, source snapshot/reset/generation admission and a hardware SV_ShadingRate witness. Native Windows preview evidence is pending; full-rate fallback remains explicit. See [the graphics plan](V2_Advanced_Graphics_Capability_Plan.md); full Ultimate gates stay open.

Modern compute lower-profile equivalents are under construction: explicit LongVectorReference, LinearAlgebraReference and GroupSharedReference variants preserve the accepted fixed-recipe buffer ABI on baseline Slang DXIL6.0/SPIR-V/Metal. The existing preferred/fallback policy remains explicit; these variants do not claim SM6.9/6.10 execution. Linux native parity and lifetime/synchronization validation are recorded in the advanced-graphics plan; hosted platform validation remains required before acceptance.


> **✅ NavMesh surface funnel Linux reference accepted (2026-12-04):** An explicit ResolveFunnel
> consumes the existing scheduled triangle corridor, preserves oriented shared edges and removes XZ
> centre/midpoint detours. Ordered crossings retain actual terrain height and slope breaks; repeated,
> stale or numerically unresolved corridors fail whole under bounded scans/storage. The optional
> Runtime residency owner uses it after demand/retirement checks; gameplay retains movement authority.
> The original midpoint API, scheduler cost and NXNM format remain. Analytic straight/L/U/reverse/
> slope/bounds cases passed all four profiles at `287bb8f9` in manual Action `47296966739`,
> 62client/27headless per link mode,178 executions, zero skips/failures/errors. Both clients passed
> the actual Runtime residency consumer.
> See [contract and validation](../../Tests/AI/navmesh-funnel-validation.md). Off-mesh links, clearance/
> Recast/obstacles, global/geodesic optimality and full production V2-M7 remain open.


> **✅ Independent AAC CPU decoding Linux reference accepted (2026-12-04):** The optional
> MediaDecoder adds real memory-only AAC-LC mono/stereo8–48kHz decoding into owning normalized PCM,
> sharing the bounded fMP4/custom-AVIO contract and existing FFmpeg SDK (explicit5.1+ channel-layout
> floor). A single-slot Core owner preserves cancellation/epoch/lifetime rules. Independent CLI sample,
> tone/channel/clipping, worker and actual HLS HTTP-to-GameplayAudio capture cases enter65client/
> 27headless per link mode (184 executions) passed at `b7c54844` in manual Action `47301246990`,
> zero skips/failures/errors. Both clients passed actual codec/worker/HTTP/mixer cases and existing
> H264 regressions; all four passed configured SDK/stripping graphs. See
> [contract and validation](../../Tests/MediaDecoder/audio-decoder-validation.md). Physical audibility,
> muxed A/V/device clocks, gapless encoder-priming continuity, live/DRM and full V2-M9 remain open.


> **✅ Typed NavMesh off-mesh routes Linux reference accepted (2026-12-04):** A copied bounded
> directed/bidirectional catalog activates stable anchor pairs only while both endpoint tiles are
> resident. Atomic topology changes invalidate immutable scheduled-query results. ResolveRoute emits
> surface-funnel legs with explicit gameplay action handoffs; surface-only APIs refuse connectors.
> The Runtime owner checks mapped/selected/ready endpoints even during delayed physical retirement.
> Real graph/worker/capacity/island/direction and Runtime file/residency cases enter66client/28headless
> per link mode (188 executions) passed at `7a43a067` in manual Action `47304780899`,
> zero skips/failures/errors. Both clients passed actual Runtime file/residency action gates. See
> [contract and validation](../../Tests/AI/navmesh-offmesh-validation.md). Gameplay action execution,
> agent ability/collision/animation, Recast/clearance/obstacles, production authoring and full V2-M7 remain open.


> **✅ Per-query navigation traversal policy Linux reference accepted (2026-12-04):** Bounded
> canonical action/cost values are copied at Submit for synchronous/Core query paths. Directed
> topology metadata and off-mesh authored/per-agent costs select allowed routes independently per
> agent. Completed paths retain exact policy snapshots; explicit typed/Runtime consumers reject
> changed policy or forbidden actions without relying only on mesh generation. Legacy unfiltered
> behavior remains; filtered paths require explicit consumption. Real route/metadata/value/snapshot/
> coalescing and Runtime file/residency cases enter67client/29headless per link mode (192 executions),
> passed at `8d6dd242` in manual Action `47308755697`, zero skips/failures/errors; both clients
> passed actual Runtime file/residency exact-policy gates. See [contract and validation](../../Tests/AI/traversal-policy-validation.md).
> Character action execution/clearance/collision/animation, Recast/obstacles, production authoring and full V2-M7 remain open.


> **✅ Continuous translation warp retarget Linux reference accepted (2026-12-04):** Explicit
> remaining-window Hermite correction preserves requested correction velocity and the original
> deadline while copying actual double world position/new target. AnimationIntegration retains
> one motor/controller authority, live pose history, streaming hold/latest-target resume and
> transactional tick/seek guards. Independent three-axis/derivative and real compressed-pose/
> wall-rebase/replay cases passed both clients at `d2ed047e` in manual Action `47311977574`;
> all four profiles passed68 client/29 headless per link mode (194 executions), zero skips/failures/errors. See [contract and validation](../../Tests/Runtime/retargeted-character-runtime-validation.md).
> Rotation, automatic target tracking/obstacles, speed/acceleration limits, graph/event/cook,
> physical devices and full production Motion Warping/V2-M8 remain open.


> **✅ Native Recast source cooking Linux reference accepted (2026-12-04):** Default-OFF
> NavMeshCook uses actual Recast raster/filter/height/radius/climb/region/contour/poly operations
> within bounded input/voxel domains and emits only strict owning NXNM triangles. AI remains
> Core-only; enabled headless cooking has no Runtime/Renderer/RHI. Shipping/profile/SDK stripping
> and missing-SDK refusal, actual profile geometry, Core cook, file streaming and scheduled surface
> query cases passed all four profiles at `3a52d93d` in manual Action `47317612351`;
> 70 client/31 headless per link mode (202 executions), zero skips/failures/errors.
> See [contract and validation](../../Tests/NavMeshCook/recast-cook-validation.md). Multi-tile seam/
> detail/dynamic obstacle production, authoring/rollout, physical and full V2-M7 remain open.


> **✅ One-bake exact-seam atlas Linux reference accepted (2026-12-04):** NavMeshCook partitions
> one existing bounded native Recast domain into1..32 keyed cells. Verified integer lattice plus
> checked exact fractions/corner/plane interpolation preserve bit-identical3D seams; boundary-safe
> triangulation and exact area sums retain coverage without epsilon welding. Every child and the
> combined topology retain strict NXNM limits. Actual fractional/sloped/32-cell/order/Core/file/
> scheduled route cases passed all four at `8524a9fe` in manual Action `47322878951`;
> both clients passed actual Runtime mapped-ready retirement,71 client/32 headless per link mode
> (206 executions), zero skips/failures/errors. See [contract and validation](../../Tests/NavMeshCook/atlas-validation.md).
> Independent padded tiles/larger domains/detail/dynamic obstacles, production catalogs/rollout,
> physical and full V2-M7 remain open.


> **✅ Conservative dynamic NavMesh overlay Linux reference accepted (2026-12-04):**
> AI owns up to 64 finite closed AABBs; conservative 3D triangle/chord overlap disables entire faces
> or validated off-mesh links without changing NXNM geometry/revisions/residency. Canonical no-op,
> atomic invalid rollback and existing-generation freshness persist through file publication/reload.
> Actual Core stale/detour and Runtime geometry-ready/retirement cases passed at `550d3954` in
> manual Action `47327603679`, 72 client/33 headless per link mode (210 executions), zero skips/failures/errors. See [contract and validation](../../Tests/AI/navmesh-blockers-validation.md).
> Hosts supply clearance-expanded bounds and movement authority. Carving/avoidance, production
> catalogs/rollout, physical/non-Linux devices and full V2-M7 remain open.


> **✅ Owning streamed surface character follower Linux reference accepted (2026-12-04):**
> Optional AIIntegration owns a copied demand-validated surface corridor and actual StandardCharacterMotor.
> Each accepted tick re-funnels from actual feet, stops at the next corner and advances only within
> the collision-resolved admitted prefix. Stale/demand/deviation, collision-readiness, zero-speed and
> arrival holds clear velocity; invalid/action/policy admission preserves old state. Actual Core/file/
> Runtime/L-corner/wall/retirement cases and eight configured source graphs passed at `63ddb3d0` in
> manual Action `47332033079`, 74 client/34 headless per mode (216 executions), zero skips/failures/errors. See [contract and validation](../../Tests/Runtime/navmesh-character-follower-validation.md).
> Runtime/AI keep their original dependency direction. Production movement/avoidance, root-motion/
> typed action handoff, physical/non-Linux devices and full V2-M7 remain open.


> **✅ Bounded asynchronous navigation goals Linux reference accepted (2026-12-04):**
> AIIntegration owns up to 64 goals/followers and 64 retained query tickets, with one shared 1..32
> Core job budget. Latest goals coalesce behind actual cancelled/orphaned ticket retirement;
> request/goal/world identity refuses late results, and actual-foot/node/goal/generation failure
> keys prevent retry storms. Deny-all-action surface paths drive existing actual motor followers;
> stale/demand/deviation automatically replans without synchronous search. Real gated-worker/
> Runtime/file/64-agent/backpressure/teardown cases passed at `480a7f43` in manual Action
> `47335750232`, 75 client/34 headless per mode (218 total), zero skips/failures/errors. See [contract and validation](../../Tests/Runtime/navmesh-navigation-goals-validation.md).
> Production movement/avoidance, root-motion/action orchestration, physical/non-Linux and full V2-M7 remain open.


> **✅ Core-only CPU capture encoder Linux reference accepted (2026-12-04):**
> Default-OFF MediaEncoder consumes bounded opaque RGBA/CFR and optional normalized PCM, using real
> system libx264/AAC and a capped seekable memory-only MP4 writer with full codec/trailer drain.
> One copied Core job/ready slot retains cancellation/epoch lifetime; workers never borrow owner.
> Explicit headless export has no Runtime/Renderer/RHI;12 optional/shared-SDK/missing-SDK source
> graphs and actual native/CLI pixel/PCM/PTS/worker cases passed at `58b899cb` in manual
> Action `47344933436`:79 client/38 headless per mode (234 total), zero skips/failures/errors. See [contract and validation](../../Tests/MediaEncoder/capture-encoder-validation.md).
> Hosts retain acquisition/readback/clock authority. Physical/non-Linux, hardware/live/production
> encoders, arbitrary A/V clocks/gapless editing and full V2-M9 remain open.


> **✅ Compressed local GPU pose sampling cloud reference accepted (2026-12-04):**
> Optional GpuSkinning now owns unchanged adjacent NPS1 samples and dispatches native compressed
> TRS/shortest-arc quaternion interpolation for1..256 joints, with fixed ABI guards and explicit
> result/consumer lifetime. CPU sampling remains independent; no production GPU readback is added.
> Forty CPU/native oracle cases and12 raw guards per native profile enter the six-profile focused
> matrix (38 executions), plus236 regular cloud cases, passed at `81356b76` in manual Action
> `47348668579`:274 executions, zero selected skips/failures/errors. Four profiles executed actual
> Vulkan/DX12 software compute; two compiled actual offline Apple Metal shaders. See
> [contract and validation](../../Tests/GpuSkinning/pose-sampling-validation.md).
> Hierarchy/inverse-bind palettes, blending/history/graphs/root motion, draw/cook integration,
> physical/Metal device/performance and full V2-M8/GFX gates remain open.


> **✅ GPU sampled hierarchy deformation cloud reference accepted (2026-12-04):**
> Optional GpuSkinning now runs compressed pose sampling, depth≤64 hierarchy/inverse-bind normal
> palettes and1..4096-vertex deformation in three native compute stages with explicit buffer barriers.
> One owning result retains pipelines/resources and later consumer fences without production CPU
> pose/matrix/vertex readback; in-place root translation preserves CPU gameplay/root-motion authority.
> Forty-nine CPU hierarchy/normal/vertex oracle cases and13 raw guards enter four native software
> profiles, with two actual offline Metal profiles (48 focused cases) plus238 regular cases, passed
> at `618845e2` in manual Action `47353748438`:286 executions, zero selected skips/failures/errors.
> Four profiles executed actual Vulkan/DX12 software compute; two compiled three Apple Metal shaders offline.
> See [contract and validation](../../Tests/GpuSkinning/animated-skinning-validation.md).
> Full blend/history/graph/retarget/root-motion/cook/draw integration, physical/Metal-device/performance,
> asynchronous RHI ownership and complete V2-M8/GFX gates remain open.


> **✅ Masked two-pose GPU blending cloud reference accepted (2026-12-04):**
> Optional GpuSkinning now samples two compressed clips, applies1..256 per-joint masks and weighted
> quaternion nlerp, then evaluates hierarchy/normal palettes and vertices in five actual GPU stages
> with four explicit dependencies and no production CPU readback. Exact effective endpoints retain
> selected pose bits; all resources/consumer fences are owned, and single-clip behavior remains three
> stages. Forty-six CPU/endpoint/vertex oracle chains and15 raw validation cases per native profile
> enter four Vulkan/DX12 software and two offline Metal profiles (58 focused) plus240 regular cases,
> passed at `7a88a944` in manual Action `47360616659`:298 executions, zero selected skips/failures/errors.
> Four profiles executed actual Vulkan/DX12 software compute; two compiled four actual Apple Metal
> shaders offline. See [contract and validation](../../Tests/GpuSkinning/pose-blending-validation.md).
> Multiway/additive/inertial/graph/clock/root-motion/retarget/draw/cook integration, physical/Metal-device/
> performance, asynchronous RHI ownership and full V2-M8/GFX gates remain open.


> **✅ Synchronized two-clip GPU playback cloud reference accepted (2026-12-04):**
> Optional GpuSkinning owns two compressed clips/masks and uses existing SyncGroup marker/phase/
> leader clocks to drive the five-stage GPU sampling/blend/hierarchy/deformation chain. Preview
> does not advance; Update publishes clocks only after native dispatch succeeds. Stable clip order,
> normalized weights, all-zero pause, atomic rebind/failure and source/output lifetime are explicit.
> Thirty-six actual CPU-clock/pose/vertex frames per native profile enter four software Vulkan/DX12
> and two offline Metal profiles (68 focused), plus240 regular cases, passed at `4e4fa04b` in
> manual Action `47365459774`:308 executions, zero selected skips/failures/errors. Four profiles executed
> software Vulkan/DX12; two compiled C++/four actual Apple Metal shaders offline. See
> [contract and validation](../../Tests/GpuSkinning/synchronized-skinning-validation.md). Multiway/
> additive/inertial/retarget/root-motion/events/draw/cook, physical/Metal-device/performance,
> asynchronous RHI and full V2-M8/GFX gates remain open.


> **✅ Native UDP Linux/macOS liveness cloud reference accepted (2026-12-04):**
> Preserve original macOS mimalloc failure and unchanged5ms heartbeat/25ms timeout/100tick/current1ms
> kernel-turn oracle. Add actual bounded two-way ping/pong/no-application and exact silent/lost-close
> boundaries, plus a separate unpaced diagnostic that never counts as successful native testing.
> Four isolated headless Linux/macOS link-mode profiles require actual mimalloc/OpenSSL and19 cases
> plus50 original UDP repeats each (276 focused), alongside240 regular regressions, passed at
> `b011230e` in manual Action `47369751363`:516 executions, zero selected skips/failures/errors.
> Actual macOS unpaced diagnostics reproduce accelerated-clock closure; all51 paced UDP executions
> per native profile pass. Diagnostic closure outcomes remain outside successful native counts.
> See [scope and evidence](../../Tests/Network/native-udp-liveness-cloud-validation.md). Windows,
> physical-device, hosted/listener/key/PKI/NAT/physics prediction and full V2 gates remain open.


> **✅ Windows native networking cloud reference accepted (2026-12-04):**
> Extend the existing headless mimalloc/OpenSSL matrix to Windows Modular/Monolithic with actual
> MSVC and full hosted SDK/runtime DLL identities. Bind the executable to its configured CTest
> command and selected SDK libraries to imported targets; production transport and all original
>19cases/50UDP repeats/heartbeat/deadline/no-skip oracles remain unchanged. Six actual Linux/macOS/
> Windows profiles passed414 focused plus240 regular executions at `e6c28004` in manual
> Action `47374483409`:654 required executions, zero selected skips/failures/errors. Both Windows modes
> executed actual IPv4/IPv6/DTLS/process/session/diagnostics/allocator cases and50 UDP repeats each;
> selected SDK/runtime/CTest/JUnit/log identities were independently verified. See
> [scope and evidence](../../Tests/Network/native-windows-cloud-validation.md). Physical-device,
> hosted/listener/key/PKI/NAT/physics prediction and full V2 gates remain open.


> **✅ Bounded shared-port UDP/DTLS router cloud reference accepted (2026-12-04):**
> Network now owns one bound port with explicit canonical peer admission, per-peer/global packet/
> payload-byte/MTU/pump limits, owning FIFO queues, fixed-peer/backpressure sockets and explicit
> root pumping. Unknown traffic drops without peer allocation; child/removal/reuse/root-close
> lifetimes are isolated. Actual three-peer IPv4/IPv6 UDP/DTLS and four-process hosts enter six
> native profiles (432 focused) plus252 regular cases passed at `c98e9d54` in manual Action
> `47384498945`:684 required executions, zero selected skips/failures/errors. Ten actual job/ZIP/JUnit/
> SDK/source/log identities and all three router proof markers per profile were independently verified. See
> [contract and validation](../../Tests/Network/datagram-router-validation.md). Automatic/cookie
> admission, wire epochs/key/PKI/NAT/discovery/migration, physical/performance/production and full
> V2 gates remain with their existing owners and stay open.


> **✅ MotionMatching character owner Linux reference accepted (2026-12-04):**
> Optional MotionMatchingIntegration owns staged playback/history and one actual Runtime motor,
> copied yaw/root conversion, streaming holds and atomic query/math/collision failure recovery.
> Clone snapshots share only immutable assets; tick fences survive Reset/Bind and root diagnostics
> are applied only once. The42-module graph retains lower Foundation-only and Runtime boundaries.
> Actual compressed selection/interruption/collision/hold/teleport/teardown and1,000-tick analytic
> replay plus12 configured optional/Shipping/headless graphs passed at `2e42e955` in manual
> Action `47389288701`:260 required executions, zero selected skips/failures/errors. Four actual
> job/ZIP/source/recipe/JUnit/SDK/stripping identities were independently checked. See [contract and validation](../../Tests/MotionMatching/character-runtime-validation.md).
> Devices, production graph/event/cook/catalogs, root rotation/warping, GPU quality and full
> MotionMatching/V2-M8 remain open.


> **✅ Bounded authored clip events Linux reference accepted (2026-12-04):**
> Foundation-only Animation owns canonical event tracks with half-open interval/seam ordering and
> preflight output bounds. MotionMatching owns optional matching-duration/loop tracks and emits only
> the newly selected accepted root/pose interval; skip/bootstrap/zero ticks synthesize nothing.
> Actual character owner holds clear old packets, while motor/quota failures preserve event/actor/
> clock/history/tick state for retry. Gameplay owns dispatch/deduplication. Dense4,096-interval
> references, selected loop/switch/clamp/clone and actual collision/hold/rollback cases passed at
> `19de0903` in manual Action `47396559981`:268 required executions, zero selected skips/failures/errors.
> Four actual job/ZIP/source/recipe/JUnit/SDK/stripping identities and all three event markers were
> independently checked; eight-source/eight-profile Animation stays Foundation-only. See
> [contract and validation](../../Tests/Animation/clip-events-validation.md). Production state/graph/
> dispatcher/schema/cook/catalogs, reverse events, GPU authority, devices/quality/full V2-M8 stay open.

> **✅ Owned deferred native command submission — selected cloud reference accepted:**
> Explicit default-off RHI admission transfers up to64 command lists into fixed completion-owned
> storage, polls actual Vulkan fences/D3D12 queue fences/Metal command buffers, and collects commands
> only after completion. Legacy borrowed Submit stays synchronous. GPU skinning, compressed pose
> sampling and synchronized five-stage frames use the owning path only on admitted devices; their
> result owners collect commands before releasing assets. Pre-accept refusal and accepted-uncertain
> pin/drain remain distinct. See [contract and validation](../../Tests/Renderer/owned-submission-validation.md).
> Manual Action `47409071444` at `93fdb93c` passed270 regular plus90 focused executions,
>360 total, zero selected skips/failures/errors; ten source-bound ZIP/JUnit/SDK/shader/ownership
> identities were independently verified. Native Vulkan/DX12 outputs
> and macOS compilation/offline Metal are separate evidence. Full parallel recording, graph-owned
> asynchronous retirement, queue-family/timeline/aliasing integration and physical/full gates stay open.

> **✅ Owned deferred RenderGraph completion — selected cloud reference accepted:**
> Explicit ExecuteDeferred returns a move-only owner for final-cohort completion and graph-created
> textures. It joins all recording jobs, uses admitted RHI SubmitOwned, waits once before successor
> callbacks, caps cohorts at64 and collects commands before transient release. Legacy Execute stays
> synchronous. Graph/pool teardown, move/retry/destructor/quarantine and cancellation/error lifetimes
> have dedicated portable contracts; actual graphics pixels and Compute/WAW/Indirect CPU-oracle
> paths passed276 regular plus116 focused executions (392 total) at `0669544a` in manual
> Action `47415352226`, zero selected skips/failures/errors. Ten actual ZIP/source/recipe/JUnit/SDK/
> shader/native/model identities were independently verified. See
> [contract/native validation](../../Tests/Renderer/deferred-graph-validation.md). Physical/Metal-device,
> native queue-family/timeline/aliasing, performance and full parallel/V2-GFX acceptance stay open.

> **✅ Masked additive CPU pose layers — selected Linux native reference accepted:**
> AdditivePoseMixer owns up to16 compressed/reference/mask layers and512 joints with1,048,576
> aggregate samples. Authored order composes compensated translation, shortest parent-local rotation
> deltas and multiplicative scale; invalid assets/inputs/results preserve binding and return no pose.
> Actual character palette, inertial interruption,360 motor ticks, collision/hold/rollback and
> independent1,024-case matrix oracles passed280 required executions at `504f588e` in manual
> Action `47423679904`, zero selected skips/failures/errors. Four ZIP/source/recipe/JUnit/SDK/proof
> identities and eight selected source hashes were independently verified. All four profiles produced
> nine-source/eight-profile Foundation-only/stripping evidence. See
> [contract/native validation](../../Tests/Animation/additive-pose-validation.md). GPU additive,
> state/clock/event/cook/authoring, physical/performance and full M8 gates remain open.


> **✅ Bounded GPU additive cloud reference accepted (2026-12-04):**
> A separate owned reference/mask config extends the existing four-binding pose-combination
> program with one parent-local shortest-principal additive layer, preserving legacy nlerp bytes.
> A separate shader variant and three native backend extent checks protect reference reads;
> the optional owner records compressed base/overlay
> sampling, additive composition, hierarchy/palette and skinning in five GPU stages/four dependencies.
> Actual58 CPU-pose/palette/normal/vertex oracle cases, eighteen raw guards and owned118-command
> retirement passed at `b1230c0a` in manual Action `47430757783`:282 regular plus130 focused,412
> required executions, zero selected skips/failures/errors. Ten ZIP/source/recipe/JUnit/SDK/shader
> identities were independently verified, including five actual offline Apple Metal artifacts. See [contract and validation](../../Tests/GpuSkinning/additive-pose-validation.md).
> Multi-layer GPU additive, production clocks/state/events/history/cook/draw, physical/Metal-device/
> performance and full M8/GFX remain open.


> **✅ Authored character playback Linux reference accepted (2026-12-04):**
> The existing optional AnimationIntegration bridge now owns64 explicit gameplay-selected clips,
> compressed TRS clocks, incoming-only root/events, visible inertial transitions and one actual motor.
> Catalog generations, strict ticks, zero-time bootstrap/seek/reset and streaming holds preserve
> transaction boundaries; palette/quota/motor failure retains actor/history/clock/events for retry.
> Actual analytic Idle/Walk/Run, full palettes, yaw/collision,1,024-tick replay and exact catalog/
> sample/event budgets plus eight graph/strip profiles passed286 required cases at `026e1a3f`
> in manual Action `47436143846`, zero selected skips/failures/errors. Four ZIP/source/recipe/JUnit/SDK/
> proof identities and nine selected input hashes were independently verified.
> See [contract and validation](../../Tests/Runtime/authored-character-player-validation.md).
> Automatic state conditions/graphs, marker/additive/retarget/GPU adapters, authoring/cook,
> physical/performance and full V2-M8 remain open.


> **✅ Typed automatic character states Linux reference accepted (2026-12-04):**
> The existing optional bridge compiles numeric-ID states/transitions and Bool/Float/Int64/Trigger
> conditions around the accepted authored player. Priority/ID ordering, one edge per ready boundary,
> residency/nonloop completion gates and same-clip/self reentry retain actual pose/root/events/motor
> authority. Trigger consumption and state publication commit only after whole tick success;
> holds/bootstrap/failure preserve pending inputs and strict generation/tick/clone contracts.
> Actual64/64/256/8 graph budgets, numeric extremes, rollback/collision and1,024-tick independent
> state/explicit-player/root/event replay passed290 required cases at `ab8faf22` in manual
> Action `47440406468`, zero selected skips/failures/errors. Four ZIP/source/recipe/JUnit/SDK/proof
> identities, all twelve selected hashes and eight actual three-source bridge/stripping graphs were
> independently verified. See [contract and validation](../../Tests/Runtime/authored-state-machine-validation.md).
> Blend/hierarchical graphs, normalized exit phases, marker/additive/retarget/GPU/compiler/cook/editor,
> physical/performance/non-Linux and full V1/V2 animation gates remain open.

> **✅ Authored character masked layer clocks — Linux reference accepted:**
> The existing optional player/state bridge owns up to16 compressed reference/mask layers with
> independent loop/nonloop clocks, explicit active weights/restarts and authored composition order.
> Layered incoming/prehistory sampling precedes visible inertial correction and CPU palettes; base
> root/events retain one real motor authority. Holds/seek/reset/clone and palette/event/motor refusal
> stage clocks/history/actor/state/Trigger commit together. Analytic TRS/quintic/matrix, actual wall,
> same-tick recovery and1,024-step independent replay plus16/512/shared1,048,576 bounds passed.
> Manual Action `47444105479` at `482f399a` passed all294 required cases, zero selected skips/
> failures/errors. Four ZIP/source/recipe/JUnit/SDK/proof identities and15 selected hashes were
> independently verified, including actual eight three-source bridge/stripping graphs. See
> [contract and validation](../../Tests/Runtime/authored-character-layers-validation.md). GPU/marker/
> general blend graph/cook/editor, devices/performance and full animation gates remain open.

> **✅ Any-state interruption and normalized exit policy — Linux reference accepted:**
> Explicit global/local edges share deterministic priority/ID order; global self-reentry is opt-in.
> Prior ready-boundary exit gates use unwrapped source progress including entry offsets, preserving
> multiple loop crossings up to1,024 cycles; nonloops clamp. Bootstrap/holds and transactional
> Trigger/state/layer/player/motor publication retain existing contracts. Exact boundaries/wrap/
> ordering/reentry/metadata, real quota/layer retry and1,024-step independent state/root/pose replay
> passed296 required cases at `60206570` in manual Action `47446689290`, zero selected skips/
> failures/errors. Four ZIP/source/recipe/JUnit/SDK/proof identities and15 selected hashes were
> independently verified, including all eight state inputs and actual eight bridge graphs. See
> [contract and validation](../../Tests/Runtime/animation-transition-policy-validation.md). Recurring
> phase windows, hierarchy/general blend/cook/editor, devices and full animation gates remain open.

> **✅ Runtime paragraph editing and IME bridge — Linux reference accepted:**
> Existing optional RuntimeTextLayout borrows the Runtime TextEditBuffer for actual grapheme-safe
> selection/replacement/backspace/delete and codepoint-range IME single-undo commit/cancel. Exact
> paragraph source identity gates native bidi/ligature/wrapped hits; source/maps/caret/history stage
> together. Existing one-point insertion/history and no Runtime ICU/reverse edge remain. Actual
> fonts/Unicode/IME/stale-source/teardown,512-step independent edit replay and4096-byte/1024-scalar/
> 64-history bounds passed302 required cases at `1df33e3c` in manual Action `47450762774`,
> zero selected skips/failures/errors. Four ZIP/source/recipe/JUnit/SDK/font/proof identities and25
> selected hashes were independently verified; allfour ten actual two-source layout graphs passed. See
> [contract and validation](../../Tests/RuntimeTextLayout/paragraph-editing-validation.md). Visual
> affinity/selection/preedit rendering, rich styles, OS IME/devices and full V2-M9 remain open.

> **✅ Owning paragraph edit presentation — Linux reference accepted:**
> Current editor snapshots project preedit without committing. Actual native shaping-cluster edges
> produce selection backgrounds, explicit bidi/wrap/ligature caret affinity and preedit underlines
> in one owning indexed UiDrawData packet. White/glyph IDs, rebasing, painter order, physical scissor,
> quotas/errors and font/editor/buffer teardown ownership retain host/surface authority. Independent
> native metrics and indexed-quad CPU pixels, bidi gaps/partial ligatures/preview/lifetime/refusal
> cases passed306 required executions at `6d58541a` in manual Action `47454913365`, zero selected
> skips/failures/errors. Four ZIP/source/recipe/JUnit/SDK/font/proof identities and28 selected hashes
> were independently verified, including actual ten three-source/private-ICU/stripping graphs. See
> [contract and validation](../../Tests/RuntimeTextLayout/edit-presentation-validation.md). GPU/display/
> OS IME, visual keyboard/rich attributes/newline markers and full V2-M9 remain open.

> **✅ Runtime paragraph visual navigation — Linux reference accepted:**
> Existing optional RuntimeTextLayout adds retained actual clicked/navigated native caret geometry,
> visual left/right/up/down/physical line ends, selection extension/collapse and sticky vertical X.
> Exact reflow fallback, projected IME exclusion and presentation affinity share native cluster stops;
> source/history remain unchanged. Actual bidi/wrap/ligature/click/render/vertical,1024-step replay and
> quota/refusal cases passed310 required executions at `68980847` in manual Action `47457804148`,
> zero selected skips/failures/errors. Four ZIP/source/recipe/JUnit/SDK/font/proof identities,29 selected
> hashes and ten actual three-source/private-ICU/stripping graphs were independently verified.
> See [contract and validation](../../Tests/RuntimeTextLayout/visual-navigation-validation.md).
> GPU/display/OS IME, rich attributes/platform keyboard policy and complete V2-M9 remain open.

> **✅ Prepared audio DSP chains — Linux reference accepted:**
> Existing optional AudioPlayback prepares owned bounded stereo gain, RBJ low/high-pass/peaking EQ,
> linked compressor/limiter and feedback delay, then processes real mixed voice sums before clipping.
> Process preflights input and performs no allocation, locking or IO; preparation runs separately.
>32 nodes/16MiB delay/4096 frames, history/reset/tail/consumed-failure and output-owned
> reload hooks retain existing event/residency/bus authority. Actual independent signal/transfer,
>1024 no-allocation calls, limit and real mixer/reload cases passed316 required executions at `a6c051ff` in manual Action `47461003127`;
> zero selected skips/failures/errors. Four ZIP/source/recipe/JUnit/SDK/proof identities,39 selected
> hashes and nine actual two-source optional/no-reverse/stripping graphs were independently verified. See [contract and validation](../../Tests/AudioPlayback/dsp-validation.md).
> Physical quality/drivers, realtime scheduling, general graphs/automation/spatialization and full V2-M9 remain open.

> **✅ Prepared audio DSP routing graph — Linux reference accepted:**
> Existing two-source optional AudioPlayback shares the prepared node kernel between serial and
> compiled ID-canonical stereo DAGs: weighted signed fanout/mix/dry-wet paths, one state advance per
> node, no intermediate float clipping and fixed no-allocation/lock/IO processing.32 nodes/128 edges/
>2228224 scratch bytes/16MiB delay, topology/reachability/refusal, owned chain↔graph replacement,
> actual event/bus/residency/tail/consumed-output authority are covered by independent scalar and
>1024 no-allocation replay/partition/permutation/limits/real mixer cases passed322 required executions at `eddb21c5` in manual Action `47463745918`.
> Zero selected skips/failures/errors. Four ZIP/source/recipe/JUnit/SDK/proof identities,40 selected
> hashes and nine actual two-source optional/no-reverse/stripping graphs were independently verified; see [validation](../../Tests/AudioPlayback/dsp-graph-validation.md).
> Automation/multi-input/convolution/spatialization, realtime/physical quality and full V2-M9 stay open.

> **✅ Sample-accurate DSP graph automation — Linux reference accepted:**
> Existing prepared graphs accept256 ordered block events for gain/threshold/delay wet-feedback/
> signed routing; bounded1048576-frame double ramps persist, interrupt from last-used values and
> cancel/reset with explicit authored-state semantics. Whole-batch preflight precedes DSP/sample
> mutation and real mixer voice consumption; fixed staging, consumed-output/no-replay and mode
> ownership retain existing event/residency authority. Independent scalar/partition/dynamics/delay/
>1024 no-allocation replay, full ramp/event bounds and actual PCM failure/reopen cases passed328 required cloud
> executions at `27a15ebe` in manual Action `47466303712`, zero selected skips/failures/errors.
> Four ZIP/source/recipe/JUnit/SDK/proof identities,41 selected hashes and nine actual two-source
> optional/no-reverse/stripping graphs were independently verified. See [validation](../../Tests/AudioPlayback/dsp-automation-validation.md).
> Structural/filter/Timeline/device automation, convolution/spatial/physical/RT and full V2-M9 remain open.


> **✅ Runtime Timeline to DSP playback — Linux reference accepted:**
> The existing optional AudioPlayback module copies bounded scalar Timeline tracks into stable DSP
> targets, with Play/Pause/Seek/Loop, interval-end sample evaluation, fixed256-event whole-block
> admission and explicit nonloop final partial intervals. A mixed-consumption diagnostic commits
> control time through failed output without replay; no physical/global clock or PCM seek is implied.
> Pure Runtime curve lookup retains one interpolation authority. Actual cloud evidence covers real
> PCM, fractional keys, partitions/loops,1024 allocation probes, metadata quotas and reload ownership.
> Passed334 required executions at `3dcd2344` in manual Action `47469623193`, zero selected skips/failures/errors.
> Four ZIP/source/recipe/JUnit/SDK/proof identities,46 selected hashes and nine actual three-source
> optional/no-reverse/stripping graphs independently verified; see [validation](../../Tests/AudioPlayback/timeline-validation.md).
> other Timeline tracks, nested/section/blend sequencing, device clocks, physical/RT and full V2-M9 remain open.


> **✅ Bounded 3D spatial voice profiles — Linux reference accepted:**
> The existing optional AudioPlayback module owns listener/emitter snapshots and resolves normalized
> listener orientation, equal-power pan, inverse-distance/hard-max/cone attenuation and clamped radial
> Doppler into actual PCM voice channel gains and cursor rate. Explicit stereo point sources fold to
> mono; Clear restores legacy stereo. All-voice listener changes stage256 bounded values; voice render
> copies with reload state, composes existing event/manual-or-room gains and precedes shared DSP.
> Actual cloud validation covers scalar geometry/rate oracles, actual PCM/failed-sink/cursor/reload,
> metadata bounds and1024 allocation probes; see [validation](../../Tests/AudioPlayback/spatial-validation.md).
> Passed340 required executions at `afaa251b` in manual Action `47471545631`, zero selected skips/failures/errors.
> Four ZIP/source/recipe/JUnit/SDK/proof identities,50 selected hashes and nine actual four-source
> optional/no-reverse/stripping graphs independently verified. HRTF/convolution/geometric occlusion,
> high-quality resampling/smoothing, multilistener/device clocks, physical/RT and full V2-M9 stay open.


> **✅ Zero-latency partitioned impulse convolution — Linux reference accepted:**
> Existing serial/DAG DSP prepares copied exact-rate mono/independent-stereo1..65536-frame responses,
> a64-tap direct head and128-point uniformly partitioned FFT tail. Arbitrary block sizes retain zero
> added latency; aggregate16MiB-default/64MiB-max buffer payload is distinct from delay/scratch.
> ConvolutionWet reuses step/ramp/cancel/reset and Runtime Timeline controls; owning replacement,
> shared fanout, post-voice tails and failed-output/no-replay retain existing authority. Actual native
> scalar FIR, FFT boundary/maximum response,1024 allocation replay and actual PCM/Timeline/failure
> validation: [contract](../../Tests/AudioPlayback/convolution-validation.md). Five-source optional graphs
> passed346 required executions at `e4f6d627` in manual Action `47473740614`, zero selected skips/failures/errors.
> Four ZIP/source/recipe/JUnit/SDK/proof identities,53 selected hashes and nine actual five-source
> optional/no-reverse/stripping graphs independently verified. IR streaming/crossfade/room sends,
> HRTF/performance/physical/RT/full V2-M9 stay open.


> **✅ Core job DSP graph/IR preparation — Linux reference accepted:**
> The existing optional AudioPlayback module borrows Core JobSystem for copied owning graph/IR
> preparation, shared allocation-free Inspect/Create footprint admission, eight bounded outstanding
> slots and separate copied/prepared reservations. New accepted requests supersede old results;
> cancellation/stale charges last through terminal cleanup, with64 bounded receipts. Only newest
> Ready state transfers on the audio owner thread, preserving voice/output until explicit apply;
> incompatible rate/owner remains retryable. Actual real gated Core-worker/latest/cancel/teardown,
> actual convolution PCM and1024 prepare/adopt replay validation: [contract](../../Tests/AudioPlayback/preparation-validation.md).
> Passed352 required executions at `d80ee0e4` in manual Action `47476224837`, zero selected skips/failures/errors.
> Four ZIP/source/recipe/JUnit/SDK/proof identities,60 selected hashes and nine actual six-source/
> explicit-Core/no-reverse/stripping graphs independently verified. IR IO/crossfade/room sends,
> HRTF/physical/RT/full V2-M9 stay open.


> **✅ Live prepared DSP graph crossfade — Linux reference accepted:**
> Explicit1..1048576-frame same-sample linear transitions preserve graph/chain/bypass and new graph
> histories using one32768-byte prefix buffer; current events target only the new graph. At most two
> processor states remain, with busy fades refusing before transfer and Core Ready results retryable.
> Owner cleanup releases retiring state after mixer/sink return, including consumed failed writes;
> immediate/reset/clear/serial policies and retiring payload diagnostics are explicit. Actual analytic
> partition/max/1024 allocation replay, warm delay-to-IR/ramp/tail/failure and real Core retry validation:
> [contract](../../Tests/AudioPlayback/fade-validation.md). Passed358 required executions at `dc639925`
> in manual Action `47478652446`, zero selected skips/failures/errors. Four ZIP/source/recipe/JUnit/SDK/proof
> identities,63 selected hashes and nine actual seven-source/explicit-Core/no-reverse/stripping graphs
> independently verified.
> IR IO/room sends/HRTF/physical/RT/full V2-M9 remain open.


> **✅ WAV IR assets through Core VFS jobs — Linux reference accepted:**
> Shared Runtime WAV metadata/PCM decoding preserves normalized GameplayAudio residency admission;
> optional AudioPlayback loads bounded exact-rate mono/stereo IR via one Core read/decode/FFT job.
> Encoded1MiB default/4MiB hard cap,65536frames, finite±16 coefficients and conservative shared
> input/prepared reservations reuse latest/cancel/stale/history and explicit owner apply/fade.
> Owning results survive unmount; failures preserve current DSP/output/cursors. No codec SDK/new
> module. [Contract and native cases](../../Tests/AudioPlayback/impulse-validation.md) passed364 required
> executions at `52207bdd` in manual Action `47481636611`, zero selected skips/failures/errors. Four
> ZIP/source/recipe/JUnit/SDK/proof identities,71 selected hashes (19 IR inputs), nine actual eight-source/
> explicit-Core/no-reverse/stripping graphs and shared Runtime WAV source presence were independently verified.
> Progressive long-IR streaming, room sends/HRTF, physical/RT/performance/full V2-M9 stay open.


> **✅ Four auxiliary room-send returns — Linux reference accepted:**
> Existing Runtime voices hold copied dry/four-send gains after shared bus/room/spatial gain; four
> fixed131072byte send buffers feed owning prepared returns before master DSP/final clip. Slots0..3
> use normalized graph outputs and explicit return0..16, advancing muted/zero-input tails. Aggregate
>16MiB delay/64MiB IR/8912896byte scratch admission and strong owner/rate/pointer handoff reuse Core
> Ready results via ApplyLatestAuxiliary. Reload keeps sends with voices and hooks with output;
> failed consumed blocks never replay. [Contract/native cases](../../Tests/AudioPlayback/auxiliary-validation.md)
> passed370 required executions at `871185aa` in manual Action `47483695762`, zero selected
> skips/failures/errors. Four ZIP/source/recipe/JUnit/SDK/proof identities,74 selected hashes (16 auxiliary
> inputs) and nine actual nine-source/explicit-Core/no-reverse/stripping graphs independently verified.
> No new SDK/module/reverse edge. HRTF/progressive streaming/scene wiring,
> physical acoustic quality/performance/RT/full V2-M9 stay open.


> **✅ Native submission completion timelines — cloud reference accepted:**
> Explicit default-OFF strict admission selects real Vulkan core1.2/KHR timeline semaphore,
> existing D3D12 queue fence or Metal shared event, feeding the same owned submission/RenderGraph
> completion values. Ordered64-slot ownership, no implicit SubmitOwned CPU completion wait,
> completed allocation reuse and graph-before-image retirement remain; counters expose native source/
> signal/query/wait requests without claiming overlap. [Native/model/graph cases](../../Tests/Renderer/native-timeline-validation.md)
> passed520 required executions (372regular+148focused) at `a827acae` in manual Action `47488982421`,
> zero selected skips/failures/errors. Ten ZIP/source/recipes/JUnit/SDK/shader/proof identities and106
> canonical selected hashes, including17 shared timeline inputs, independently verified. Four Vulkan/lavapipe and DX12/WARP profiles executed actual native output; macOS C++/offline Metal remains distinct from device acceptance. No new SDK/module/
> reverse dependency or broad feature gate. Separate queues/families/GPU waits/aliasing,
> full parallel/V2-M3/V2-GFX and physical/Metal-device/performance gates stay open.


> **✅ GPU ordered RenderGraph DAG — cloud reference accepted:**
> Explicit deferred-only `GpuOrdered` mode uses admitted Graphics/Compute lists on one native queue.
> Up to64 passes record/submit dependencies without intermediate CPU completion waits; default
> CpuWait callbacks and synchronous Execute remain unchanged. Capacity pressure refuses; error or
> cancellation drains accepted work before resource release. Final execution owner collects commands
> before transient textures. Model, actual native color pixels and compute-to-indirect CPU oracle are
> accepted at `353a296d` in manual Action `47491653160`:374 regular plus162 focused,536required,
> zero selected skips/failures/errors. Four actual Vulkan/lavapipe and DX12/WARP profiles and two macOS
> compilation/offline profiles passed. Ten ZIP/source/recipes/JUnit/SDK/shader/proof identities and106
> selected canonical source hashes, including17 shared inputs, independently verified;
> [validation](../../Tests/Renderer/gpu-ordered-graph-validation.md) preserves the source-bound receipt.
> Separate queues/families/GPU waits/aliasing, full parallel/performance and physical gates stay open.


> **✅ Completion-aware transient texture pool — cloud reference accepted:**
> Optional deferred-only owner-thread pool retains exact RGBA8/BGRA8 allocations under64-texture/
> logical-byte quotas. A first Graphics RenderTarget write replaces contents; reused native state
> patches execution-local first barriers. GPU completion plus owner command collection returns leases;
> facade teardown, capacity refusal, failure discard/failed-drain quarantine and explicit idle-only
> Trim preserve lifetime. Default allocations remain unchanged. Model and actual native repeated-frame
> pixel/cache/state accepted at `7ad04fb7` in manual Action `47494490358`:376 regular plus172 focused,548required,
> zero selected skips/failures/errors. Four actual Vulkan/lavapipe and DX12/WARP profiles and two macOS
> compilation/offline profiles passed. Ten ZIP/source/recipes/JUnit/SDK/shader/proof identities and106
> selected canonical source hashes, including17 shared inputs, independently verified;
> [validation](../../Tests/Renderer/texture-pool-validation.md) preserves the source-bound receipt.
> No heap aliasing, separate queue/family/GPU wait, full parallel/performance or physical acceptance.


> **✅ In-graph transient texture lifetime reuse — cloud reference accepted:**
> Explicit deferred pooled reuse projects exact compatible logical intervals onto physical objects;
> overlapping/late-read/imported lifetimes do not merge, unused IDs allocate nothing. First-use/ID
> ordering is deterministic; execution-local barriers track each physical object's state/queue.
> Physical recording conflicts split cohorts, independent objects retain worker admission, and each
> physical lease returns/discards/quarantines only once. Defaults/compiled plans stay unchanged.
> Model/native cases accepted at `0cece817` in manual Action `47497297227`:378 regular plus182 focused,560required,
> zero selected skips/failures/errors. Four actual Vulkan/lavapipe and DX12/WARP profiles and two macOS
> compilation/offline profiles passed. Ten ZIP/source/recipes/JUnit/SDK/shader/proof identities and106
> selected canonical source hashes, including17 shared inputs, independently verified;
> [validation](../../Tests/Renderer/transient-lifetime-validation.md) preserves the source-bound receipt.
> This reuses the same texture object, not distinct-resource heap aliasing; fullGFX/queue/physical gates stay open.


> **GPU memory management** — [Managed RHI devices](../../Engine/RHI/README.md#gpu-memory-budgets-and-compaction) support automatic budget sampling, separate buffer and texture pages, pressure recovery and nonblocking relocation on Vulkan, D3D12 and Metal. RenderGraph and GPU skinning can release ownership during a copy. Vulkan enforces per-heap limits. D3D12 supports relocation of initialized color targets. The editor RHI upload ring can retry after budget refusal. Texture aliases move together. Automatic maintenance can also consolidate partly occupied pages on the same heap and memory class. Residency still polls existing moves on eviction frames. Older Metal devices can use aligned buffer pages. The budget includes staging, readback and D3D12 feature resources. Configurable reserves cover private driver and pipeline storage. Automatic RHI devices and surfaces share adapter reservations. ProjectPlayer and TwoDPlayer enable automatic recovery with one reduced-cost draw retry. Player pressure controls static mesh LOD, streamed Atlas mip and cache retention. TwoDPlayer and packaged ProjectPlayer games replan eligible Sprite Atlas uploads at reduced detail before retrying. Packaged games preserve complete scene packets during fallback. Empty RHI pages use backend residency controls where supported. Adapter feedback adjusts headroom and future pipeline estimates. Deferred pools maintain idle textures automatically. Player reports include memory history and growth suspects. The windowed Showcase streams PBR mip levels. Player presentation supports bounded device replacement. Core tracks live allocations by site and provides aligned frame storage and thread-local scratch pools. A manual multi-window soak target checks device recreation, streaming pixels, compaction and idle allocation balances. Shared admission retains recent measurements across transient sample loss and groups Metal devices by registry ID. Independent RHI sessions rebuild declared resources and retry replayable rendering once. Showcase uses this for offscreen validation. Native Players defer repeated budget refusals, reconcile uncertain Atlas uploads and report deferred packets separately from delivered frames. Players also recover device loss during texture retirement and preserve cumulative draw and recovery counts. Player and Showcase surfaces retry budget refusals during startup and replacement with bounded backoff and optional window resizing. The manual creation pressure check awaits native acceptance. Session residency now reloads CPU-backed resources by priority and completion. Players use three quality levels and native texture retirement tracks frame completion. Profiling tracks persistent IDs and measured adapter fluctuations adjust headroom. Independent RHI residency supports eight outstanding uploads per device, separately streamed levels or hardware-filtered mip chains, native BC1/BC3 with CPU fallback, RGBA16F and graphics producer replay. Player pressure recovery polls outstanding frames and retries active transfers on later ticks. Deferred RHI uploads use Copy when enabled. Player Sprite batches admit DDS/KTX2 BC Atlas companions. Both residency paths can replace mip tails. Players read Atlas companions on a worker. Presentation orders separate copy queues before sampling with a graphics fallback. RHI filtered mip suffixes support D3D12 tiled resources, Vulkan sparse binding and Metal sparse heaps with dense fallback. Player surfaces also use [sparse Sprite atlases](../../Engine/Presentation/README.md#sparse-sprite-atlases) with incremental tile updates and dense fallback. Only static checks have run. Native loss, texture restoration and sparse residency acceptance remain pending.

> **Independent queues and transient heaps — native acceptance pending**
> D3D12, Metal and Vulkan have opt-in independent Graphics/Compute queues, buffer Copy,
> bounded allocation reuse and distinct transient images sharing nonoverlapping heap slots.
> Sparse batches can use Copy. Vulkan supports a separate sparse binding family and validates each transfer.
> Player measures cross-frame Copy and Graphics coverage separately from same-frame dependencies.
> Vulkan can select multiple families with concurrent buffer sharing. A shared device clock
> supports mixed timestamp widths. Ambiguous rollovers reset the overlap window. Static checks only.
> Native correctness, overlap traces and performance remain open. See the
> [RHI contract](../../Engine/RHI/README.md#independent-queues-and-gpu-memory-reuse).

> **✅ Ordered native queue handoffs — cloud reference accepted:**
> Strict default-OFF mode requires native timeline. D3D12 Direct/Compute queues use actual GPU fence
> waits with typed compute lists; Vulkan requests two graphics/compute queues of the same family or
> explicitly refuses; Metal uses two queues and pre-reserved wait gates committed before recorded work.
> Global completion stays an ordered prefix, including private operations/compute-last idle, owned
> retirement and graph dependencies without intermediate CPU waits. Compute admits buffer work only;
> defaults remain one queue. [Validation](../../Tests/Renderer/native-queue-validation.md) passed 576 required at `44e8b597`
> in manual Action `47501306686` (380 regular + 196 focused), zero selected skips/failures/errors. Both actual
> D3D12/WARP link modes executed native queues; 2 Vulkan profiles explicitly refused unsupported
> queues (availability only); two macOS compile/offline profiles passed. Ten ZIP/source/recipes/JUnit/SDK/
> shader/proof identities and 106 canonical hashes (17 shared inputs) independently verified.
> No separate-family ownership, copy queue, unordered GPU overlap, heap aliasing/fullGFX/physical/performance acceptance.


> **✅ GPU animation native Compute routing — cloud reference accepted:**
> Skinning, pose sampling and sampled/nlerp/additive hierarchy deformation now use actual Compute
> lists only when the borrowed device explicitly enables strict native queue handoffs; default
> Graphics routing, existing buffer dependencies, owning result retirement and transactional player
> clocks remain. Production Dispatch adds no CPU wait/readback; later Graphics consumers retain the
> same ordered completion stream. [Validation](../../Tests/GpuSkinning/native-compute-queue-validation.md)
> passed 592 required executions at `13b1fe78` in manual Action `47503122898` (380 regular + 212 focused),
> zero selected skips/failures/errors. Both D3D12/WARP link modes executed four native Compute CPU-oracle/guard suites;
> 2 Vulkan profiles explicitly refused unavailable queues (availability only); two macOS compile/offline profiles passed.
> Ten artifact identities and 111 canonical source hashes (19 animation inputs) independently verified. No SDK/module/ABI change or unordered
> overlap, distinct-family/copy/texture Compute, physical/Metal GPU/performance/full M8/GFX closure.


> **✅ Compressed root translation and authored character binding — cloud reference accepted:**
> Explicit BuildFromPoseStorage extracts joint-zero quantized endpoint keys into the existing owned
> translation track, including stationary one-frame clips. Authored clip source selection defaults
> to SeparateTrack; explicit compressed extraction rejects ambiguous/unknown authority and stages
> derived immutable tracks at Bind. Tick retains one actual motor/controller, yaw, in-place visuals,
> incoming events, inertial history, streaming holds and same-tick rollback; state machines/clones
> reuse the catalog. [Validation](../../Tests/Animation/compressed-root-validation.md) passed 596 required executions at `3f511c21` in manual Action `47505459492`
> (384 regular + 212 focused), zero selected skips/failures/errors. Both Linux clients executed
> actual quantized-byte/2048-interval/max-sample/warp and 2048 character/physics proofs; headless retained
> Animation stripping and all four regular profiles passed eight configured graphs. GPU regressions and
> macOS compilation/offline Metal passed separately. Ten artifact identities and 121 canonical source hashes
> (20 extraction inputs) independently verified. No new SDK/module/dependency/stable ABI/format; root rotation, reverse/GPU,
> production cook/warping, physical/performance and full V2-M8 remain open.


> **✅ CPU Motion Matching feature baking — cloud reference accepted:**
> The existing optional module now owns a bounded baker from compressed in-place hierarchical
> poses, backward joint-relative velocities and clamped/unwrapped root horizons into the existing
> canonical weighted PoseDatabase. Owned layout/schema/table publication is transactional; query
> packing removes each root origin, float32 times obey playback bounds, and source/work quotas
> retain prior views on refusal. [Validation](../../Tests/MotionMatching/feature-bake-validation.md)
> passed 614 required executions at `de4a23dd` in manual Action `47509464366`
> (390 regular + 224 focused), zero selected skips/failures/errors. Byte/analytic/capacity CPU suites
> passed both regular clients and six Linux/Windows/macOS focused profiles; both Linux clients executed
> generated-table/2048-character/physics proofs. All four regular profiles passed ten two-source matching
> and 12 character configured graphs; GPU regressions/offline Metal remain separate. Ten artifact
> identities and 139 canonical source hashes (28 feature inputs) independently verified. No new SDK/module/stable ABI/cooked format; production cooking,
> rotation/quality/training/GPU, physical/performance and full MotionMatching/V2-M8 remain open.


> **✅ Portable Motion Matching feature packets — cloud reference accepted:**
> NXMF1 adds bounded versioned little-endian bytes, whole-packet CRC, canonical table fingerprint,
> copied rig/source identities, transactional Load and source-matched BindBaked on playback/character.
> [Validation](../../Tests/MotionMatching/feature-packet-validation.md) passed 640 required executions
> at `58960fe6` in manual Action `47512838567` (398 regular + 242 focused), zero selected skips/failures/errors.
> Eight CPU profiles passed independent separate-process file/byte/hash oracles and 65536 records; both Linux
> clients passed loaded-table 2048-character/physics replay. Four regular profiles passed stripping and
> ten two-source matching/12 character graphs; GPU regressions/offline Metal stayed separate. Ten artifact
> identities/141 canonical source hashes (30 packet inputs) independently verified. Existing NPS1,
> module boundaries and stable C ABI remain unchanged; production cook/authentication, GPU, quality,
> physical/performance and full Motion Matching/V2-M8 stay open.


> **✅ Live Motion Matching query observations — cloud reference accepted:**
> Source-matched owned rig/layout/schema and actual local-TRS/global hierarchy observations now
> pack measured root-relative joint velocities with caller desired horizons. Zero-time/reset and
> nonrewinding capture ticks are explicit; owning query frames and independent Clone support staged
> rollback with the existing character/motor. [Validation](../../Tests/MotionMatching/feature-observer-validation.md)
> passed 658 required executions at `7fcea7cb` in manual Action `47515663604` (404 regular + 254 focused),
> zero selected skips/failures/errors. Eight CPU profiles passed independent hierarchy/1024-cadence/512-rig
> limits/history/clone proofs; both Linux clients passed loaded-table 2048 actual character feedback/physics
> replay, independent query packing and staged query/motor same-tick retry. Ten artifact identities and
> 142 canonical source hashes (31 observer inputs) independently verified; four regular stripping/ten
> two-source matching/12 character graphs retained. GPU regressions/offline Metal remained separate. Existing module/formats/stable ABI stay unchanged; orientation/quality,
> production/GPU/physical/performance and full Motion Matching/V2-M8 remain open.


> **✅ Owned observed Motion Matching character — Linux cloud reference accepted:**
> The existing optional integration now owns visible-pose observation, query, playback/history,
> events and actual root-motion motor publication in one transaction. Explicit seed/reset, bounded
> compatible observation/playback intervals and independent raw/owned Clone retain tick fences and
> source teardown lifetime. [Validation](../../Tests/MotionMatching/observed-character-validation.md)
> passed 662 required executions at `9f0fcaa9` in manual Action `47518692637` (408 regular + 254 focused),
> zero selected skips/failures/errors. Both Linux clients passed actual loaded-table 2048-frame scalar-query/
> owned-character/physics replays, lifecycle/seed/tick/clone/reset/512-joint limits and automatic query/motor/
> event-quota rollback with same-tick recovery. Four regular stripping/twelve one-source integration graphs
> remain. Ten artifact identities and 143 canonical source hashes (32 owner inputs) independently verified. Focused CPU/GPU/offline Metal regressions have separate
> scope and do not execute this Runtime owner. Formats/module/stable ABI remain unchanged; quality,
> navigation/action/production orchestration, GPU/physical/performance and full V2-M8 remain open.


> **✅ Runtime NavMesh tile revisions — Linux cloud reference accepted:**
> Fixed cell/tile-ID mappings now admit whole-batch strictly newer keys, mask old resident geometry
> immediately and retain original pending keys for bounded cancellation/retirement/latest loading.
> Existing two-operation/eight-work/32-resident budgets, failure epochs, source ownership and tick
> fences remain. [Validation](../../Tests/Runtime/navmesh-revisions-validation.md) passed 666 required
> executions at `f72e2221` in manual Action `47523416720` (412 regular + 254 focused), zero selected
> skips/failures/errors. Both Linux clients passed actual file/Core/Runtime/follower/query-epoch,
> running/completed stale work, latest coalescing/failure recovery and 256-catalog/eight-work/32-resident
> replacement limits. Four regular profiles retained eight configured navigation/stripping graphs.
> Ten artifact identities and 167 canonical source hashes (31 revision inputs) independently verified.
> Focused Windows/macOS regressions do not execute this Runtime owner. NXNM/module/stable
> ABI stays unchanged; global multi-tile/collision rollout, production/physical and full V2-M7 remain open.


> **✅ Owned character authority — Linux cloud reference accepted:**
> Existing one-source optional NetworkIntegration now owns same-epoch contiguous command admission,
> host tick/revision fences, staged actual motor state/ack and explicit initial/idle/heartbeat
> corrections. Invalid/duplicate/gapped/old commands and numeric failures consume no state or tick;
> successful streaming holds acknowledge without catch-up. Snapshot/results are owning; host
> scheduling/authentication/world version assertions remain explicit. [Validation](../../Tests/Runtime/character-authority-validation.md)
> passed672 required executions at `e2cc8667` in manual Action `47525400456` (418 regular+254focused),
> zero selected skips/failures/errors. Both Linux clients passed2048-frame delayed prediction/raw motor replay,
> transactional failure/same-tick recovery/identity limits and actual UDP/DTLS application replay/gap packets.
> All four regular profiles retained eight configured optional/stripping graphs. Ten artifact identities
> and186 canonical source hashes(26 authority inputs) independently verified. Focused Windows/macOS cases
> do not execute this owner. No transport/codec/module/stable ABI change; renderer-free authoritative
> physics hosting, Jolt/historical rollback, non-Linux/physical/production/full V2-M6 remain open.


> **✅ Independent auxiliary return fades — Linux cloud reference accepted:**
> Four prepared room returns independently interpolate same-send normalized old/new output before
> return gain/master DSP; empty slots start from silence and master bypass remains unchanged.
> Peak current+retiring128-node/16MiB-delay/64MiB-IR/8912896-byte-scratch bounds include retirement;
> four fixed prefix buffers add131072bytes. Busy/invalid/quota refusal preserves prepared ownership
> and Core Ready retry. Completed old graphs retire after mixer/sink return, including consumed
> failed writes; reset/clear/immediate and per-slot/master independence are explicit.
> [Validation](../../Tests/AudioPlayback/auxiliary-fade-validation.md) passed678 required executions at `107fb2a5` in manual Action `47528971523`
> (424 regular+254 focused), zero selected skips/failures/errors. Both Linux clients passed actual scalar/
> bit-exact partitions/silence/normalization/allocation/deferred-deletion, full node/scratch/delay/IR
> overlap quotas, warm tails/failed-output phase and actual Core/VFS/WAV queued retries. Four regular
> profiles retained nine actual nine-source/explicit-Core/no-reverse/stripping graphs. Ten artifact
> identities and187 canonical source hashes(28 fade inputs), plus five control hashes, independently verified; focused Windows/macOS
> regressions do not execute this owner. No module/SDK/C/Zig wire change; device/production acoustic
> quality/realtime/scene integration/full V2-M9 remain open.


> **✅ Multiplexed H264/AAC CPU decode — Linux cloud reference accepted:**
> Explicit paired memory-only decode admits exactly one video plus one audio stream in either order,
> preserves relative emitted native PTS using a common earliest origin, and owns a separate PCM start.
> Existing single-track entry points remain strict. Combined logical output<=88MiB is enforced before
> each track allocates; second-track/timing/cancellation failures publish neither track. One Core job/
> ready pair preserves stopped-pool admission, charged cancellation, epoch/reset and teardown rules.
> [Validation](../../Tests/MediaDecoder/muxed-av-validation.md) passed686 required executions at
> `82dd92d0` in [manual Action 47533818002](https://github.com/jimlee1972/Nexora/actions/runs/47533818002) (432 regular+254 focused), zero selected skips/
> failures/errors. Both Linux clients passed opposite-offset/order muxed fixtures, independent
> ffprobe PTS/RGBA/PCM, combined/late failure limits, Core lifecycle and actual HTTP/VideoPlayer/
> mixer sample-clock cases. Four regular profiles passed ten actual three-source/SDK/stripping/
> no-reverse graphs. Ten artifact identities and212 canonical hashes(35 AV inputs), plus five control
> hashes, independently verified. Focused Windows/macOS regressions do not execute this decoder.
> No module/SDK/transport/Runtime reverse edge/stable C ABI change; physical/device clocks/DRM/live/
> arbitrary priming/gapless continuity/production/full V2-M9 remain open.


> **✅ Authored character marker-synchronized entry — Linux cloud reference accepted:**
> Optional bounded copied loop markers and explicit NormalizedPhase/MarkersOrPhase map the prior
> accepted outgoing phase through real SyncGroup only at a switch/restart. Incoming pose/prehistory,
> root and events share that entry; no skipped root/events or continuous speed lock is inferred.
> Typed local/AnyState transitions compile looping prerequisites and use actual accepted entry for
> normalized exit gates. Hold/trigger/layer/history/actor/tick and palette/quota/motor refusal stay
> transactional. [Validation](../../Tests/Runtime/authored-sync-validation.md) passed692 required
> executions at `2956c595` in [manual Action 47537166529](https://github.com/jimlee1972/Nexora/actions/runs/47537166529) (438 regular+254 focused), zero selected
> skips/failures/errors. Both Linux clients passed cyclic/fallback/independent2048-tick references,
> exact64*256*64 limits and actual typed state/motor/layer/wall/rollback/effective-exit cases. All four
> profiles retained eight actual nine-Animation/three-bridge-source stripping/no-reverse graphs.
> Ten artifact identities and218 canonical hashes(28 sync inputs), plus five control hashes,
> independently verified. Focused Windows/macOS regressions have separate scope. No module/SDK/source-count/stable C ABI change; general continuous groups/gait quality/
> authoring/cook/GPU sync/rotation warping/physical/production/full V2-M8 remain open.


> **✅ Bounded reliable application messages — Linux cloud reference accepted:**
> Explicit Core-only Network owner fragments<=64KiB messages into<=934-byte content over one borrowed
> reliable Connection channel, with canonical NXR1 epoch/ID/total/offset framing. TX/RX each share
> eight slots/128KiB, reserving a whole RX assembly and retaining TX charge through final admission.
> Host clock/routing/backpressure retry remains explicit; fixed-prefix expiry, duplicate/gap/epoch
> refusal and owning complete-only publication preserve bounded state. Existing wire2/socket/diagnostic
> contracts stay unchanged. [Validation](../../Tests/Network/message-channel-validation.md) passed
> 718 required executions at `9b333c98` in [manual Action 47542259366](https://github.com/jimlee1972/Nexora/actions/runs/47542259366) (464 regular+254 focused),
> zero selected skips/failures/errors. All four Linux client/headless link profiles passed exact71
> fragment reference/capacity/clock/reconnect/ownership, actual UDP/DTLS loss/backpressure/large
> replication and independent two-process duplex/epoch cases. Ten artifact identities and229 canonical
> hashes(25 message inputs), plus five controls, independently verified with configured OpenSSL
> imported-manifest/file identities and copied header bytes/hash. Focused GPU/offline Metal scope is separate.
> No new module/SDK/Runtime/stable C ABI; production hosting/PKI/NAT/congestion/fairness, console/mobile/
> physical devices and full V2 networking remain open.


> **✅ Bounded replication delta packets — Linux cloud reference accepted:**
> Canonical foreign additions/removals/type/data changes use existing full NDLT fallback; unchanged
> values keep legacy compact bytes. Optional38-byte NDP1 binds exact schema/IDs with <=64KiB/256-field
> preflight before owning publication. [Validation](../../Tests/Network/delta-packet-validation.md)
> passed746 required executions at `3e8df5bc` in [manual Action 47545953427](https://github.com/jimlee1972/Nexora/actions/runs/47545953427)
> (492 regular+254 focused), zero selected skips/failures/errors. All four Linux client/headless
> link profiles passed independent bytes/process/limits/alias ownership, actual UDP/DTLS loss/duplex/
> backpressure, foreign updates/sparse/full, expired baseline/refusal/recovery and epoch2 cases.
> Ten artifact identities and234 canonical hashes(27 delta inputs), plus five controls and configured
> OpenSSL imported-manifest/file/header identities, independently verified. Focused Windows/macOS
> regression scope is separate. No new module/SDK/Network source-count/Runtime/stable C ABI; ACK/
> dormancy/interest/world owner, production/platform/physical/full networking remain open.


> **✅ Remote-confirmed bounded snapshot stream — Linux cloud reference accepted:**
> Explicit Core-only owner selects NDP1 deltas only against received NRA1-confirmed retained TX
> baselines. Bounded RX eviction emits NRR1 and requests a newer full snapshot without publication.
> ACK means decoded/retained before game-state consumption. TX/RX each8 canonical snapshots/128KiB,
> one ready owner, staged allocation/admission, explicit abandonment/late-control/monotonic-ID and
> channel-first epoch reset preserve bounded ownership. [Validation](../../Tests/Network/snapshot-stream-validation.md)
> passed774 required executions at `ffd95447` in [manual Action 47549747184](https://github.com/jimlee1972/Nexora/actions/runs/47549747184)
> (520 regular+254 focused), zero selected skips/failures/errors. All four Linux client/headless
> link profiles passed actual ACK/delta/foreign/eviction/request/recovery/duplex/epoch references,
> exact caps and TX/RX allocation-failure sweeps, independent Python/native process bytes and actual
> UDP/DTLS loss/backpressure/two-process/late-ACK cases. Eight actual configured graphs prove14
> Network sources/stripping/no reverse edges. Ten artifacts and242 canonical hashes(36 stream inputs),
> plus five controls and configured OpenSSL manifest/file/header identities, independently verified.
> Focused Windows/macOS scopes are separate. No new module/SDK/stable C ABI; entity/world/interest/
> dormancy owner, game-state commit ACK, production/platform/physical/full networking remain open.


> **✅ Optional native Data pacing — Linux cloud reference accepted:**
> Default-disabled byte-rate/burst pacing charges accepted NXD Data envelope+body and retransmits,
> with exact fractional/saturating clock refill and first-eligible FIFO. Waiting/blocked writes
> preserve attempts/timestamps; low-level controls/DTLS/IP overhead remain separate.
> [Validation](../../Tests/Network/datagram-pacing-validation.md) passed802 required executions at
> `0c80e7b7` in [manual Action 47553533669](https://github.com/jimlee1972/Nexora/actions/runs/47553533669) (548 regular+254 focused),
> zero selected skips/failures/errors. All four Linux link profiles passed independent socket/
> golden/schedules/FIFO/fractional/retry/blocked/control/limits/clock/MAX/work references and Python
> big-integer process oracle. Actual paced UDP/DTLS/two-process large snapshot streams retained
> ACKed baselines/NRR/full recovery/foreign/abandon/late ACK/epochs/loss/backpressure; every accepted
> plaintext Data interval obeyed128KiB/s+2048-byte burst. Eight14-source graphs, ten artifacts and
> 248 canonical hashes(42 pacing inputs), plus five controls and configured OpenSSL manifest/file/
> header identities, independently verified. Focused Windows/macOS scopes are separate. No new
> module/SDK/source-count/Runtime/stable C ABI; total-egress/adaptive congestion/production/platform/
> physical/full networking remain open.


> **✅ Optional adaptive reliable datagram control — Linux cloud reference accepted:**
> Explicit new factory/interface adds bounded ACK-driven windows, fixed-point RTT/Karn estimation,
> captured oldest timers, accepted-retry backoff and recovery drain. Existing factory/options
> layout/base vtable/wires/module/SDK remain unchanged; static Data pacing composes independently.
> [Validation](../../Tests/Network/datagram-congestion-validation.md) passed830 required executions
> at `e46e32bd` in [manual Action 47558222342](https://github.com/jimlee1972/Nexora/actions/runs/47558222342) (576 regular+254 focused),
> zero selected skips/failures/errors. All four Linux link profiles passed exact socket state/wire/
> rational/big-integer process references, boundaries/clock/MAX/selective ACK and real paced UDP/
> DTLS/two-peer snapshot NRR/full recovery/foreign/abandon/late ACK/epoch/loss/Karn/RTT/window cases,
> with every-contiguous-interval Data witnesses. Eight14-source graphs, ten artifacts and254
> canonical hashes(48 adaptive inputs), plus five controls and selected OpenSSL manifest/file/header
> identities, independently verified. Focused Windows/macOS scopes are separate. Fast retransmit/
> ECN/unreliable fairness/total-egress/production/platform/physical/full networking remain open.


> **✅ Owned spatial/subscription interest snapshots — Linux cloud reference accepted:**
> Explicit copied immutable provider supplies bounded integer distance, mandatory enabled zone/team
> gates and subscription/ownership union, canonical generational IDs and64 inspected candidates per
> query. Same-owner complete manager scans prevent partial publication/source mixing; unknown viewer
> is empty, never global. [Validation](../../Tests/Network/interest-snapshot-validation.md) passed846 required
> executions at `0e392f3a` in [manual Action 47560582090](https://github.com/jimlee1972/Nexora/actions/runs/47560582090) (592 regular+254 focused),
> zero selected skips/failures/errors. All four Linux link profiles passed actual factory/bounds/
> unsigned geometry/cursor/MAX references, independent bigint process pages and two Connection/
> message/snapshot scoped peer aggregates with actual manager/Dormancy/re-entry/dirty/generation/
> retained remote ACK/epoch composition. Aggregate remains a host-authored test payload, not a new
> production world codec. Eight14-source graphs, ten artifacts and262 canonical hashes(56 interest
> inputs), plus five controls and selected OpenSSL identities, independently verified. Focused
> Windows/macOS scopes separate. Interfaces/layouts/module/source counts/SDK/wires unchanged; live
> world routing/portal/custom/accelerated index/production/platform/physical/full replication open.


> **✅ Complete generational entity views — Linux cloud reference accepted:**
> Explicit scoped field builder and schema-bound NEV1 complete view add owning atomic receiver
> state/change lists, bounded generation high-water history, stale-frame/entity refusal and negotiated
> epoch reset; same-generation interest re-entry remains allowed. [Validation](../../Tests/Network/entity-view-validation.md)
> passed874 required executions at `cb277054` in [manual Action 47564181510](https://github.com/jimlee1972/Nexora/actions/runs/47564181510)
> (620 regular+254 focused), zero selected skips/failures/errors. All four Linux link profiles passed
> actual canonical field/foreign/schema/identity/alias/bounds/provider/history/epoch/MAX references,
> allocation-failure rollback, independent exact FNV/NEV1/PRSN process bytes and real UDP/DTLS/two-
> process complete selected-field transitions, generation replacement/re-entry/stale refusal with
> corrected same frame ID, fresh epoch2, loss/retry/backpressure/old channel epoch/1200-byte wire cap.
> Eight14-source graphs, ten artifacts and268 canonical hashes(62 view inputs), plus five controls
> and selected OpenSSL identities, independently verified. Focused Windows/macOS scopes separate.
> Existing codecs/wires/interfaces/module/source counts/SDK/Runtime/C ABI unchanged; new NEV1 is
> explicit. ECS mutation/per-entity deltas/field policies/interpolation/application commit/production/
> platform/physical/full replication remain open.


> **✅ Owned replicated transform Runtime World — Linux client reference accepted:**
> Existing optional NetworkIntegration adds a typed80-byte TRS schema and owned active Play World,
> stages real root lifecycle/SetTransforms/local-ID bindings before NEV1 receiver admission and
> publishes through proven nonthrowing moves. [Validation](../../Tests/Runtime/replicated-world-validation.md)
> passed888 required executions at `37739bec` in [manual Action 47567597476](https://github.com/jimlee1972/Nexora/actions/runs/47567597476)
> (634 regular+254 focused), zero selected skips/failures/errors. Both client link profiles passed
> actual World poses/matrices, normalized mirrored/nonuniform TRS, independent local handles,
> generation/re-entry/stale/typed retry/opaque/epoch/watermark/alias/owning data, strict bounds and
> complete Apply/Reset allocation rollback; independent IEEE754/FNV process bytes and actual UDP/
> DTLS/two-process World publication retained loss/retry/backpressure/old epoch/MTU assertions.
> All four regular profiles proved eight configured2-bridge-source/14-Network-source/stripping/no-
> reverse graphs. Ten artifacts and278 canonical hashes(76 owner inputs), plus five controls and
> selected OpenSSL identities, independently verified. Headless/focused Windows/macOS scopes separate.
> Network/Runtime dependency directions preserved; separate GameWorld/resources/physics/audio/
> hierarchy/interpolation/renderer-free hosting/production/platform/physical/full replication remain open.


> **✅ Replicated pose presentation interpolation — Linux client reference accepted:**
> Explicit fixed2..32-frame captures copy actual World poses and exact network/local lifetimes;
> complete allocations precede nonthrowing eviction/publication. Latest-membership owning sampling
> clamps history, lerps position/scale and uses normalized shortest-arc quaternion SLERP; lifecycle/
> mirror discontinuities snap latest. Changed source/epoch/time fences refuse without authority writes.
> [Validation](../../Tests/Runtime/replicated-interpolation-validation.md) passed902 required executions
> at `95a452bb` in [manual Action 47571040079](https://github.com/jimlee1972/Nexora/actions/runs/47571040079) (648 regular+254 focused), zero selected skips/failures/errors.
> Both client link profiles passed actual World/analytic/lifecycle/epoch/time/MAX/owning/allocation
> rollback cases, independent Python math process and actual UDP/DTLS/two-process capture/midpoint
> references, retaining generation/typed retry/opaque/loss/backpressure/old epoch/MTU assertions.
> All four regular profiles proved eight configured2-bridge-source/14-Network-source/stripping/no-
> reverse graphs. Ten ZIP identities and284 canonical hashes(82 interpolation inputs), plus five
> controls and selected OpenSSL identities, independently checked. Headless/focused Windows/macOS
> scopes separate. Bridge source count/dependencies/SDK/wires unchanged; render submission, clock
> estimation, extrapolation/prediction, historical rollback, production/platform/physical/full replication remain open.


> **✅ Authoritative transform view capture — Linux client reference accepted:**
> Active Play World/ServerEntityMap/explicit local candidates feed actual hierarchy world TRS into
> complete bounded Interest/NEV1 selection. Stage snapshots/codecs/views before nonthrowing owning
> output replacement; refusal/allocation exceptions preserve source/map/output. Host owns identity/
> time/interest metadata; parenting flattens using exact affine origins and documented lossy-shear TRS.
> [Validation](../../Tests/Runtime/replicated-capture-validation.md) passed916 required executions at
> `5549a8b7` in [manual Action 47573948211](https://github.com/jimlee1972/Nexora/actions/runs/47573948211) (662 regular+254 focused), zero selected skips/failures/errors.
> Both client link profiles passed actual hierarchy/map/scoped/canonical/owning/generation/re-entry/
> empty/remote World/presentation references, source/mapping/scene/candidate/selected/typed/byte/
> provider/MAX bounds and complete allocation rollback; independent Python affine/rotation/mirror
> IEEE754 process and real UDP/DTLS/two-process capture to remote World/midpoint retained opaque/
> generation/stale/typed retry/loss/backpressure/epoch/MTU assertions. All four regular profiles proved
> eight configured2-bridge-source/14-Network-source/stripping/no-reverse graphs. Ten ZIP identities
> and290 canonical hashes(88 capture inputs), plus five controls and selected OpenSSL identities,
> independently checked. Headless/focused Windows/macOS scopes separate; bridge/SDK/wires/dependencies
> unchanged. Generic components/hierarchy/resources/physics authority, inferred interest coordinates,
> scheduling, renderer-free hosting/production/platform/physical/full replication remain open.


> **✅ Complete entity views over acknowledged snapshot deltas — four Linux profiles accepted:**
> Stateless EVS1 canonical record slots keep inner PRSN IDs0 and restore outer frame IDs, with exact
> inner-schema/Epoch metadata; existing remote-ACK NDP1 stream omits unchanged records while full
> recovery/application admission remain explicit. Membership can repack slots; no per-field-in-record
> or persistent-slot policy is inferred. [Validation](../../Tests/Network/entity-view-snapshot-validation.md)
> passed944 required executions at `9a56f2a2` in [manual Action 47577209419](https://github.com/jimlee1972/Nexora/actions/runs/47577209419) (690 regular+254 focused), zero selected skips/failures/errors.
> All four Linux profiles passed actual ACKed channel/stream/generational receiver, canonical/ID0/
> frame/owning/opaque and unchanged30KiB record exclusion;64 entities/65 outer fields/separate inner
> quotas/exact and one-byte-short full NDP1/NDLT/PRSN budgets/structural allocation-free preflight/
> MAX/full codec allocation rollback, independent Python FNV/PRSN/EVS1 bytes and real UDP/DTLS/two-
> process baseline expiry/full-request/recovery/abandon/late ACK/epoch/backpressure/loss/MTU with
> replacement/empty/re-entry/opaque views and application stale-generation rejection after baseline
> decode/ACK. Eight configured14-source/stripping/no-reverse graphs passed per profile. Ten ZIPs and
> 296 canonical hashes(94 adapter inputs), plus five controls and selected OpenSSL identities,
> independently checked. Focused Windows/macOS scopes separate; existing wires/dependencies/SDK
> requirements unchanged. Physical/production/full replication, reflected policies/dormancy/events/
> multi-client scheduling and renderer-free Runtime hosting remain open.


> **✅ Owned entity-view stream application lifecycle — four Linux profiles accepted:**
> Explicit Network owner composes EVS1/ACKed stream/generational receiver over one borrowed exclusive
> channel. Consume/ACK and PumpViews application admission remain separate; complete allocating work
> stages before receiver/event publication, with raw observation retry and bounded owning epoch/view/
> changes/error events. [Validation](../../Tests/Network/entity-view-stream-validation.md) passed972
> required executions at `1cbce9e3` in [manual Action 47580442924](https://github.com/jimlee1972/Nexora/actions/runs/47580442924) (718 regular+254 focused), zero selected skips/failures/errors.
> All four Linux profiles passed actual ACK/application separation, event/backend/same-message
> backpressure, generation/empty/re-entry/opaque/reset/lifetime references, codec/admission rejection,
> effective106/schema/field/count/source/MAX and complete Submit/Pump allocation rollback/raw retry;
> independent Python event/history state process and real UDP/DTLS/two-peer owner events retained
> unchanged30KiB sparse exclusion/ACKed baseline expiry/full request/recovery/abandon/late ACK/app
> generation rejection/epoch/stale fragments/backpressure/loss/MTU. Eight configured14-source/Core-
> only/stripping/no-reverse graphs passed per profile. Ten ZIPs and302 canonical hashes(100 owner
> inputs), five controls and selected OpenSSL identities independently checked. Focused Windows/
> macOS scopes separate; existing wires/dependencies/SDK requirements unchanged. World commit,
> physical/production/full replication/reflected policies/multi-client scheduling/renderer-free
> Runtime hosting remain open.

> **✅ Explicit OwnerOnly / ACK-baseline InitialOnly field policy — four Linux profiles accepted:**
> Stateless complete known-field policy and ownership metadata builder filters optional OwnerOnly to
> exact viewer, freezes InitialOnly value/absence across confirmed membership/generation, reseeds new
> private grants and removes lost access. Exact actual ACK/viewer/schema-policy/epoch baseline refuses
> unconfirmed candidates. Host authenticates/retains bounded candidates; metadata is not wire and
> fingerprint is not authentication. Complete source/baseline/combined-output bounds and full alias/
> allocation rollback passed. [Validation](../../Tests/Network/entity-view-policy-validation.md) passed1000
> required executions at `cd538520` in [manual Action 47584434458](https://github.com/jimlee1972/Nexora/actions/runs/47584434458) (746 regular+254 focused), zero selected skips/failures/errors.
> Four Linux profiles passed independent Python field/absence/role/fingerprint and actual UDP/DTLS/
> two-process ACK-selected cached views with unchanged30KiB sparse exclusion/baseline expiry/full
> recovery/abandon/lateACK/app rejection/epoch/stale fragments/backpressure/loss/MTU. Eight14-source/
> stripping/no-reverse graphs passed per profile. Ten ZIPs and308 canonical hashes(106 policy inputs),
> five controls and OpenSSL identities independently checked. Focused Windows/macOS scopes separate;
> existing wires/dependencies unchanged. Reflection/codegen, reliable events, multi-client scheduling,
> World commit, physical/production/full replication and renderer-free Runtime hosting remain open.

> **✅ Explicit integer quantized replication field execution — four Linux profiles accepted:**
> Opt-in known Signed/Unsigned scalar codec executes int64-bounded1..63-bit metadata with strict
> range/LE/padding/constant canonicality and nearest ties toward greater values. Portable exact
> integer scaling supports full signed intervals; encoder strong allocation rollback and noalloc
> decode preserve output. [Validation](../../Tests/Network/quantized-fields-validation.md) passed1028 required executions
> at `49b516c1` in [manual Action 47586846212](https://github.com/jimlee1972/Nexora/actions/runs/47586846212) (774 regular+254 focused), zero selected skips/failures/errors.
> Four Linux profiles passed golden/endpoints/ties/full-int64/all63width/8193-input monotonic and
> malformed/allocation references,8192-row independent Python bigint process byte/reconstruction/
> error oracle and actual policy/ACKed owned stream/UDP/DTLS/two-peer code/reconstruction references.
> Unchanged30KiB sparse exclusion/baseline expiry/full recovery/abandon/lateACK/app rejection/epoch/
> stale fragments/backpressure/loss/MTU retained. Eight14-source/stripping/no-reverse graphs per
> profile; ten ZIPs,314 canonical hashes(112 codec inputs), five controls and OpenSSL identities
> independently checked. Focused Windows/macOS scopes separate; existing wires/hash/opaque relay/
> dependencies unchanged. Float/vector/codegen/World adapters/multi-client scheduling and physical/
> production/full replication remain open.

> **✅ Owned per-peer field-policy/ACK view stream — four Linux profiles accepted:**
> Production owner binds fixed viewer/copied schema/policies to internally selected actual ACK
> candidate cache and owned view stream. Complete filtering/charge staging precedes backend Submit;
> Accepted publishes reserved nonthrowing metadata moves.2..8 slots/separate logical bytes, actual
> ACK pruning/Abandon/lateACK/full recovery/strict Reset keep caches/fences aligned, with application
> events/World commit separate. [Validation](../../Tests/Network/peer-view-stream-validation.md) passed1056 required
> executions at `df458c07` in [manual Action 47590233754](https://github.com/jimlee1972/Nexora/actions/runs/47590233754) (802 regular+254 focused), zero selected skips/failures/errors.
> Four Linux profiles passed actual cache/ACK/batch/slot/byte/charge/release/abandon/lateACK/reset/
> event lifetime/application backpressure/copy/constructor/default-deny/epoch/MAX and full Submit
> allocation/backend-channel rollback. Independent Python cache/charge/initial-value process and
> actual quantized per-viewer UDP/DTLS/two-peer production owner retained30KiB sparse exclusion/
> baseline expiry/full recovery/abandon/lateACK/app rejection/epochs/stale fragments/backpressure/
> loss/MTU and bounded cache invariants. Eight14-source/stripping/no-reverse graphs per profile;
> ten ZIPs,320 canonical hashes(118 owner inputs), five controls and OpenSSL identities independently
> checked. Focused Windows/macOS scopes separate; wires/dependencies unchanged. Host owns IO/clocks/
> authentication/migration. Multi-client/codegen/reliable events/World hosting/physical/production/
> full replication remain open.

> **✅ Bounded fair multi-peer entity view fanout — four Linux profiles accepted:**
> Caller-driven scheduler stages owning bounded already-scoped source/ownership copies for1..64
> distinct peers, then one target/Pump. Round-robin backpressure/finite attempts/owning event gate/
> cancellation/nonwrapping cycles are explicit; after peer Submit only nonthrowing accounting/event/
> drop remains. Previously admitted peers stay committed. [Validation](../../Tests/Network/entity-view-fanout-validation.md)
> passed1084 required executions at `80e73579` in [manual Action 47594857465](https://github.com/jimlee1972/Nexora/actions/runs/47594857465) (830 regular+254 focused), zero selected skips/failures/errors.
> Four Linux profiles passed two-peer fairness/frozen sources/actual ACK release/event gate/cancel/
> initial policy,64-target/byte/shape/semantic/epoch/MAX/options and complete Begin/Pump allocation
> sweeps including partial-admission/backend-channel rollback. Independent Python scheduling/charge/
> finite-attempt/frozen-frame/cancel/epoch/MAX process ledger matched. Real UDP/DTLS server/two
> borrowed channels/two clients/three OS peers proved other-peer completion during paused decode/
> ACK and frozen retry after actual ACK release, with independent complete private/initial/quantized
> code/reconstruction/30KiB sparse exclusion/queue pressure/loss/MTU/fresh per-link stdin PSKs.
> Eight14-source/stripping/no-reverse graphs per profile; ten ZIPs,326 canonical hashes(124 fanout
> inputs), five controls and OpenSSL identities independently checked. Focused Windows/macOS scopes
> separate; wires/dependencies unchanged. Host owns Interest/authentication/IO/clocks/World commit.
> Global tick/byte scheduling/large-world capture/single-port hosting/codegen/reliable events/World
> hosting/physical/production/full replication remain open.

> **✅ Shared-port fair entity view fanout — four Linux profiles accepted:**
> Production DatagramRouter/two independent UDP/DTLS/Connection/RMC/peer policy owners compose
> with explicit fair fanout over one physical server port; no new host API/wire/dependency.
> Four added native/three-process cases retain paused-peer fairness, frozen actual-ACK retry,
> independent complete private/initial/quantized/30KiB sparse references and per-link queue pressure/
> loss/MTU/fresh stdin PSKs. Closing child0 leaves one route; a fresh actual child1 request/reply
> succeeds before parent close invalidates the last child and retires exact live queue counters.
> [Validation](../../Tests/Network/routed-fanout-validation.md) passed1100 required executions at
> `1ea966e2` in [manual Action 47597817720](https://github.com/jimlee1972/Nexora/actions/runs/47597817720) (846 regular+254 focused), zero selected skips/failures/errors.
> Deterministic actual loopback/RMC release ordering first drains completed old source0 before
> newly ready source1, preserving complete independent values. Original unshared cases and
> eight14-source/Core-only/stripping/no-reverse graphs remain required.
> Ten ZIPs/JUnit/SDK/all retained proofs and328 canonical source hashes(126 domain inputs), five
> controls independently verified in the [receipt](../../Tests/Hardening/routed-fanout-native-acceptance-2026-12-06.json). Focused Windows/macOS scopes separate.
> Host owns endpoint/session/authentication/IO/clocks/source/World publication. Automatic listener/
> cookies/key/PKI/NAT/discovery/migration, large-world capture/global scheduling/codegen/reliable
> events/World hosting/physical/production/full replication remain open. Initial diagnostic
> Action47596927105 failed one original UDP receiver-order case and is excluded from accepted evidence.

> **✅ Reliable entity events with explicit application commit — four Linux profiles accepted:**
> ReliableEntityEventStream owns bounded checked schema/reserved TX metadata/one RX event identity
> over an exclusive borrowed RMC. NRE1 exact-schema data stages before nonthrowing metadata admission;
> only exact NRC1 application commit ACK evicts its pending source/charge, never cumulative eviction.
> Owning allocation-free Take neither ACKs nor frees obligation. Host applies once then retries
> Commit(epoch,id) after ACK pressure/exception; old taken events cannot commit a new session's same
> ID. Strict channel-first epoch Reset explicitly invalidates obligations, with owning values intact.
> [Validation](../../Tests/Network/reliable-entity-events-validation.md) passed1128 required executions at
> `5a2b1ab8` in [manual Action 47600491905](https://github.com/jimlee1972/Nexora/actions/runs/47600491905) (874 regular+254 focused), zero selected skips/failures/errors.
> All4Linux complete values/opaque/required/type/byte-count/strict schema-version-hash/target/length/
> epochs/MAX/lifetime/individual ACK and full constructor-Submit-Consume-Commit allocation rollback,
> noalloc Take. Separate native process matched768 independent Python FNV/NRE1/PRSN/NRC1 bytes/commit
> rows plus malformed identity/schema/state oracle. Real UDP/DTLS duplex50KiB/empty-body/two OS peers
> passed actual commit/reset-ready barriers/old complete event+commit epoch refusal/epoch2/loss/
> queue pressure/MTU/fresh stdin PSK. Eight14-source/Core-only/stripping/no-reverse graphs unchanged.
> Ten ZIPs/JUnit/SDK/all retained-new proofs and334 canonical hashes(132 event inputs), five controls
> independently checked in the [receipt](../../Tests/Hardening/reliable-entity-events-native-acceptance-2026-12-06.json). Focused Windows/macOS scopes separate.
> Existing state wires/C ABI/dependencies unchanged; host owns target authorization/generation,
> effect/commit ordering, source retention/recovery/IO/clocks/session. RMC/transport bounded expiry/
> failure contracts remain; no automatic resubmission or durable cross-crash exactly-once claim.
> Codegen/ReliableEvent authorization/World hosting/durable/physical/production/full replication open.

> **✅ Generated typed replication codecs — four Linux profiles accepted:**
> Existing real Clang canonical metadata plus explicit stable-ID bindings emit compiled C++20
> Schema/Policies/FieldIDs/Kind/ContractHash and direct-member state/event adapters for supported
> public aggregates. Immutable numeric schema tables replace runtime reflection member traversal.
> Exact bounded keys/types/live-retired IDs/tokens/include paths/policies/quantization validate before
> deterministic one-file atomic output; versioned normalized contracts avoid absolute path/order/time
> drift. Compiler asserts supported nonstatic addressable member types and nothrow aggregate moves.
> Owning unknown values/per-ID optional absence/raw signed-unsigned64/quantization/required fields
> survive typed/wire round trips and actual ACK-baseline privacy/initial absence. Exact wire schema,
> quotas/aliases/full four-entry-point allocation rollback preserve outputs. ContractHash is host
> metadata, not wire/auth/automatic negotiation; schema migration/agreement remain explicit.
> [Validation](../../Tests/Network/generated-replication-validation.md) passed1156 required executions at
> `65a7bf0d` in [manual Action 47605135823](https://github.com/jimlee1972/Nexora/actions/runs/47605135823) (902 regular+254 focused), zero selected skips/failures/errors.
> Native process matched768 independent Python FNV/PRSN/presence/unknown rows; real renamed-source/
> reordered-spec output, unsafe/invalid/retired manifest/JSON and actual atomic replacement faults
> passed. Actual generated UDP/DTLS reliable events/two OS peers passed independent full source+typed
> reconstruction/commit-reset barriers/old epoch/loss/queue/MTU/fresh stdin PSK. Ten ZIPs/JUnit/SDK/
> all retained-new proofs and344 canonical hashes(142 inputs), five controls independently checked
> in the [receipt](../../Tests/Hardening/generated-replication-native-acceptance-2026-12-06.json). Actual selected Clang driver/header/reflection hashes retained and
> matched to source/JUnit/artifacts; not full toolchain pinning. Eight14-source/Core-only/stripping/
> no-reverse graphs unchanged; native Linux fixtures only, focused Windows/macOS scopes separate.
> Initial diagnostic47604654415 failed generated guard indentation under unchanged -Werror; braced
> output fixes it and that run is excluded. No dependency/C ABI/existing wire change. Broader type/
> attribute/PredictionState/RPC/migration/World hosting/physical/production/full replication open.

> **✅ Finite floating replication codecs — four Linux profiles accepted:**
> Actual Clang/direct-member generator supports float32/float64/float32x3 for float/double/array3.
> Fixed Bytes4/8/12 preserve exact finite IEEE754 bits/signed zero/subnormals/endpoints; integer
> exponent checks refuse NaN/Infinity before incoming conversion and whole-vector publication.
> No floating arithmetic/quantization/new wire type. Existing ownership/absence/policy/limits/strong
> four-entry output/allocation/alias contracts apply. Host explicitly migrates schema and agrees
> binding ContractHash; Bytes schema hash alone cannot identify typed semantics.
> [Validation](../../Tests/Network/floating-replication-validation.md) passed1184 required executions at
> `1856810b` in [manual Action 47608458579](https://github.com/jimlee1972/Nexora/actions/runs/47608458579) (930 regular+254 focused), zero selected skips/failures/errors.
> All4Linux compiled real generated headers,768 independent Python integer-bit wire rows, actual
> renamed-source/reordered-spec byte reproduction/unsafe-float quantization-type/atomic-output faults,
> NaN/Infinity/all vector components/exact lengths and four allocation sweeps passed. Actual UDP/DTLS
> reliable events/two OS peers passed independent complete bytes+generated bit-exact typed values,
> duplex50,000-byte/empty/commit-reset barriers/old epoch/loss/queue/MTU/fresh stdin PSK. Ten ZIP/JUnit/SDK/
> all retained-new proofs and351 canonical hashes(149 inputs)/five controls independently checked
> in the [receipt](../../Tests/Hardening/floating-replication-native-acceptance-2026-12-06.json). Actual Clang driver/header/reflection identities matched to source/
> JUnit/artifacts, not full toolchain pinning. Eight14-source/Core-only/stripping/no-reverse graphs
> unchanged. Native Linux fixture scope; focused Windows/macOS separate. No dependencies/C ABI/
> World effects; other types/PredictionState/RPC/physical/production/full replication open.

> **✅ Exact finite floating quantization — four Linux profiles accepted:**
> Explicit Network float/double/vector3 Bytes codecs use integer endpoints within exact binary32/64
> integer ranges and1..24/1..53-bit codes. Fixed integer rationals avoid FP arithmetic/modes/wide
> compiler intrinsics: normalized ties-greater encoding, IEEE nearest-even reconstruction, subnormal
> sources/positive quantized zero/constant code0. Exact LE component bytes/padding and finite/range/
> schema/options errors preserve outputs, one encoder allocation/noalloc whole decode. Host agrees
> options/type/order and migrates schema IDs/versions; Bytes hash does not include options.
> [Validation](../../Tests/Network/floating-quantization-validation.md) passed1212 required executions at
> `b44a27b8` in [manual Action 47611456744](https://github.com/jimlee1972/Nexora/actions/runs/47611456744) (958 regular+254 focused), zero selected skips/failures/errors.
> All24/53 widths/full endpoints/ties/8193 monotonic references/constants/subnormals/zero/strong-output
> and768 independent Python Fraction/IEEE-bit/FNV/PRSN scalar-vector rows passed. Actual UDP/DTLS
> reliable events/two OS peers passed complete independent bytes plus actual bit-exact typed decode,
> duplex50,000-byte/empty/commit-reset barriers/old epochs/loss-pressure-MTU/fresh stdin PSK. Ten ZIP/
> JUnit/SDK/retained-new proofs and357 canonical hashes(155 inputs)/five controls independently checked
> in the [receipt](../../Tests/Hardening/floating-quantization-native-acceptance-2026-12-06.json). Eight14-source/Core-only/stripping/no-reverse graphs unchanged. Native
> Linux new fixture scope; focused Windows/macOS separate. No dependencies/C ABI/wire changes;
> arbitrary real endpoints/physics/physical/production/full replication open.

> **✅ Generated floating quantization bindings — four Linux profiles accepted:**
> Canonical reflection explicitly binds float32/float64/float32x3 floating_quantization with exact
> integer endpoints/1..24-or53 bits/constants. Unsupported keys/types/ranges/widths refuse before
> atomic output; integer quantization remains integer-only, unopted contracts/header bytes unchanged.
> Actual generated members share noalloc noexcept source preflight before payload allocation and
> precise byte charge/exact codec/owning opaque/presence/actual ACK policy/four-entry output-alias-
> allocation contracts. Quantized reconstruction is lossy with accepted rational rounding. Options
> change ContractHash, not ordinary Bytes schemas; host agrees bindings/options and migrates IDs/versions.
> [Validation](../../Tests/Network/generated-quantized-validation.md) passed1240 required executions at
> `ead37793` in [manual Action 47614411888](https://github.com/jimlee1972/Nexora/actions/runs/47614411888) (986 regular+254 focused), zero selected skips/failures/errors.
> All4Linux real Clang/header compile/provenance,768 independent Python Fraction/IEEE-bit/FNV/PRSN
> rows, prior accepted integer/raw-finite compiled-header digests after real reflection, renamed/
> reordered specs/invalid inputs/atomic failure/contract identity/no implicit opt-in and all3 noalloc
> validators/range refusal/four allocation sweeps/aliases passed. Actual generated UDP/DTLS reliable
> events/two OS peers passed independent complete code bytes+typed reconstruction/duplex50,000-byte/
> empty/commit-reset barriers/old epochs/actual ACK/loss-pressure-MTU/fresh stdin PSK. Ten ZIP/JUnit/
> SDK/retained-new proofs and364 canonical hashes(162 inputs)/five controls independently checked
> in the [receipt](../../Tests/Hardening/generated-quantized-native-acceptance-2026-12-06.json); actual Clang driver/header/reflection identities matched source/JUnit/
> artifacts, not full toolchain pinning. Eight14-source/Core-only/stripping/no-reverse graphs unchanged.
> Native Linux fixture scope; focused Windows/macOS separate. No dependencies/C ABI/wire/World effects;
> full type-attributes/policy discovery/PredictionState/physics/arbitrary real bounds/physical/production/full replication open.

> **✅ Reliable character replication session — Linux client accepted:**
> Optional caller-thread nonmovable CharacterReplicationSession owns one predictor/authority and
> exclusively borrows RMC, immutable role/step/history1..1024, one pending work and owning event.
> Prediction/authority/heartbeat stages before Queue then no-throw publication; all failure paths
> preserve state/history/fences/work/channel for retry. Explicit receive/apply/current-world replay,
> reserved predictor copies/noalloc consume-TakeEvent, initial/same-ack heartbeat and strictly newer
> owner-plus-channel Bind/outer-inner epoch guards preserve NPC1/NPR1. Host handles authenticated
> routing/rates/ticks/config/current snapshots/revisions/readiness/IO/clocks/World effects.
> [Validation](../../Tests/Runtime/character-session-validation.md) at `3132673e` passed1254 required
> executions in [manual Action 47619427044](https://github.com/jimlee1972/Nexora/actions/runs/47619427044) (1000 regular+254 focused), zero selected skips/failures/errors.
> Two Linux client profiles passed2048 delayed actual-channel/raw-motor floor-wall/jump/crouch/streaming
> steps, all five publication allocation sweeps/complete rollback and exact retry/noalloc/copy capacity,
> 768 independent integer-bit complete NPC1/NPR1 rows/signed zero/subnormal/full identities/six ground/
> eight flags/heartbeat pending. Actual UDP/DTLS/two OS peers passed128 inputs/two epochs, independent
> full authority/replay, initial heartbeat/retained messages/reset-ready barrier/stale inner-outer epoch/
> owning state/loss-pressure-MTU/fresh private stdin PSK. Headless graph only, native flags false.
> Ten ZIP/source/recipe/jobs/JUnit/logs/SDK/retained-new proofs and370 canonical hashes(175 inputs)/five
> controls independently checked in the [receipt](../../Tests/Hardening/character-session-native-acceptance-2026-12-06.json). Network14 Core-only/bridge2/no-reverse/
> eight stripping graphs unchanged; native Linux fixture scope, focused Windows/macOS separate.
> No new modules/dependencies/C ABI/wire/World effects. Renderer-free dedicated/Jolt/historical rollback/
> root-external authority/non-Linux/physical/production/full M6 stay open.

> **✅ Generated Boolean/UTF-8 members — four Linux profiles accepted:**
> Canonical reflection explicitly binds bool/std::string through boolean/utf8 to existing Bytes
> schemas. Boolean exact0/1 byte, UTF8 maximum_bytes0..65536/whole-wire limits, present-empty/false
> versus absence/required/opaque/policies retained. Shared noalloc scalar validation rejects invalid
> overlong/lone/truncated/surrogate/above10FFFF; valid NUL/BOM/noncharacters/combining bytes unchanged,
> no normalization/rendering. All present source strings preflight before payload allocation;
> primitive strings and whole four-entry typed outputs stage before publication. Existing generated
> contracts/header bytes unchanged; host agrees bindings/types/options and migrates schema IDs/versions.
> [Validation](../../Tests/Network/generated-text-validation.md) at `58303f64` passed1282 required
> executions in [manual Action 47622632039](https://github.com/jimlee1972/Nexora/actions/runs/47622632039) (1028 regular+254 focused), zero selected skips/failures/errors.
> All4Linux real Clang/header/provenance/1,112,064 scalar values/malformed Boolean-UTF8/quotas/noalloc/
> string allocation/all four entrypoint strong outputs/aliases/actual remote ACK privacy-initial absence,
> 768 independent Python UTF8/FNV/PRSN/full typed rows/three prior accepted compiled-header digests/
> renamed-reordered specs/contract identity/invalid manifests/atomic publication passed. Actual generated
> UDP/DTLS reliable events/two OS peers passed complete independent payload+typed bytes/duplex50,000-byte/
> empty/commit-reset barriers/old epoch/owning/actual ACK/loss-pressure-MTU/fresh private stdin PSK.
> Ten ZIP/source/recipe/jobs/JUnit/logs/SDK/retained-new proofs and377 canonical hashes(182 inputs)/five
> controls independently checked in the [receipt](../../Tests/Hardening/generated-text-native-acceptance-2026-12-06.json); selected actual Clang/header/reflection
> identities match source/JUnit/artifacts, not full toolchain pinning. Network14 Core-only/eight
> stripping/no-reverse unchanged; native Linux fixture scope, focused Windows/macOS separate. No
> dependencies/C ABI/PRSN/World effects. Host owns auth/effects/IO; broader types-attributes/PredictionState/
> RPC/non-Linux/physical/production/full replication open.

> **✅ Reliable RPC method dispatch — four Linux profiles accepted:**
> RpcDispatchStream owns bounded immutable sorted method/direction/ownership/typed-contract/schema
> registry and role, canonical FNV consistency fence and owning stamped calls over existing NRE1/
> PRSN/NRC1. Source/receive stage before reliable admission, then no-throw publish; noalloc structural/
> role/ownership/registry/parameter preflight, explicit host Take/typed decode/current generation-
> ownership/effects/Commit/exact remote ACK, retry without repeated effects. ACK can progress while
> call untaken; owning params/stamps survive reset. Fresh coordinated epoch on reconnect/dispatcher-
> registry replacement, not auth/automatic negotiation; no callbacks/IO/workers/World writes.
> [Validation](../../Tests/Network/rpc-dispatch-validation.md) at `4e29cfef` passed1310 required
> executions in [manual Action 47627490586](https://github.com/jimlee1972/Nexora/actions/runs/47627490586) (1056 regular+254 focused), zero selected skips/failures/errors.
> All4Linux real Clang Boolean-UTF8 args/independent registry-schema goldens/512 duplex typed handled
> calls/multi-method-direction/default owner denial+retry/contract mismatch/64methods1024fields/quotas/
> noalloc/four allocation paths/strong state/exact ACK queue retry/ACK while untaken/terminal fences,
> 768 independent Python nested RPC/FNV/PRSN/NRE1/NRC1/full parameter+ACK rows and actual UDP/DTLS/
> two OS peers passed full registry-method-target-param values/owner denial-retry/typed decode/
> duplex50,000-byte-empty/commit-reset-ready barriers/old epochs/owning/loss-pressure-MTU/private stdin
> PSK. Explicit host typed rejection before effects remains required beyond generic schema/shape checks.
> Ten ZIP/source/recipe/jobs/JUnit/logs/SDK/retained-new proofs and383 canonical hashes(188 inputs)/five
> controls independently verified in the [receipt](../../Tests/Hardening/rpc-dispatch-native-acceptance-2026-12-06.json); shared actual Clang/header/reflection
> identities retained. Network14 Core-only/eight stripping/no-reverse unchanged, no dependencies/
> C ABI/old format/World effects. Native Linux fixture scope; focused Windows/macOS separate. Host
> owns binding agreement/schema migration/auth/rates/current ownership-generation/effects/IO; full
> method-function codegen/request-reply/unreliable-timeout/rate-hosting/non-Linux/physical/production/
> full RPC-replication remain open.

> **✅ Generated typed RPC bindings — four Linux profiles accepted:**
> Optional explicit rpc_registry generates bounded immutable sorted method definitions and direct
> typed Prepare/Decode over selected real Clang event codecs; versioned complete normalized codec/
> header SHA-256 first8bytesLE typed consistency contract covers options beyond Bytes schema hash.
> Full descriptor/current epoch-registry-ID-method-target checks/staged owning strong outputs,
> no implicit queue/auth/effects/callback/ACK; host current ownership-generation/effects/Commit/fresh
> coordinated epoch remain explicit. Unopted models/four prior compiled generated headers unchanged.
> [Validation](../../Tests/Network/generated-rpc-validation.md) at `b882d014` passed1338 required
> executions in [manual Action 47630951650](https://github.com/jimlee1972/Nexora/actions/runs/47630951650) (1084regular+254focused), zero selected skips/failures/errors.
> All4Linux actual compiled registry/typed consumers including RpcCall/std method-name shadowing,
> independent typed-contract-schema-registry
> literals/512duplex handledcalls/real nested wire-exact ACK/owner denial-trusted retry/noalloc Take/
> two event codecs-exact emptyUTF8/owning stale refusal/identity-descriptor guards/canonical Boolean/
> UTF8-capacity/two allocation paths with different sentinel outputs/strong whole stream-channel/
> exact retry/no implicit queue-direction gate passed. Actual codegen64methods1024fields/strict
> manifest/mutations/version-options migration beyond same Bytes schema/determinism-renamed source/
> four legacy headers/atomic publication,768independent Python typedcontract-FNV-schema-registry-
> nested PRSN-NRE1-NRC1/full parameterACK rows and actual UDP-DTLS/two OS peers passed complete
> independent registry-method-target-param typed values/ownership refusal-retry/duplex50,000-byte-
> empty/commit-reset-ready barriers/old epochs/owning/ACK/loss-pressure-MTU/fresh private stdin PSK.
> Ten ZIP/source/recipe/jobs/JUnit/logs/SDK/retained-new proofs/actual Clang identities and389 canonical
> hashes(194 inputs)/five controls verified in the [receipt](../../Tests/Hardening/generated-rpc-native-acceptance-2026-12-06.json). Shared compiler/reflection/
> fixture identities agree with GeneratedText; native fixtures Linux only, focused Windows/macOS
> separate. Network14 Core-only/eight stripping/no reverse/dependencies/C ABI/NRE1-PRSN-NRC1 unchanged.
> No local configure/compiler/codegen/native execution. Full function AST/attributes/automatic effect
> binding/requestreply/unreliable-timeout/rate hosting/nonLinux/physical/production/full RPC-replication open.

> **✅ Fair reliable RPC fanout — four Linux profiles accepted:**
> RpcFanout owns bounded frozen per-peer calls after noalloc whole-batch preflight and staged copy,
> one round-robin Submit per explicit Pump/finite Backpressure-only retry/terminal refusal. Unique
> borrowed streams/opaque tags, monotonic cycle, held owning scalar event/noalloc Take, strong Begin/
> Submit exception state; Cancel retains held metadata/cycle/admitted peer work. Exact remote ACK
> remains per-peer, no callbacks/IO/auth/typed handling/live generation-ownership/effects/Commit
> implicit; host owns lifetimes. [Validation](../../Tests/Network/rpc-fanout-validation.md) at
> `226ccb4b` passed1366 required executions in [manual Action 47634685559](https://github.com/jimlee1972/Nexora/actions/runs/47634685559)
> (1112regular+254focused), zero selected skips/failures/errors. All4Linux actual typed blocked-peer
> fairness/other peer complete before frozen retry/exact actual ACK/input mutation/512additional
> full typed calls in256cycles/held events/noalloc Take/epoch fence,64offers4MiB/exact charges/finite
> attempts/cancel/terminal refusals/both allocation paths-whole state retry/terminal IDs passed.
> Separate compiled process matched768 independent Python batch scheduling-charge-attempt-cancel-
> metadata ledgers/full u64 identities/FNV registry-schema/full accepted nested PRSN-NRE1-NRC1+ACK.
> Actual single server port/UDP-DTLS/two clients/three OS peers passed explicit admission-routerpump/
> full independent registry-method-epochID-target-params/actual generated typed decode/paused first
> decode-ACK/other peer completion/frozen exact-ACK retry/explicit host effects-Commit. After4 outbound
> calls handled/remotely ACKed, close child0 then fresh actual C2S RPC/default ownership denial-
> trusted retry/typed effects-Commit-exact ACK on survivor, parent close retires remaining child/
> queues; loss-pressure-MTU/private per-link stdin PSKs and deterministic earlier-held versus newer
> ready message order passed. Ten ZIP/source/recipe/jobs/JUnit/logs/SDK/retained-new proofs/shared
> actual Clang identities and395 canonical hashes(200inputs)/five controls verified in the
> [receipt](../../Tests/Hardening/rpc-fanout-native-acceptance-2026-12-06.json). Network14 Core-only/eight stripping/no-reverse/dependencies/C ABI/oldwire
> unchanged. No local configure/compiler/codegen/native execution; native fixtures Linux only,
> focused Windows/macOS separate. Full global hosting/function AST/attributes/requestreply/nonLinux/
> physical/production/full RPC-replication and parent remain open.

> **✅ Caller-clock RPC receive admission — four Linux profiles accepted:**
> Immutable copied aggregate/method call-byte rules(65scopes), old constructor unlimited/registry-
> wire-old enums unchanged. Full preflight then noalloc RateLimited; charge once after reliable
> receive only, never on refusal/exception/ACK/stale. Caller-clock monotonic milliseconds/integer
> fractions/MAX overflow-safe saturation, owning state/new-epoch reset; host retains ordered full
> input and drains ACKs, typed rejection stays charged. No implicit IO/workers/auth/effects/Commit.
> [Validation](../../Tests/Network/rpc-admission-validation.md) at `02294af7` passed1394
> executions in [manual Action 47639369254](https://github.com/jimlee1972/Nexora/actions/runs/47639369254)(1140regular+254focused), zero selected skips/failures/
> errors.512 actual generated typed calls/full wire/exact scoped charges/ownership/same-input retry/
> stale-ACK nocharge/explicit host Commit/MAX/epoch;65scopes/bounds/fraction333-334ms/byte ceiling/
> unlisted methods/duplex ACK with exhausted held call/typed rejection charged/preflight priority/
> both allocation sweeps-whole state retry passed.768 independent Python Fraction scenarios/2304
> exact status-clock-credits-fractions-counters-pending/full FNV-registry PRSN-NRE1-NRC1 wire+actual
> ACK observations passed through compiled real channels/typed consumers, including backward/equal/
> MAX/oversized calls. Actual UDP-DTLS/two OS peers/duplex50000-empty/host commit-release barriers/
> epoch2/default-owner denial/trusted retained retry/caller-clock/loss-pressure-MTU/private PSKs/
> bounded complete Data plus independent ACK drain passed. Ten ZIP/source/recipe/jobs/JUnit/logs/
> SDK/shared actual Clang identities/all retained-new proofs/401 canonical hashes(206inputs)/five
> controls verified in [receipt](../../Tests/Hardening/rpc-admission-native-acceptance-2026-12-06.json). Network14 Core-only/eight stripping/no-reverse/C ABI/
> codegen identities unchanged. No local configure/compiler/codegen/native execution. Native scope
> Linux; focused Windows/macOS separate. Full global hosting/functionAST/requestreply/nonLinux/
> physical/production/full RPC and parent remain open.

> **✅ Root rotation tracks — Linux client profiles accepted:**
> RootRotationTrack owns2..4096normalized canonical quaternion keys or actual compressed joint0
> endpoints/singleframe curve; staged Build/copy strong rollback/owning copies/move-unbound source.
> Immutable noalloc shortest-arc interval Delta removes Q0 and orders noncommuting cycle powers,
> <=million cycles/two key searches/20binary-power steps; canonical FNV/no format change. Host owns
> clocks/axes/current orientation/once-only apply/visible root stripping; no actor/motor/SE3/warp/GPU.
> [Validation](../../Tests/Animation/root-rotation-validation.md) at `a36b573d` passed1400
> required executions in [manual Action 47641863751](https://github.com/jimlee1972/Nexora/actions/runs/47641863751)(1146regular+254focused), zero selected
> skips/failures/errors. Both Linux clients passed2048analytic/noncommuting split/quantized NPS1
> reference intervals/million-cycle endpoint/actual joint0/source unchanged/owning copy-move/
> fingerprints/singleframe.4096keys/max1,048,576compressed samples/minmax duration/bounds/noalloc/
> canonical/huge norm/three full allocation paths rollback passed.1024compiled scenarios matched
> independent Python3x3Rodrigues interpolation/integer matrix powers/absolute interval oracle/full
> quaternion-null statuses/NPS1header-frame-joint-size/signed root decode/canonical authored-key FNV,
> including noncommuting cycles/million/equal-negative-reversed-overlimit clocks. Animation9sources/
> Foundation-only/bridge3/eight actual stripping graphs retained; headless graph scope only. Ten ZIP/
> source/recipes/jobs/JUnit/logs/SDK/new-retained exact proofs/shared compiler identities and404
> canonical hashes(23inputs)/five controls verified in [receipt](../../Tests/Hardening/root-rotation-native-acceptance-2026-12-06.json). No local configure/
> compiler/codegen/native execution, no new SDK/module/dependencies/C ABI/NPS1. Runtime orientation/
> visual-root integration/SE3-targetrotation-warp/GPU/reverse/winding/nonLinux/physical/production/
> full V2-M8 and parent remain open.

> **✅ Frozen root rotation target windows — Linux clients accepted:**
> RootRotationWarp owns source/window/frozen normalized world endpoints. Shortest canonical LEFT
> smoothstep correction aligns deadline target and cancels outside, preserving exact original local
> pre-post increments/no replay/zero added edge angular velocity. Immutable noalloc bounded sampling,
> staged Bind/copy strong rollback/owning copies/moved-from refusal/source-only fingerprint. Host
> owns world orientation/anchor/clock/once-only apply/visible-root stripping/SE3-collision-speed.
> [Validation](../../Tests/Animation/rotation-warp-validation.md) at `72651d85` passed1406
> required executions in [manual Action 47644806452](https://github.com/jimlee1972/Nexora/actions/runs/47644806452)(1152regular+254focused), zero selected skips/
> failures/errors. Both Linux clients passed2048noncommuting split/target/exact outside increments/
> edge velocity/frozen source/copy-move/identity-halfturn/compressed roots; bounds-noalloc/Bind-copy
> allocation sweeps/whole state retry/4096keys/millioncycles/huge quaternion norms/tiny window.
> 1024compiled scenarios matched independent3x3Rodrigues/integer matrix powers/left-path/worldtarget/
> full quaternion-null/exact outside/metadata/FNV/raw NPS1 oracles. Animation9Foundation-only
> sources/bridge3/eight actual stripping/no-reverse graphs retained; headless graph scope only.
> Ten ZIP/source/recipes/jobs/JUnit/logs/SDK/new-retained exact proofs/shared compiler identities/
> 407canonical hashes(26inputs)/five controls verified in [receipt](../../Tests/Hardening/rotation-warp-native-acceptance-2026-12-06.json). No local configure/
> compiler/codegen/native execution; no SDK/module/dependency/C ABI/NPS1 change. No actor-world-motor
> mutation/automatic retarget/events/IO/jobs/GPU. Runtime orientation/visible-root integration/SE3/
> dynamic retarget/GPU/nonLinux/physical/production/full V2-M8 and parent remain open.

> **✅ Oriented character runtime — Linux clients accepted:**
> OrientedCharacterRuntime owns the existing character motor/pose history plus frozen rotation warp.
> Apply root rotation once to host orientation and lock visible root rotation; stage all fallible
> work before existing Tick, then only no-throw frame/orientation publication. Whole actor/rotation/
> pose-clock-tick rollback and same-tick retry; no full owner clone per Tick. Hold consumes tick,
> freezes clock-pose-orientation/clears velocity/no catch-up; zero time preserves exact orientation.
> Transition/interruption root stripping, seek/rebind fences, translation-only retarget, owning
> copy/move. Host explicitly publishes World transforms preserving scale as a separate transaction;
> the Y-up capsule stays unchanged and rotation advances independently of collision-limited motion.
> [Validation](../../Tests/Runtime/oriented-character-validation.md) at `ad96a66a` passed1412
> executions in [manual Action 47649358340](https://github.com/jimlee1972/Nexora/actions/runs/47649358340)(1158regular+254focused), zero selected skips/failures/
> errors. Both Linux clients passed2048actual compressed pose/motor-floor/warp/World replay, root
> locking/owning palettes/hold-zero-transition-fences/collision,512joint bounds/invalid-unit-rawroot/
> matrix-motor overflow/complete Bind-Tick-transition-copy allocation sweeps/whole state retry.
> 1024compiled scenarios4096observations matched independent matrix-Rodrigues/integer-power/raw NPS1
> root and child TRS/full palettes/actual motor/hold clock/deadline/full scaled World matrix oracle.
> Animation9Foundation-only sources/bridge3/eight stripping-no-reverse graphs retained; headless is
> graph only. Ten ZIP/source/recipes/jobs/JUnit/logs/SDK/new-retained exact proofs/shared compiler
> identities/412canonical hashes(37inputs)/five source controls verified in [receipt](../../Tests/Hardening/oriented-character-native-acceptance-2026-12-06.json).
> No local configure/compiler/codegen/native execution; no SDK/module/dependency/C ABI/NPS1 change.
> Rotation retarget/SE3/angular physics/production graph-cook/GPU/nonLinux/physical/production/full
> V2-M8 and parent remain open.


> **✅ Active rotation retarget — Linux clients accepted:**
> Explicit RootRotationWarp Retarget rebases from actual world orientation, retaining source and
> original deadline; shortest LEFT correction/no immediate turn/latest same-clock target, noalloc/
> noexcept/whole binding rollback, retired clocks/Bind restores domain. Runtime RetargetRotation
> validates current unit orientation without actor/translation/history/tick/clock/World mutation;
> holds/zero-time exact orientation and resume without catch-up, Seek/rebind fences retained.
> C0 continuity only: correction angular velocity restarts zero. Host owns correspondence/cadence/
> anchors/speed; translation and rotation retarget/World publication remain separate transactions.
> [Validation](../../Tests/Runtime/rotation-retarget-validation.md) at `08a39758` passed1418
> executions in [manual Action 47652071617](https://github.com/jimlee1972/Nexora/actions/runs/47652071617)(1164regular+254focused), zero selected skips/failures/
> errors. Both Linux clients passed2048actual compressed motor/World replays/noncommuting targets/
> no snap/deadline/exact post increments/root locking/holds-latest-zero-time; invalid/full-binding
> noalloc4096keys/millioncycles/huge quaternion/tinywindow/unit wrapper/retargeted Tick allocation
> sweeps/full state retry/retired Seek/rebind bootstrap.1024compiled scenarios7168observations match
> independent matrix/Rodrigues/integer-power/rebased path/raw NPS1 root-child/full CPU palette/actual
> motor/full scaled World oracles. Animation9Foundation-only sources/bridge3/eight stripping graphs/
> all old proofs retained; headless graph only. Ten ZIP/source/recipes/jobs/JUnit/logs/SDK/new-retained
> exact proofs/shared compiler identities/414canonical39domain hashes/five source controls verified
> in [receipt](../../Tests/Hardening/rotation-retarget-native-acceptance-2026-12-06.json). No local configure/compiler/codegen/native execution or new SDK/module/
> dependency/C ABI/NPS1. C++ consumers rebuild extended warp layout. Angular velocity continuity/
> SE3/angular physics/graph-cook/GPU/nonLinux/physical/production/full V2-M8 and parent remain open.


> **✅ Continuous rotation retarget — Linux clients accepted:**
> Explicit RetargetContinuous/Runtime seam inherits correction BODY angular velocity using a
> Lie-Hermite log/right Jacobian/stable small-angle series. Ratio-first tangent avoids intermediate
> velocity overflow in subnormal windows, retaining original deadline/source/minimum clock/owning
> copies. Noalloc/noexcept/whole binding rollback; Bind/ordinary Retarget reset to zero-tangent/C0.
> Host actor/orientation/translation/history/tick/clock/World remain unchanged, held clip derivative
> resumes without wall-time catch-up. [Validation](../../Tests/Runtime/continuous-rotation-validation.md)
> at `0f286770` passed1424 executions in [manual Action 47655681968](https://github.com/jimlee1972/Nexora/actions/runs/47655681968)(1170regular+254focused),
> zero selected skips/failures/errors. Both Linux clients passed2048actual compressed character/
> motor/World replays, noncommuting one-sided angular rates/C0 control/tiny-halfturns; noalloc4096keys/
> millioncycles/subnormal velocity ratio/sameclock4096/C0-Bind reset/midpoint binding rollback/full
> Tick state-tangent allocation retry.1024compiled scenarios7168observations match independent
> matrix fourth-order BODY derivatives/Rodrigues/raw NPS1 root-child/full palettes/motor/scaled World
> oracles, no production Jacobian/quaternion imports. All prior proofs/Animation9Foundation-only
> sources/bridge3/eight stripping graphs retained; headless graph only. Ten ZIP/source/recipes/jobs/
> JUnit/logs/SDK/new-retained exact proofs/shared compiler identities/416canonical41domain hashes/
> five controls verified in [receipt](../../Tests/Hardening/continuous-rotation-native-acceptance-2026-12-06.json). No local configure/compiler/codegen/native
> execution or new SDK/module/dependency/stable C ABI/NPS1; C++ consumers rebuild extended layout.
> Continuity covers correction clip time and authored-smooth requested root rates with continuous
> anchors. Source key jumps/pause-resume/teleports/overshoot/speed-acceleration-jerk/winding policy/
> SE3/angular physics/graph-cook/GPU/nonLinux/physical/production/full V2-M8 and parent remain open.


> **✅ Transactional transform retarget — Linux clients accepted:**
> RetargetTransform publishes the translation and continuous-rotation target pair together on
> the serialized caller thread. Bounded rotation-source preparation precedes the last fallible
> translation gate and no-throw rotation move; failed allocation/late position overflow or expiry
> preserves both old bindings/tangents/history/clock/tick. Early scalar/unit/rotation-clock guards
> allocate nothing; the whole setter may allocate. Each original deadline and requested correction
> velocity survives; a common deadline is a host assertion. No immediate host state movement or
> World publication. [Validation](../../Tests/Runtime/transform-retarget-validation.md) at
> `af189155` passed1430 executions in [manual Action 47659387307](https://github.com/jimlee1972/Nexora/actions/runs/47659387307)(1176regular+254focused),
> zero selected skips/failures/errors. Both clients passed2048actual compressed motor/World replays,
> holds/latest pair/zero-time/no catch-up/retired seeks/collision/root stripping/scales; two-source
> and Tick allocation sweeps/whole-state retry/independent deadlines.1024compiled scenarios7168
> observations match independent vector Hermite/matrix BODY-derivative Lie-Hermite/raw NPS1/full
> palettes/consumed motion/full scaled actual World oracles. All prior proofs/Animation9Foundation-
> only sources/bridge3/eight stripping graphs retained; headless graph only. Ten ZIP/source/recipes/
> jobs/JUnit/logs/SDK/exact proofs/shared compiler identities/418canonical43domain hashes/five source
> controls verified in [receipt](../../Tests/Hardening/transform-retarget-native-acceptance-2026-12-06.json). No local configure/compiler/codegen/native execution
> or SDK/module/dependency/stable C ABI/NPS1/layout change. External serialization required; no
> concurrent atomic-memory promise. SE3/angular physics/graph-cook/GPU/nonLinux/physical/production/
> full V2-M8 and parent remain open.

> **✅ Authored rotation playback — Linux clients accepted:**
> Explicit TickOriented consumes owned None/separate/compressed catalog rotation through selected
> incoming clip intervals/restart/marker entry/events/visual interruption/additive playback. Root
> rotation strips to identity before pose history; explicit yaw translation/motor collision stays
> independent. Style fixed after zero bootstrap until Seek/Reset/Bind; tick fence survives. Holds/
> zero preserve quaternion bits, old selection/clock and no catch-up; nonloop endpoint applies once.
> Staged owner/actor/quaternion/events/palettes/layers may allocate, whole-state retry on refusal.
> [Validation](../../Tests/Runtime/authored-rotation-validation.md) at `9e526538` passed1436
> executions in [manual Action 47662719009](https://github.com/jimlee1972/Nexora/actions/runs/47662719009)(1182regular+254focused), zero selected skips/failures/
> errors.2048actual compressed/separate motor/World replays, loops/endpoint/interruption/clones/
> hold/zero/marker/additive/collision/scales;4096frame bound/unit/style/quota/motor guards/full Bind/
> Tick fault sweeps.1024compiled scenarios9216observations match independent matrix interpolation/
> integer powers/nonidentity origin/raw NPS1/event enumeration/explicit-yaw positions/full palettes/
> actual scaled World. Ten ZIP/source/recipes/jobs/JUnit/logs/SDK/exact proofs/shared compiler
> identities/420canonical45domain hashes/five controls verified in [receipt](../../Tests/Hardening/authored-rotation-native-acceptance-2026-12-06.json). All old
> proofs/Animation9Foundation-only sources/bridge3/eight stripping graphs retained; headless graph
> only. No local configure/compiler/codegen/native execution. C++ clip/frame consumers rebuild;
> stable C ABI/NPS1/Animation math/module graph unchanged. NonLinux oriented/physical/production/
> automatic graph-cook/GPU/full V2-M8 and parent remain open.

> **✅ Oriented typed state playback — Linux clients accepted:**
> Explicit state-machine TickOriented stages actual unit host quaternion with graph/player work;
> only complete success publishes state/residency/cycles/participating triggers/actor/orientation.
> Unit preflight allocates nothing; quota/motor/style/allocation refusal retains whole state/history
> and same-tick retry. Typed priority/ID/exact Int64/minimum residency/normalized exit/marker/AnyState/
> prior completion/hold/zero and explicit yaw/motor/root stripping retain their contracts.
> [Validation](../../Tests/Runtime/state-rotation-validation.md) at `7ac65e5b` passed1442
> executions in [manual Action 47665898177](https://github.com/jimlee1972/Nexora/actions/runs/47665898177)(1188regular+254focused), zero selected skips/failures/
> errors.2048graph-versus-explicit-player compressed/separate motor/World replays/losing triggers/
> self reentry/interruption/clones/additive/collision/scales, full graph/player marker-transition
> allocation sweeps/unit/quota/motor/style/reset-rebind fences.1024compiled scenarios10240observations
> match independent scalar graph decisions/residency/trigger latches and matrix-cycle/raw NPS1/event/
> explicit-yaw motor/full palettes/full actual scaled World oracles. Process zero visual blends;
> native controls cover active interruption/additive history. Ten ZIP/source/recipes/jobs/JUnit/logs/
> SDK/exact proofs/shared compiler identities/422canonical47domain hashes/five controls verified in
> [receipt](../../Tests/Hardening/state-rotation-native-acceptance-2026-12-06.json). All old proofs/Animation9Foundation-only sources/bridge3/eight stripping
> graphs retained; headless graph only. No local configure/compiler/codegen/native execution.
> Legacy signature/public layouts/typed decision-cycle-trigger logic/Animation math/Runtime/existing
> player/module graph/C ABI unchanged. NonLinux oriented-state/physical/production/general graph-cook/
> GPU/full V2-M8 and parent remain open.

> **✅ Transactional character World publication — Linux clients accepted:**
> TickWorld stages oriented graph/player/actor/quaternion, then existing strong World::SetTransforms
> single-root write is the LAST fallible gate before no-throw publication. Preserves exact scale/
> child-local/sibling metadata and actual resolved position; zero/hold can synchronize stale visuals.
> False/late Unloading/allocation retains whole Scene/graph/latches/history/actor/quaternion/tick,
> same-tick retry. No extra graph Clone/World copy/stored borrow; root-only serialized host mapping.
> [Validation](../../Tests/Runtime/state-world-validation.md) at `9a646464` passed1448 executions
> in [manual Action 47670622378](https://github.com/jimlee1972/Nexora/actions/runs/47670622378)(1194regular+254focused), zero selected skips/failures/errors.
> 2048actual motor/Play World/explicit-publication replays/full root-child affine/sentinel/scales/
> scene snapshots/marker-layer-clones-hold-zero/real wall/external velocity; exhaustive allocation
> sweeps witness at least3final World-stage failures after counted graph preparation, whole Scene/
> graph rollback and same-tick retry; late lifecycle/unit-ID-parent-TRS/quota-motor-style/fences.
> 1024compiled scenarios10240observations match independent graph/NPS1/matrix-cycle/event/trigger/
> residency/full palettes/root-child affine including shear/sibling TRS-components/active lifecycle.
> Producer only TickWorld, no separate publisher; process zero visual blends/native active history.
> Ten ZIP/source/recipes/jobs/JUnit/logs/SDK/exact proofs/shared compiler identities/424canonical49domain
> hashes/five controls verified in [receipt](../../Tests/Hardening/state-world-native-acceptance-2026-12-06.json). All old proofs/Animation9Foundation-only
> sources/bridge3/eight stripping graphs retained; headless graph only. No local configure/compiler/
> codegen/native execution. Legacy signatures/layouts/typed core/Runtime writer/player/Animation math/
> modules/C ABI unchanged. Nonroot/nonLinux adapter/physical/production/general graph-cook/GPU/full
> V2-M8 and parent remain open.


> **✅ Hosted CPU animation Runtime — Linux/Windows/macOS models accepted:**
> All six focused Modular/Monolithic profiles passed18existing CPU model/process cases each,
> nine root-rotation/warp/oriented-owner/retarget/authored-state/World producers,108additional
> executions. [Manual validation](https://github.com/jimlee1972/Nexora/actions/runs/47676011714) at `e309b5ed` passed1556(1194regular+362focused),
> zero selected skips/failures/errors. Existing52native/23offline-Metal cases and regular Linux
> allocation sweeps/whole Scene-graph rollback/same-tick retry/eight stripping graphs retained.
> Ten ZIP/source/recipes/jobs/JUnit/raw logs/SDK/new-retained exact proofs/native registry/compiler
> metadata-probe/producer identities/432canonical71domain hashes/five controls verified in
> [receipt](../../Tests/Hardening/cpu-platform-native-acceptance-2026-12-06.json); measured tool identities do not certify a fully pinned compiler toolchain.
> All three diagnostic failures preserved; final corrected head passes. Portable owning optional preparation
> precedes final actor/World gates, then statically nothrow moves/assignment; public APIs/layouts
> retained. Exact existing PR988 GameplayAudio declaration split attributed, original claim open.
> Two unchanged pure hash bodies move to always-built Runtime; Windows DLL keeps Asset Pipeline
> OFF and no resource I/O/new dependency is enabled.
> No local compiled execution. NonLinux allocation faults/nonroot World/physical/production/
> general graph-cook-GPU/full V2-M8 and parent remain open.


> **✅ Monolithic CPU allocation faults — Linux/Windows/macOS accepted:**
> All3host Monolithic profiles passed9existing limit/allocation/whole-state rollback/same-tick
> retry suites each;27new executions. [Manual Action 47678759290](https://github.com/jimlee1972/Nexora/actions/runs/47678759290) at `810bde0f` passed1583
> (1194regular+362focused+27faults), zero selected skips/failures/errors; all old1556cases retained.
> StateWorld requires positive core allocations and at least3final-World failures after graph
> preparation, complete Scene/graph/actor/q/history/tick preservation and same-tick recovery.
> Exact9proof maps/13ZIPs/source-recipes/jobs/JUnit/raw logs/SDK/new-retained proofs/compiler
> metadata/435canonical75domain hashes/five controls verified in [receipt](../../Tests/Hardening/cpu-fault-native-acceptance-2026-12-06.json).
> Engine/fixtures/oracles/warnings/API/layout/module graph unchanged; no local native execution.
> Ordinary global-new paths only; NonLinux Modular/DLL/dylib/all allocator paths/physical/
> production/general graph-cook-GPU/full V2-M8 and parent remain open.

> **✅ Selected Motion Matching root rotation — cloud reference accepted (2026-12-06):**
> Default-OFF compressed root extraction emits only the selected incoming local-right interval; visual
> root rotation is stripped before interrupted history/palettes. Actual oriented character/motor playback
> stages actor/q/clock publication with zero/hold/endpoint-bit preservation and same-tick fault recovery.
> [Validation](../../Tests/MotionMatching/matched-rotation-validation.md) passed 1,604 required executions
> (1,200 regular + 374 focused + 30 Monolithic faults) at `0cb5e90c` in [manual Action 47683816580](https://github.com/jimlee1972/Nexora/actions/runs/47683816580),
> zero selected skips/failures/errors across 13 jobs. Thirteen ZIP/source/recipe/JUnit/registry/log/SDK/compiler
> identities, all exact old/new proofs and 437 canonical hashes (91 selected-rotation inputs) independently
> verified. Independent raw-NPS1/scalar-search/matrix-cycle/full-palette/actual-motor/manual-World process
> checks 11,264 observations; native control replays cover 2,048 scenarios and active transitions. Legacy/default
> mode, stable C ABI, NPS1/NXMF1/source stamps, selection policy and module edges remain; changed C++ config/
> frame/nested owner layouts require rebuilding consumers. See [receipt](../../Tests/Hardening/matched-rotation-native-acceptance-2026-12-06.json).
> DLL/dylib fault interposition, observed oriented feedback, transactional MotionMatching World publication,
> GPU matching, devices/quality/performance and full M8/GFX/parent remain open; overall progress unchanged.

> **✅ Transactional Motion Matching World publication — cloud reference accepted (2026-12-06):**
> Root-only TickWorld stages actual collision-resolved actor position, orientation, playback/history and
> owning outputs, then uses existing World.SetTransforms as the final fallible gate on ready and hold
> paths. Counted exhaustive fault sweeps require positive actual non-World core allocations and at least
> three later World failures per path; scene/owner/actor/q/history/clock/tick rollback and same-tick retry
> passed. Scale, child locals/hierarchy/sentinel/lifecycle and exact descendant affine including shear
> are retained. [Validation](../../Tests/MotionMatching/matched-world-validation.md) passed 1,625 required
> executions (1,206 regular + 386 focused + 33 Monolithic faults) at `666e602a` in [manual Action 47687285152](https://github.com/jimlee1972/Nexora/actions/runs/47687285152),
> zero selected skips/failures/errors in13 jobs. Thirteen ZIP/source/recipe/JUnit/registry/log/SDK/compiler
> identities, all old/new exact proofs and 439 canonical hashes (93 World-publication inputs) independently
> verified. Native controls cover 2,048 scenarios; an actual TickWorld-only independent raw-NPS1/scalar-
> search/matrix-cycle/root-child-affine process checks 1,024 inputs/11,264 observations. Public layouts,
> pure selector/math/Runtime writer, C ABI/packets/source stamps and module graph remain; link a matching
> rebuilt C++ bridge. See [receipt](../../Tests/Hardening/matched-world-native-acceptance-2026-12-06.json).
> Observed oriented feedback, non-root publication, DLL/dylib fault interception, GPU/physical/quality/
> performance/full M8/GFX and parent remain open; overall progress unchanged.

> **✅ Root-neutral oriented Motion Matching observation — cloud reference accepted (2026-12-06):**
> Explicit root-neutral baking and raw-root-validated hierarchical observation now feed actual oriented
> observed character and root World transactions. The preceding visible interval, unit/style/mode guards,
> held query bypass, both tick fences and strong full-state retry remain. All outer visible/owning output
> preparation precedes the final World write. Default legacy NXMF v1/flags0 bytes stay exact; explicit
> v2/flags1 carries the new mode while unknown/malformed pairs/CRC/count/source inputs reject strongly.
> Rebuild C++ consumers for the layout descriptor field; numeric table FNV is not a mode/authentication
> identity. Pure selector/Animation math/Runtime writer/C ABI/NPS1/source stamps/modules remain.
> [Validation](../../Tests/MotionMatching/oriented-observation-validation.md) passed 1,646 required executions
> (1,212 regular + 398 focused + 36 Monolithic faults) at `fd75c391` in [manual Action 47693449727](https://github.com/jimlee1972/Nexora/actions/runs/47693449727),
> zero selected skips/failures/errors in13 jobs. Thirteen ZIP/source/recipe/JUnit/registry/log/SDK/compiler
> identities, all exact old/new proofs and 441 canonical hashes (95 feature/owner inputs) independently
> verified. Native explicit controls cover 2,048 active-blend scenarios; a separate actual observed-TickWorld
> producer checks1,024 inputs/11,264 observations against raw-NPS1/v1-v2-packet CRC-FNV/hierarchical-feature/
> finite-difference/exact-scalar-search/root-matrix/full-palette/World oracles. Ready and held counted
> aggregate sweeps each require positive core allocations and at least three late World faults.
> See [receipt](../../Tests/Hardening/oriented-observation-native-acceptance-2026-12-06.json).
> Non-root/general production/GPU/quality/performance/physical/DLL-dylib interception/full M8/GFX/parent
> remain open; overall progress unchanged.

> **✅ NavMesh follower/World transaction — Linux cloud reference accepted (2026-12-06):**
> Opt-in TickWorld stages existing surface-follower decisions, collision-resolved actor/motor/cursor,
> owning frame and tick before the final strong World.SetTransforms gate. Parentless valid-TRS
> admission precedes allocating work. It retains rotation/scale/full child affine/unrelated scene
> data and all ready/held refusal paths allow complete same-tick retry. Legacy Tick/coordinator,
> AI/Runtime source boundaries, owner/frame layouts, C ABI/NXNM and movement authority remain.
> [Validation](../../Tests/Runtime/navmesh-world-validation.md) passed 1,652 required executions
> (1,218 regular + 398 retained focused + 36 retained Monolithic faults) at `353b8241` in
> [manual Action 47698296235](https://github.com/jimlee1972/Nexora/actions/runs/47698296235), 13 successful selected jobs, zero selected skips/failures/errors.
> All13 ZIP/source/recipe/JUnit/registry/log/SDK/compiler identities, exact old/new proofs and
> 443 canonical hashes (36 navigation-owner inputs) independently verified. Two Linux clients cover
> 2,048 actual-file/Core/physics explicit-publication controls, L-shaped corner/arrival/demand/stale
> holds and counted ready/held allocation sweeps with at least three late World faults per path.
> Separate-process1,024 inputs/10,240 observations check independent scalar floor/wall movement and
> root/child affine matrices, mirrored scale/local/sentinel/hierarchy/components/lifecycle.
> See [receipt](../../Tests/Hardening/navmesh-world-native-acceptance-2026-12-06.json). Retained Windows/macOS CPU-animation/GPU/offlineMetal/fault
> regressions do not certify navigation owner there. Coordinator batch transactions, action/root-motion
> orchestration, physical/non-Linux navigation-owner/production/full V2-M7/GFX/parent remain open.

> **✅ Navigation goals to World roots — Linux cloud reference accepted (2026-12-06):**
> Opt-in UpdateWorld validates complete per-call distinct agent/actor/parentless valid-TRS root
> associations before allocating batch storage, collection or mutation. Existing async goals,
> deny-all-action surfaces, budgets/coalescing/cancellation/omission/failure latches/dispatch order
> remain; each included follower uses accepted TickWorld. Late Rejected preserves that actor/root/
> follower movement state while shared work, other agents and coordinator clock may advance.
> Later-tick retry and ordinary partial-batch exceptions remain explicit; prepared no-request
> single-agent allocation tests are scoped evidence. Legacy input/frame/owner layouts, AI/Runtime/
> Core/follower algorithms, C ABI/NXNM/modules stay. [Validation](../../Tests/Runtime/navigation-goals-world-validation.md)
> passed1,658 required executions (1,224 regular+398 retained focused+36 retained Monolithic faults)
> at `f6fd85be` in [manual Action 47704062129](https://github.com/jimlee1972/Nexora/actions/runs/47704062129),13 successful selected jobs, zero selected
> skips/failures/errors. All13 ZIP/source/recipe/JUnit/registry/log/SDK/compiler identities, every
> exact old/new proof and445canonical hashes (38 goal/World inputs) independently verified.
> Native256two-agent16-frame legacyUpdate/manualWorld controls, actual files/Core/physics/gated
> cancellation,64-agent noalloc admission, prepared ready/held>=3lateWorld faults and two-scene
> partial rejection/later-tick recovery passed both Linux clients. Independent actual-producer
>256inputs/6144observations check scheduling/counters/scalar floor-wall/holds and full2root-child
> affine/local/sentinel/lifecycle. See [receipt](../../Tests/Hardening/navigation-goals-world-native-acceptance-2026-12-06.json).
> Retained other host/GPU/offlineMetal/fault profiles do not certify navigation owner there.
> Physical/non-Linux owner/production/action-rootmotion/batch atomicity/full V2-M7/GFX/parent remain
> open; overall milestone progress unchanged.


## ✅ Owning self-play environment jobs — selected Linux accepted

A new Core-only `SelfPlayEnvironmentJobs` owns one environment and one charged reset/step result
slot. Worker-owned inputs/results retain source epoch/tick, cancellation suppresses late output,
and mutated/failed/cancelled simulations require a newer reset. Independent synchronous controls,
process scalar oracles and a real ONNX policy-job → environment-job loop are registered for the
four Linux regular profiles and passed. No local native execution or physical acceptance is claimed.
See [scope and accepted evidence](../../Tests/AI/self-play-jobs-validation.md).
Distributed training, production deployment and full V2-M7 remain open.

✅ Source `c5797d9baf11098a9c606f0f526436abfcac3749` passed manual run `47710262206`:1,674 cases across13 selected jobs, including all four Linux regular profiles for this API. The [receipt](../../Tests/Hardening/self-play-jobs-native-acceptance-2026-12-06.json) preserves460 canonical hashes/24 domain inputs/five controls and independently verified13 artifacts. Other hosts, production, physical devices and distributed training remain separate gates.


## ✅ Owning asynchronous self-play orchestration — selected Linux accepted

The Core-only coordinator owns a distinct policy and environment job adapter per world, bounds
registered worlds/actual charged jobs/per-host-tick round-robin service, and holds each policy
capture tick until ready before later environment dispatch. Cancel suppresses data while retaining
charges through actual retirement; explicit terminal/truncated/failure states never restart/replay.
A narrow nonblocking policy retirement observation preserves existing epochs/evaluation/layouts.
Ordinary Tick allocation exceptions consume their host tick and may leave earlier work committed;
later-tick recovery is explicit. Synchronous controls, independent process scalar/phase/budget oracles
and real CPU ONNX multi-world loops passed in all four Linux regular profiles.
See [scope and accepted evidence](../../Tests/AI/self-play-orchestration-validation.md).
Physical/non-Linux new API, distributed training, production and full V2-M7 remain open.

✅ Source `b815ea8a57e7b9cd37bc390b775b31b3084d667f` passed manual run `47715332710`:1,690 cases across13 selected jobs. The [receipt](../../Tests/Hardening/self-play-orchestration-native-acceptance-2026-12-06.json) preserves464 canonical hashes/28 domain inputs/five controls, all13 independently verified artifacts and the prior environment-job receipt. The new coordinator is accepted only in four Linux regular profiles; retained other-host scopes, physical devices, distributed training, production and full V2-M7 remain separate gates.


## ✅ Owning self-play experience handoff — selected Linux accepted

Optional recording retains one owning reset/step record per world: exact before observations/applied
common actions/actual resulting frame and rewards, cached policy identity and three logical source
clocks. Unconsumed data pauses its world and terminal retirement. Allocation failures after native
collection retain the result/actions and old snapshot for later-tick delivery without callback replay;
quota failure is explicit. Default OFF flow remains; appended C++ config requires consumer rebuilds.
NXSP v1 adds bounded explicit LE/IEEE framing, whole-packet CRC and allocation-free complete decode
preflight before owning output. It supplies no transport/authentication/session ordering/reward mapping
or trainer. Synchronous/default controls, delayed consumers/counted publication faults, independent
3414-packet phase/scalar/CRC oracle plus decoder goldens/negatives and real CPU ONNX data loops are
passed in four Linux regular profiles. See [scope](../../Tests/AI/self-play-experience-validation.md).
Physical/non-Linux new API, production/distributed training and full V2-M7 remain open.

✅ Source `0416c3d1460ce92f1fc380285b6d6fe7faf55ede` passed manual run `47721889445`:1,706 cases across13 selected jobs. The [receipt](../../Tests/Hardening/self-play-experience-native-acceptance-2026-12-07.json) retains468 canonical hashes/32 domain inputs/five controls, all13 independently verified artifacts and the prior orchestration receipt. The appended C++ config requires rebuilds. New experience/codec acceptance covers only four Linux regular profiles; other hosts, physical devices, production/distributed training, Shipping trainer stripping and full V2-M7 remain separate gates.


## ✅ Explicit self-play episode reuse — selected Linux accepted

Explicit BeginEpisode reuses terminal quiescent worlds only after all owning data is consumed.
Keep world/environment/CPU session identity, publish the exact caller seed and a strictly newer
nonreserved epoch, invalidate old common caches without rewinding host/submission clocks. No
allocation/callback/rebinding occurs at admission; next Tick resets under the existing fair actual
work caps. Defaults remain one-episode; no public data/NXSP/enum/module edge changes. Native repeated
controls, independent6,912-packet process oracle, bounds/cancellation/failure/clock gates and48 real
CPU sessions reused across four episodes passed selected Linux manual acceptance. See [scope](../../Tests/AI/self-play-episodes-validation.md).
Physical/non-Linux new API, production/distributed training and full V2-M7 remain open.

✅ Source `f1f43601eb71d59c5941d6cc59f4d8baca00d8b2` passed manual run `47725709668`:1,722 cases across13 selected jobs. The [receipt](../../Tests/Hardening/self-play-episodes-native-acceptance-2026-12-07.json) preserves470 canonical hashes/34 domain inputs/five controls, all13 independently verified artifacts and the prior experience receipt. Explicit reuse preserves current public data layouts/default behavior/NXSP; new API acceptance covers four Linux regular profiles only. Other hosts, physical devices, production/distributed training, Shipping trainer stripping and full V2-M7 remain separate gates.


## ✅ Episode-boundary self-play policy replacement — selected Linux accepted

The four-argument BeginEpisode consumes a host-prepared owned policy only at a terminal quiescent,
data-consumed boundary. Prepare fallible binding before seed/epoch/PendingReset publication; failure
retains the old usable binding and complete world state. Same ID/version with changed weights must
use new actions and epochs, with later changed identity/version recorded exactly. Keep the existing
retaining API/default/layouts/NXSP/graph unchanged. Native controls, counted Bind allocation faults,
independent6,912-packet process oracle and two actual CPU ONNX weight models passed selected Linux
manual acceptance. See [scope](../../Tests/AI/self-play-policy-validation.md). Physical/non-Linux new API,
production model deployment, distributed training and full V2-M7 remain open.

✅ Source `c0daaf0fd9c9b4b55b611409c08d9f0ff24bdf64` passed manual run `47729426990`:1,738 cases across13 selected jobs. The [receipt](../../Tests/Hardening/self-play-policy-native-acceptance-2026-12-07.json) preserves472 canonical hashes/36 domain inputs/five controls, all13 independently verified artifacts and the prior episode-reuse receipt. New policy replacement is accepted only in four Linux regular profiles; old retaining API/default/layouts/NXSP remain unchanged. Physical/other-host new API, production model deployment, distributed training, Shipping trainer stripping and full V2-M7 remain separate gates.


## ✅ Atomic raw NavMesh tile batches — selected Linux accepted

Explicit ApplyTiles composes up to32 updates/32 resident removals into one bounded final set and
publishes one topology/generation. Structural preflight is nonallocating; geometry/copy/rebuild
failures preserve old residents/portals/catalogs. The streamer cancels affected old/newer work only
after success, retaining charges and unaffected work/clock/history. Native seam relocation,
full-capacity/fault/scheduler/file/lifetime controls and an independent2,048-snapshot triangle-edge
oracle passed selected Linux manual acceptance. See [scope](../../Tests/AI/navmesh-batch-validation.md).
Existing Runtime cell owner batch adoption/content-collision rollout, production/non-Linux new API,
physical devices and full V2-M7 remain open.

✅ Source `4bb379c979ef55ff2bd435c91ef715812e93209a` passed manual run `47736183538`:1,754 cases across13 selected jobs. The [receipt](../../Tests/Hardening/navmesh-batch-native-acceptance-2026-12-07.json) retains482 canonical hashes/27 domain inputs/five controls, all13 independently verified artifacts and the prior policy-replacement receipt. Raw batch acceptance covers four Linux regular profiles only; old APIs/layouts/NXNM/Runtime owner are unchanged. Runtime cell-batch/content-collision rollout, production/other-host new API, physical devices and full V2-M7 remain separate gates.


## Prepared Runtime NavMesh batch adoption — implementation authored, acceptance pending

The optional cell owner now exposes ApplyPreparedTiles for1–32 mapped, selected, exact desired
keys. It preserves pending capacity reservations and publishes one topology/generation; failed
adoption preserves old geometry, gates, failure/cancellation and frame state. Success cancels
affected reads only after commit, retaining original pending charges until ordinary collection.
The host synchronizes actual Runtime residency/pins first and retains collision authority; no
automatic content/collision version transaction is added. See the [contract and authored cases](../../Tests/Runtime/navmesh-prepared-batch-validation.md).
New native tests/full validation remain
NOT RUN pending an explicit manual request; historical raw-batch evidence does not accept this
Runtime API. Coherent content/collision rollout, production/non-Linux new API, physical/target GPU
and full V2-M7/parent remain open; overall milestone progress is unchanged.
