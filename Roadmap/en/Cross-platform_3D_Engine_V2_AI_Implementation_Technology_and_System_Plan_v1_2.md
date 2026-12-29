# Cross-Platform 3D Engine — V2 AI Construction Technology and System Planning

**Document Version: AI Technical Draft v1.2**
**Corresponding Source: Cross-platform_3D_Engine_V2_Complete_Plan_v1_4.md**
**Purpose: AI implementation, Engine Programmer implementation, system decomposition, Code Review, CI Gate.**

> **Progress: 46%** (✅ V2-M0 through ✅ V2-M2 and ✅ V2-M4 through ✅ V2-M6 are accepted; V2-M3 and V2-M7 through V2-M12 remain open. V2-M7 and V2-M8 have in-progress portable foundations but are not yet accepted.)



> **V2 graphics implementation extension (2026-10-16):** Follow the normative [V2 Advanced Graphics Capability Plan](V2_Advanced_Graphics_Capability_Plan.md). Implement V2-GFX-1 → V2-GFX-2 → V2-GFX-3/V2-GFX-4 → V2-GFX-5, with capability queries, pinned shader toolchains, fence-based lifetimes, native execution and fallback evidence. All five gates remain open and additionally gate V2 final acceptance/V2-M12; existing V2-M3 native parity remains required. The historical 46% covers only the original 13 milestones. No new capability is accepted by this planning update.
> **Validated bounded graphics paths (2026-10-17):** ✅ Native tessellation, Enhanced Barriers, MeshTriangle and per-draw VRS have merged with hosted native/fallback evidence; see the focused graphics plan. Node/ray programs remain under validation. All five full gates and physical performance acceptance remain open.

---

# Development Environment and IDE Baseline (Normative)

This project officially adopts:

```text
Primary IDE
→ Visual Studio Code

Build System
→ CMake

Build Executor
→ Ninja preferred

Version Control
→ Git

AI Coding Workflow
→ VS Code workspace + repository-local technical documents + tests
```

Visual Studio IDE:

```text
Optional
```

It is not the authoritative source for project structure or Build settings.

Xcode on Apple platforms:

```text
Platform Toolchain / Signing / Deployment / Device Debug
```

may be used, but VS Code remains the primary working environment for daily Engine / Gameplay programming.

## Separation of IDE and Build System

Formal principle:

```text
VS Code
≠ Build System
```

VS Code is responsible only for:

```text
Editing
Navigation
Debug Launch
Tasks
Terminal
AI Agent Workflow
```

The actual Build Contract is determined by:

```text
CMake
+
CMake Presets
+
Toolchain Files
+
Ninja / Platform Generator
```

Do not place critical Build settings only in:

```text
.vscode/settings.json
.vscode/c_cpp_properties.json
Visual Studio .sln/.vcxproj
Xcode project manual settings
Developer local environment
```

After cloning the repository, CI and new development machines must be able to rebuild without relying on personal IDE settings.

## Repository VS Code Workspace

Recommended at the repository root:

```text
Engine.code-workspace

.vscode/
├─ extensions.json
├─ settings.json
├─ tasks.json
└─ launch.json
```

`c_cpp_properties.json`:

```text
Avoid when clangd + compile_commands.json is sufficient
```

Add it only when required by a specific tool.

## Recommended VS Code Extensions

The repository’s:

```text
.vscode/extensions.json
```

is recommended to list:

```text
clangd
CMake Tools
Zig language support
C/C++ debugger support as needed
Shader / Slang syntax support if available
Git tooling optional
```

Extensions are only recommended dependencies and must not become necessary conditions for Build correctness.

## C++ Code Intelligence

Priority:

```text
clangd
```

Data source:

```text
compile_commands.json
```

CMake must support:

```cmake
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
```

When using MSVC / clang-cl on Windows, a compilation database usable by clangd should still be generated.

Do not extensively maintain include paths manually.

## CMake Presets

The repository must provide:

```text
CMakePresets.json
```

Recommended:

```text
configurePresets
├─ win-debug
├─ win-dev
├─ win-shipping
├─ mac-debug
├─ mac-dev
├─ android-dev
├─ ios-dev
└─ tools-dev
```

Add the following for V2 / V3 as needed:

```text
server
training-headless
build-worker
benchmark
```

Use:

```text
CMakeUserPresets.json
```

to store private developer-local paths and SDK overrides.

`CMakeUserPresets.json`:

```text
.gitignore
```

It must not be used as the source of settings required by CI.

## Windows Toolchain

Primary:

```text
VS Code
+
CMake
+
Ninja
+
MSVC or clang-cl
+
Windows SDK
```

It is acceptable to install only:

```text
Visual Studio Build Tools
```

Use of the Visual Studio IDE is not required.

DX12:

```text
Windows SDK
```

Vulkan uses the SDK or headers / loader package defined by the repository / CI.

## macOS / iOS Toolchain

Primary editing:

```text
VS Code
```

Toolchain:

```text
Apple Clang
Xcode SDK
CMake
Ninja where applicable
```

iOS:

```text
Xcode
→ signing
→ provisioning
→ device deployment
→ platform debugging when needed
```

However, the repository remains authoritative for Engine Source / CMake / Zig / Slang.

Do not manually create core build rules in the Xcode project that are known only to Xcode.

## Android Toolchain

```text
VS Code
+
Android SDK
+
Android NDK
+
CMake
+
Ninja
+
NDK Clang
```

The ABI / API Level / STL / Vulkan capability of the Android build is configured by the CMake Preset / Toolchain.

Do not make Android Studio the only buildable path.

Android Studio may be used for:

```text
Optional platform debugging / packaging inspection
```

## Zig Gameplay Toolchain

Gameplay:

```text
Zig
```

Workflow:

```text
VS Code
↓
Task / CMake integration
↓
zig build / explicit Zig compiler invocation
↓
Stable C ABI artifact
↓
Engine Host load/link
```

The Zig module must not depend on:

```text
Visual Studio project
Xcode manually configured target
Android Studio-only Gradle source layout
```

Mobile Shipping:

```text
Build-time native code only
```

No remote native code download / replacement path may be provided.

## Slang Shader Toolchain

Shader authoring:

```text
VS Code
```

Canonical source:

```text
Slang
```

Compile:

```text
Command-line compiler / Engine shader tool
```

Do not depend on an IDE-specific shader compiler.

Output:

```text
DXIL
SPIR-V
MSL
```

Shader build, reflection, and variant cook must be executable through:

```text
CLI
CI
Headless Tool
```

## VS Code Tasks

`.vscode/tasks.json` is recommended to serve only as a command wrapper.

Standard tasks:

```text
Configure
Build Editor
Build Game
Build Tests
Run Unit Tests
Run Integration Tests
Run Editor
Run Game
Cook Assets
Validate Assets
Build Shaders
Package Development
Package Shipping
Clean
```

V2+ may add:

```text
Build Dedicated Server
Run Network Test
Build HLOD
Run Distributed Worker
```

V3 may add:

```text
Run Determinism Test
Run Training Headless
Run Simulation Worker
Run Distributed Region
```

Tasks must not redefine build logic; they should only invoke repository-owned commands such as:

```text
cmake
ctest
engine commandlet
zig
python tooling
```

## VS Code Launch Profiles

`.vscode/launch.json` is recommended to include:

```text
Engine Editor
Game Client
Unit Test
Tool / Commandlet
```

V2:

```text
Dedicated Server
Client + Server compound
```

V3:

```text
Region Server
Gateway
Training Worker
Simulation Worker
```

Debug launch args must be consistent with the official CLI.

## Command-line First

Any function that:

```text
can only be executed by pressing a button in VS Code
```

is not considered complete.

It must have a CLI for:

```text
configure
build
test
cook
validate
package
```

VS Code is only a UI shortcut.

This is a necessary condition shared by the AI Agent, CI, Build Farm, and Headless Tool.

## Modification Rules for AI Agents in VS Code Projects

AI Agents should prioritize modifying:

```text
Source
CMake
Tests
Schemas
Tool scripts
Repository-owned configuration
```

Avoid:

```text
Generated IDE project
Build output
Cache
Local user settings
CMakeUserPresets.json
.vscode local-only override
```

unless the task itself is VS Code workspace configuration.

When adding a Module, the AI must also check:

```text
CMake target
Public / Private dependency
Feature resolver
Plugin manifest if applicable
Tests
Compile commands
Shipping strip
```

When adding an executable, the AI must add:

```text
CLI
CMake target
Preset / profile integration if needed
Launch task only as convenience
CI coverage
```

## Content Not Committed to the Repository

`.gitignore` must cover at least:

```text
/build
/out
/.cache
/.vs
.vscode local history
CMakeUserPresets.json
platform temporary package output
generated shader cache
DDC local cache
```

However, the following must be committed:

```text
.vscode/extensions.json
.vscode/settings.json
.vscode/tasks.json
.vscode/launch.json
CMakePresets.json
CMake toolchain files
Engine.code-workspace
```

provided that the contents do not contain personal absolute paths, credentials, or secrets.

## Tool Version Pinning

The repository should be able to record or check:

```text
CMake version range
Ninja version range
Compiler family/version
Zig version
Slang version
Python/tooling version where required
Android NDK version
Xcode minimum version
```

CI should report:

```text
Toolchain fingerprint
```

to facilitate reproducing issues for AI / developers.

## Secret / Signing Separation

The following must not be written into:

```text
.vscode
CMakePresets.json
source tree
```

including:

```text
Signing certificate private data
API secret
Store password
Cloud credential
DRM secret
```

They must be supplied through:

```text
OS keychain
CI Secret
Environment injection
Provider-specific secure store
```

## Development Environment Definition of Done

```text
✓ A new cloned repository can complete configure/build using documented commands
✓ VS Code is not a required Build dependency
✓ Visual Studio IDE is not required on Windows
✓ macOS/iOS does not depend on manually modified Xcode projects
✓ Android does not depend on an Android Studio-only build
✓ compile_commands.json is available to clangd
✓ CMakePresets.json can describe official build profiles
✓ VS Code tasks only wrap official CLIs
✓ CI uses the same CMake / toolchain contract as the local environment
✓ The AI Agent does not need to operate a GUI to build / test / cook
```



## V2 Development Environment Extensions

V2 adds the following Presets:

```text
linux-server-dev
linux-server-shipping
network-test
world-build
distributed-worker
benchmark
```

VS Code compound launch may start:

```text
Dedicated Server
+
Client A
+
Client B
```

This is only for Local Development Convenience.

Network CI must not depend on VS Code compound launch.

All V2 Distributed Build / Import Worker / Shader Worker components must be:

```text
CLI executable
```

They cannot be Editor-only in-process tools.

The Remote Device Inspector’s VS Code workflow may have helper tasks:

```text
Deploy
Attach
Start Remote Inspector
```

but the underlying layer must still use official command-line tools / protocols.


---

# Document Purpose

This document is not a product introduction or a high-level conceptual summary.

It is a “construction-grade technical specification + system planning document” for:

```text
Codex / AI Coding Agent
Engine Programmer
Tool Programmer
Technical Lead
Reviewer
CI / Build Engineer
```

## Authority Order

When information conflicts:

```text
1. Architecture Contract of this version’s Master Plan
2. This AI technical construction document
3. ADR / Module Manifest / Schema
4. Code that has passed tests and CI
5. Comments / TODO
```

No AI Agent may independently overturn an upper-level Contract.

## Basic AI Agent Construction Rules

Before starting each task:

```text
Read Scope
↓
Identify Owning Module
↓
Identify Public / Private Boundary
↓
Identify ABI / Thread / Lifetime Contract
↓
Identify Tests / CI Gate
↓
Implement Smallest Complete Slice
↓
Run Tests
↓
Report Files Changed + Risks
```

Prohibited:

```text
✕ Crossing a Module Private Boundary for the sake of rapid completion
✕ Exposing backend native types through the public API
✕ Replacing an existing Handle / ID Contract with raw pointers
✕ Adding unbounded heap allocation to a hot path
✕ Adding an unplanned global singleton
✕ Secretly using wall-clock time as deterministic / fixed tick state
✕ Bypassing RenderGraph to submit official GPU workloads directly
✕ Allowing a Plugin to include Engine private headers
✕ Changing an Optional Feature into a Core Dependency for convenience
✕ Modifying large numbers of files unrelated to the task
```

Each AI task output must include at least:

```text
Implementation Summary
Files Changed
Public API Changes
Serialization / ABI Changes
Threading Impact
Memory Impact
Tests Added / Run
Known Limitations
Follow-up
```

---

# Common Naming and Directory Principles

Recommended repository:

```text
/Engine
  /Core
  /Platform
  /RHI
  /RenderGraph
  /Renderer
  /World
  /Scene
  /Asset
  /Serialization
  /Reflection
  /Input
  /UI
  /Physics
  /Character
  /Navigation
  /AI
  /Animation
  /Audio
  /Media
  /Terrain
  /Vegetation
  /VFX
  /Plugin
  /Editor
  /Tools
  /ThirdParty

/Game
  /Zig
  /Plugins
  /Assets
  /Config

/Tests
  /Unit
  /Integration
  /Golden
  /Performance
  /Soak

/Build
  /CMake
  /Profiles
  /CI
```

Each Runtime Module:

```text
<Module>/
├─ Public/
├─ Private/
├─ Tests/
└─ CMakeLists.txt
```

Rules:

```text
Public/
→ Only stable public contracts may be placed here

Private/
→ backend / implementation / third-party wrapper

Tests/
→ module contract tests
```

---

# Basic C++ / ABI Contract

C++:

```text
C++20
```

Smart pointer rule:

```cpp
template<typename T>
using SharedPtr = std::shared_ptr<T>;
```

Only this ownership alias is permitted.

Prohibited:

```text
UniquePtr alias
WeakPtr alias
```

Non-owning:

```text
T*
T&
Span/View
Handle
ID
```

For Engine / GPU / Entity:

```text
Handle / ResourceID / EntityID / UUID
```

are preferred over shared ownership.

Across a Stable ABI:

```text
Opaque Handle
POD Struct
Span = pointer + count
Versioned Function Table
Explicit Allocator Ownership
Explicit String Encoding = UTF-8
```

Prohibited across the ABI:

```text
STL owning container
std::string
std::function
C++ exception
RTTI object
private class pointer
backend native handle
```

---

# Error Handling

Runtime API principles:

```text
Expected / Result
ErrorCode
Diagnostic Context
```

Do not use:

```text
assert
```

as the sole handling mechanism for recoverable input errors.

Assert is used for:

```text
Programmer Error
Invariant Violation
Impossible Internal State
```

User / Asset / Network / Plugin input errors:

```text
Return Error
Log Structured Diagnostic
Keep Previous Known-good State when applicable
```

---

# Basic Threading Rules

Official threads/services:

```text
Main / Gameplay
Render
Worker Pool
IO Service
Audio Thread
Platform-specific Media / Network services
```

Avoid:

```text
One permanent OS thread per subsystem
```

AI / Nav / Streaming / Asset work should prioritize:

```text
TaskGraph / JobSystem
```

Cross-thread payloads should prioritize:

```text
POD
Handle
Batch
Command Buffer
```

Do not pass mutable object graphs across threads.

---

# Basic Memory Rules

Categories:

```text
Persistent Heap
Pool / Slab
Frame Arena
Job Scratch
Streaming
GPU Upload / Readback
Module Boundary
```

Each large subsystem must have:

```text
Memory Tag
Current
Peak
Allocation Count
Budget
```

Frame memory:

```text
Must not cross Frames
Must not be retained long-term by async jobs
Must not be saved by Plugins
```

---

# Test Hierarchy

Each System must consider at least:

```text
Unit
Contract
Integration
Cross-platform
Serialization Compatibility
Performance
Failure Injection
Soak
```

The CI Gate is an Architecture Contract, not an acceptance item to be added at the end.


---


# V2 Technical Positioning

V2 = **Scale-Up / Production**.

All V2 technologies are built on the V1 Contract.

Do not, for the sake of implementing V2:

```text
Rewrite World/Scene identity
Break the Stable C ABI
Bypass RenderGraph
Turn an Optional Feature into Mandatory
```

---

# V2 Delta Module Graph

Added / strengthened:

```text
Reflection.Clang
DDC.Shared
Build.Distributed
GPUScene
GPUCulling
VirtualTexture
WorldPartitionV2
Network
Online
DedicatedServer
Crowd
AI.Utility
AI.Policy
Animation.Compute
Animation.PoseSearch
Timeline
UI.Advanced
Media.Streaming
LiveOps
RemoteInspector
```

---

# V2 Clang Reflection Generator

Inputs:

```text
C++ Public Reflection Headers
Attributes / Macros
```

Canonical outputs:

```text
TypeDescriptor
PropertyDescriptor
Migration Alias
Replication Metadata
Editor Metadata
```

The Producer may be replaced, but the Consumer Contract does not change.

The Generator must be:

```text
Deterministic
Incremental
Versioned
CI-validatable
```

The Output must not generate unstable IDs based on source file absolute paths.

---

# V2 Content-addressable DDC

Key:

```text
Hash(
  SourceContent
  ImporterID
  ImporterVersion
  Settings
  Dependencies
  PlatformProfile
  CookerRelevantVersion
)
```

L1:

```text
Local DDC
```

L2:

```text
Shared Remote DDC
```

Lookup:

```text
L1
↓ miss
L2
↓ miss
Build
↓
L1
↓ async L2 publish
```

A remote outage must not prevent Local Build.

---

# V2 Import Worker

The Importer may run out-of-process.

IPC:

```text
ImportRequest
Source descriptors
Settings
Dependency descriptors
↓
Worker
↓
Artifact temp
Diagnostics
Dependency list
```

The Coordinator validates:

```text
Hash
Schema
Output type
```

Only then may it publish.

---

# V2 GPUScene

> **V2-M2 implementation status:** Accepted. The Renderer contract now provides stable generational
> slots, categorized deterministic dirty uploads, current/previous transform history, world bounds,
> mesh/material indices, visibility and LOD metadata, fence-safe retirement, and a deterministic CPU
> reference snapshot. Full GPU-driven culling remains V2-M3 scope.

> **V2-M3 implementation status:** In progress. A deterministic CPU reference now covers
> frustum/distance/LOD culling, conservative Hi-Z and invalidation, compaction, classification, and
> indirect-command generation. Portable compute/indirect recording, RenderGraph queue ownership,
> CPU/GPU comparison, and no-readback diagnostics are now covered by contract tests. Native Vulkan
> has a complete compute implementation and a native gate that requires `CompareGPUDrivenResults()` before indirect drawing.
> The Slang-enabled Linux Vulkan test passes on Mesa lavapipe and compares its output against the CPU reference. GitHub Actions run `36609837931` passed the full Linux Development gate, shipping/package evidence, sanitizer, and TSan gates; Linux Vulkan Phase 2 is accepted. DX12/Metal execution and full target-tier parity remain open.

Repository evidence checklist:

- ✅ Deterministic CPU culling, compaction, classification, and indirect-command reference.
- ✅ Portable compute dispatch and indirect draw recording.
- ✅ RenderGraph compute/graphics ownership transitions.
- ✅ CPU/backend comparison and normal-path no-readback diagnostics.
- ✅ Native Vulkan indirect execution in the Linux offscreen gate.
- ✅ Native Vulkan compute-pipeline dispatch and storage-buffer binding/readback acceptance.
- ✅ Linux Vulkan compute implementation and mandatory CPU/GPU comparison through RenderGraph (Mesa lavapipe; `CompareGPUDrivenResults()` and full repository gate pass in CI).
- [ ] DX12/Metal execution and complete target-tier parity.

Core data:

```cpp
struct GPUSceneObject {
    Float3x4 current_transform;
    Float3x4 previous_transform;
    Sphere bounds;
    uint32_t mesh_index;
    uint32_t material_index;
    uint32_t lod_index;
    uint32_t flags;
};
```

The actual layout may be adjusted according to GPU packing, but the semantics are fixed.

Slot:

```text
index + generation
```

destroy:

```text
Retire
↓
Fence-safe reclaim
```

---

# V2 GPU Culling Pipeline

```text
GPUScene
↓
Frustum
↓
Distance
↓
LOD
↓
Hi-Z Occlusion
↓
Visible Compaction
↓
Material / PSO Bin
↓
Indirect Args
↓
Render
```

CPU must not submit every object individually.

The following must be retained for debugging:

```text
CPU Reference Culling
```

It may be used for correctness diffs.

---

# V2 Hi-Z

Source:

```text
Depth
↓
Mip Pyramid
```

Conservative cases:

```text
Camera teleport
Fast camera rotation
New occluder
Large moving object
```

Invalidation / relaxed policy must be provided.

Do not cause objects to flicker out of existence due to aggressive occlusion.

---

# V2 Async Compute

RenderGraph queues:

```text
Graphics
Compute
Copy
```

The Compiler is responsible for:

```text
Queue Assignment
Cross Queue Fence
Ownership
Overlap
```

The Device profile may:

```text
Collapse Compute → Graphics
```

---

# V2 Temporal Upscaler

Interface:

```text
Color
Depth
Velocity
Exposure
ReactiveMask
Jitter
InputResolution
OutputResolution
```

Backend:

```text
Engine TAAU
FSR Plugin
DLSS Plugin
XeSS Plugin
```

Gameplay must not know the vendor.

---

# V2 Virtual Texturing

Terrain first:

```text
Feedback
↓
Resolve
↓
Tile Request
↓
IO
↓
Decode
↓
Physical Cache
↓
Page Table
```

Manager:

```text
Tile Budget
Priority
Residency
Eviction
Upload
```

General material VT is optional.

---

# V2 Adaptive World Partition

**Delivered (V2-M4): ✅** Adaptive quadtree cells, hierarchical CellGroups, 3D volume policies, origin-rebase identity, ready-gated HLOD/impostors, persistent delta reload, occupied-footprint pins, and the changed-region commandlet are covered by Linux tests.

V1 stable grid → V2 adaptive authoring/cook partition.

Still maintain:

```text
Cell Identity
≠ Quadtree Node identity
```

CellKey source:

```text
Scene UUID
Partition Domain
Stable Spatial Key
```

Rebuilding should not unnecessarily replace all IDs.

Character Occupied Cell (see V1 Character streaming boundary) is extended to apply: the Physics Collision Pinned determination is based on the “smallest Adaptive Cell covered by the Character Footprint”; changes to the partition shape do not affect the determination logic.

---

# V2 Origin Rebasing

```text
Global World Position
→ stable

Simulation Origin
→ shiftable

Render Origin
→ camera-relative
```

All subsystems must go through:

```text
WorldCoordinateService
```

Do not independently cache an assumption that the float world origin is permanently unchanged.

---

# V2 Persistent Cell State

```text
Scene Defaults
+
Persistent Delta
↓
Materialized Runtime Cell
```

The Delta stores only persistent gameplay state.

Prohibited:

```text
dump entire runtime memory
```

Delta capture and Collision Unload are two separate matters: while the Cell remains in any Character’s Occupied Cell Set, Persistent Delta may be captured normally, but Physics Collision must remain Pinned, and Runtime Unload must wait until the Character leaves.

---

# V2 Networking Layer

```text
Transport
↓
Connection
↓
Channel
↓
Replication
↓
Prediction / Replay
↓
Game Model
```

Game Rules must not be hard-coded into Net Core.

---

# V2 Transport

Built-in:

```text
UDP-oriented
```

Channel:

```text
Unreliable
UnreliableSequenced
ReliableOrdered
ReliableUnordered
```

Packet:

```text
Protocol
ConnectionID
Sequence
Ack
AckBits
Channel
Payload
```

Required:

```text
MTU
Fragmentation
Reassembly
Rate Control
Timeout
```

Crypto must use a mature library/provider; do not invent primitives.

FRAGMENT END---

# V2 Handshake

```text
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
Auth Hook
↓
Established
```

Mismatch：

```text
Explicit Reject Reason
```

---

# V2 Network Identity

```text
NetworkEntityID
≠ EntityID
≠ UUID
```

Mapping：

```text
NetworkEntityID
→ Local EntityID
```

Client / Server local IDs may be completely different.

---

# V2 Replication

Schema：

```text
Reflected Metadata
↓
Generated Codec
```

Field attributes：

```text
Replicated
OwnerOnly
InitialOnly
Quantized
PredictionState
```

Slow reflection traversal is prohibited on the hot path.

---

# V2 Snapshot

Server：

```text
World
↓
Interest Set
↓
Snapshot
↓
Delta vs Acked Baseline
↓
Packet
```

Client：

```text
Decode
↓
State Buffer
↓
Interpolation / Reconciliation
```

Network tick ≠ render frame。

---

# V2 Interest

Sources：

```text
Player
Camera
Party
Quest
Spectator
Gameplay Rule
```

Filter：

```text
Distance
Zone
Portal
Team
Ownership
Custom
```

Global replication of all entities is not allowed.

---

# V2 Prediction

Input：

```text
InputCommand(Tick)
```

Client：

```text
Predict
Store command
```

Server：

```text
Authoritative Sim
```

Client correction：

```text
Restore authoritative
↓
Replay pending commands
↓
Presentation smoothing
```

Do not assume Jolt cross-platform bitwise determinism.

---

# V2 Dedicated Server

**Delivered (V2-M5): ✅** The renderer-free `NexoraDedicatedServer` target, versioned build-aware handshake, explicit channel semantics, deterministic packet simulation, and connect/disconnect rejection gates are covered by Linux tests.


Profile：

```text
Linux x64
Windows x64 optional
```

Strip：

```text
Renderer
UI
GPU Asset
Audio output
Editor
```

Retain：

```text
World
Physics
Navigation
Gameplay
Network
Data
Persistence Adapter
```

---

# V2 Replay

Chunk：

```text
Header
Build ID
Schema
Initial State
Input / Snapshot / Event
Checkpoint
```

Purpose:

```text
Bug repro
Spectator
Network debug
AI data
Regression
```

---

# V2 Navigation V2

```text
NavMesh Tiles
Region Graph
Portal Graph
Cost Field
Dynamic Obstacle
Crowd
Query Scheduler
```

Long distance：

```text
High-level Route
↓
Local NavMesh Path
```

---

# V2 Query Scheduler

Request：

```text
Priority
Start
Goal
AgentType
CostProfile
Deadline
WorkBudget
```

May span multiple frames.

Do not run synchronous A* for all NPCs in the same frame.

---

# V2 Crowd

Data-oriented：

```text
CrowdAgentPool
```

Output：

```text
Desired Motion
```

Then enter：

```text
CharacterIntent
```

Do not set the transform directly.

---

# V2 Utility AI

```text
Action
├─ Consideration[]
├─ Weight
├─ Curve
└─ Score
```

Evaluate in batches.

Do not allocate a heap-based virtual object for every consideration.

---

# V2 Perception LOD

```text
Near → full
Mid → reduced frequency
Far → coarse/event
Dormant → none
```

Use batched physics queries.

---

# V2 AI Policy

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

```text
ObservationBuffer
↓
IAIPolicy
↓
ActionBuffer
```

Runtime backend：

```text
Native
ONNX optional
```

The Trainer remains in the tool/headless environment.

---

# V2 Animation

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

Compute Skinning：

```text
Bone Matrix
+
Source Vertex
↓
Compute
↓
Skinned Vertex Buffer
```

Suitable for reuse across multiple passes.

GPU Pose：

```text
Clip Data
↓
GPU sample
↓
Pose / Matrix
```

RootMotion / Event remain CPU-authoritative.

Motion Warping：

```text
Animation Root Motion
+
Target
↓
Warp
↓
CharacterMotor
```

---

# V2 Pose Search

Database：

```text
Pose Sample
Feature Vector
Clip / Time Ref
```

Query：

```text
Trajectory Feature
Pose Feature
Tags / Constraints
↓
Search
```

The Builder must be deterministic.

Motion Matching is an optional framework.

---

# V2 Timeline

> **✅ CPU video decoder Linux reference accepted (2026-12-04):** Optional MediaDecoder
> adds real memory-only independent fMP4/H264 software FFmpeg decode into owning RGBA/PTS, bounded
> Core jobs, cancellation/reset/late-ticket guards and existing HTTP/VideoPlayer composition.
> Runtime and MediaStreaming acquire no reverse dependency. The36-module graph retains default-OFF/
> Shipping/headless stripping. Actual B-frame/pixel/PTS/quota/worker/HLS+DASH tests and ten configured
> optional graphs passed at `c9fb3875` in manual Cloud Action `47274392323`: both client link
> modes accepted actual codec/pipeline cases; all four profiles passed configured graphs,48client/23headless per link mode,
> 142 executions without skips/failures/errors. Actual linked FFmpeg versions matched retained SDK receipts. See [contract and validation](../../Tests/MediaDecoder/media-decoder-validation.md).
> Device textures/display/audio, GPU/mobile, production/live/DRM/quality and full V2-M9 remain open.

Asset：

```text
Timeline
├─ Camera Track
├─ Transform
├─ Animation
├─ Audio
├─ Event
├─ Material
├─ UI
└─ Custom
```

Binding：

```text
ObjectBindingID
```

Do not use raw pointers.

Runtime：

```text
Evaluate(Time)
↓
Track Commands
```

Editor Scrub does not need to perform a complete gameplay simulation.

---

# V2 UI Advanced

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

Optional：

```text
Flex
Grid
RichText
StyleSheet
Theme
Accessibility
Surface UI
```

Surface UI：

```text
World Ray
↓
Mesh UV
↓
UIDocument local coordinate
↓
Normal UI hit test
```

---

# V2 Media Streaming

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

```text
Media.Streaming.HLS
Media.Streaming.DASH
```

ABR：

```text
Throughput EWMA
Buffer Level
Decode Capability
Display Need
Thermal
```

Must have：

```text
Hysteresis
Min Hold Time
Safety Margin
```

DRM：

```text
Provider Plugin
```

Capture / Encoder：

```text
Optional
```

---

# V2 LiveOps

Remote：

```text
Bundle Patch
Data Overlay
Localization Pack
Event Config
```

Prohibited：

```text
Remote Native DLL / dylib / executable update
```

Activation：

```text
Download
Verify Signature / Hash
Validate dependency
Build generation
Atomic activate
Rollback possible
```

---

# V2 Distributed Build

Task：

```text
TaskID
Input Hash
Tool Version
Profile
Expected Output Type
```

Worker：

```text
Fetch inputs
Execute hermetic-ish task
Produce artifact
Hash
```

Coordinator：

```text
Verify
Commit
```

Workers must not directly mutate the Asset DB.

---

# V2 Remote Inspector

Transport：

```text
Development-only secure channel
```

Observable：

```text
World
Entity summary
Memory
Streaming
Physics
Audio
Network
GPU
IO
CVars
```

Disabled by default in shipping builds.

---

# V2 AI Construction Rules

For any V2 AI task, first answer：

```text
Does this change V1 Contract?
```

If so：

```text
Must have an ADR + explicit migration
```

If not：

```text
must implement as extension / optional module
```

GPU work：

```text
No direct backend command outside RHI/RenderGraph owner
```

Network：

```text
No EntityID serialization
```

Large World：

```text
No Cell == Bundle assumption
```

---

# V2 Milestone Work Package

## M1 Toolchain

AI can work in parallel on：

```text
Clang Generator
DDC
Import Worker
Commandlet
Scene Externalization
```

However, the Canonical Metadata schema must have a single owner.

## M2-M3 Renderer

Break down into：

```text
GPUScene Storage
GPUScene Upload
Culling
Hi-Z
Compaction
Indirect
Async Queue
Debug Reference
```

Each layer must first have a CPU reference / test vector.

## M5-M6 Network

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

Break down into：

```text
Transport
Handshake
Codec
Snapshot
Interest
Prediction
Replay
```

Do not have a single Agent modify everything at once.

## M10 Distributed Build

Each worker task must have：

```text
Pure-ish input
Explicit version
Hashable output
No hidden project mutation
```

---

# V2 CI Gate

```text
Reflection deterministic
DDC hash stable
Import worker crash isolation
GPUScene stale-handle
GPU culling vs CPU reference
RenderGraph async queue validator
Partition deterministic
Origin rebase
Character streaming boundary under adaptive/3D partition
Network fuzz
Protocol mismatch
Replication schema
Prediction replay
Headless server strip
Crowd budget
Pose database deterministic
Timeline serialization
ABR / media error
Patch rollback
Distributed artifact hash
```

---

# V2 Technical Complete

Must prove：

```text
V1 is not broken
V2 Feature can be disabled independently
GPU-driven has a fallback
Large World build is deterministic
Networking has a failure path
Server has no presentation dependency
Toolchain can run headlessly
Distributed Build is reproducible
LiveOps can roll back
```


---

# V2-M7 Portable Foundation Status

V2-M7 is **in progress**, not accepted. The first portable slice now provides the renderer-free
`NexoraAI` boundary for hierarchical region/node routing, hard-budget navigation query scheduling,
generic influence/cost fields, intent-only crowd output, deterministic Utility AI, relevance-based
perception/decision/navigation LOD with dormancy, a batch `IPolicyRuntime` that emits the shared
`AIAction`, and the synchronous self-play reset/step lifecycle.

The `ai.v2_m7_navigation_crowd_policy` contract queues 5,000 navigation requests with a hard
32-query-per-tick budget and checks 5,000 far-agent phase staggering. The optional
`NexoraAIIntegration` module now projects valid AI `CharacterIntent` locomotion into Runtime's
horizontal motor input without changing either module's dependency direction. A portable
multi-world self-play coordinator adds deterministic world seeds, a per-tick service budget,
round-robin fairness, per-world deferred-policy cache isolation, and failure containment.

✅ The Core JobSystem adapter provides explicit bounded async dispatch, owned topology snapshots,
queued/running cancellation, per-agent coalescing, nonblocking result publication, stale-generation
rejection and worker-failure isolation. `ai.navigation_jobs` checks concurrency/lifetime contracts
and 5,000 requests on four workers with a 32-query budget. See
[acceptance evidence](../../Tests/AI/navigation-jobs-acceptance.md) for validation status. Production
NavMesh streaming, model deployment/GPU inference, and large-scale/distributed training orchestration remain open.

---

# V2-M8 Portable Pose Search Status

> **✅ Warp/Motor Linux reference accepted (2026-12-04):** A new optional
> AnimationIntegration consumer joins actual frozen root windows, CPU pose history and Runtime
> motor/collision authority. Holds freeze time/visible history, strict ticks prevent double motion,
> and explicit Motor rejection preserves clock/actor state. The 32-module graph keeps Animation
> Foundation-only and Runtime independent. Native and eight-profile checks passed at `88e80674`
> in manual Cloud Action `47249388487`: client31/headless16 per link mode, 94 executions with
> zero skips/failures/errors, including flat-floor and supported-step regression. See [validation](../../Tests/Runtime/warped-character-runtime-validation.md).
> Full V2-M8, adaptive/root-rotation/GPU and production graph/cook remain open.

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

---

# V2-M9 through V2-M12 Portable Foundation Status

V2-M9 through V2-M12 now have initial portable/headless foundations without changing their
milestone acceptance state. M9 adds Timeline/Camera Rig, Flex/Grid, localized RichText,
StyleSheet/Theme, accessibility semantics, Surface UI projection, room/portal audio, HLS/DASH
segment contracts, and fully strippable DRM/capture boundaries. M10 adds deterministic
content-addressed artifact/work identities, local-first Shared DDC, transactional patch
verification, generation pin/drain, and data-only remote-content policy. M11 adds a versioned
diagnostics wire schema plus headless Trace ID aggregation and PluginID cost attribution. M12 adds
the five reference-project capability definitions and fast hardening probes for growth,
disconnect/reconnect drain, rollback, corruption, thermal-policy evidence, and disabled-feature
footprint.

✅ M10 now also has an authenticated persistent Shared DDC reference service and leased raw-cook
worker processes. Transactional completion, restart/expiry, stale-result rejection, bounded retries
and cancellation races have [cloud evidence](../../Tools/Production/distributed-cook-acceptance.md).
✅ Fixed CPU merged-mesh and optional Slang compute SPIR-V executors additionally have
[actual independent-worker evidence](../../Tools/Production/production-executors-acceptance.md),
with SDK/platform fingerprints and capability-filtered leases. Full asset/shader profiles,
production hosting and fleet deployment remain open.

Signed LiveOps code and a manual-Action test matrix now cover Ed25519 context/action policy,
transactional durable activation, health-gated forward rollback and persistent pins/drain.
Runtime acceptance is pending an explicit user-requested Action; see
[validation status](../../Tools/Production/signed-liveops-validation.md). This gate remains unmarked.

These foundations are not acceptance substitutes for production media backends, hosted/distributed
build infrastructure, Android/iOS/Desktop/Server remote-tool hosts, complete reference projects,
24h+ soaks, or real mobile thermal evidence. V2-M9, M10, M11, and M12 therefore remain unmarked.

M7 has an additional bounded pre-cooked triangle streaming implementation with real directory
read/decode jobs, shared-edge portals, transactional topology generations and scheduled surface
corridors. Its authored file/lifetime/seam/quota/stale tests await explicit manual Build execution;
see [validation status](../../Tests/AI/navmesh-streaming-validation.md). This production gate remains open.

M11 additionally has mandatory-DTLS reference transport, authenticated endpoint observations,
bounded reassembly/retention and a Linux process sampler. Its authored tests include independent
producer/collector processes; no compiled/runtime check has run pending an explicit manual Action.
See [validation status](../../Tests/Network/remote-diagnostics-validation.md); this gate remains open.

M9 additionally has optional HarfBuzz/FreeType single-run text shaping, bounded owning atlases and
localized Runtime label → Presentation packet integration. Real-font/CPU-consumer and feature-strip
checks have a manual-only Action but have not run; see
[validation status](../../Tests/RuntimeText/runtime-text-validation.md). General paragraph/layout and
target-GPU/device acceptance remain open.

M9 additionally has optional real VOD HTTP transport, restricted HLS/DASH catalogs, measured ABR
and bounded seek-epoch decoder handoff. Independent HTTP/FFmpeg payload checks and manual enabled/
stripped profiles are authored but not executed; see
[validation status](../../Tests/MediaStreaming/media-streaming-validation.md). Codec/audio/device,
live/DRM/general profiles and production acceptance remain open.

M12 now has a prepared Linux headless AI/DTLS continuous-workload harness, actual process metric
sampling and strict source/process/clock/growth evidence validation. Manual smoke/24h/collection
entry points are authored but unexecuted; see
[validation status](../../Tests/Hardening/headless-soak-validation.md). Runner availability and full
reference-project/device/combined-feature acceptance remain open.

The pinned cloud candidate now composes PR831–836, adds actual-file NavMesh-to-authenticated-
diagnostics integration and prepares one manual client/headless Modular/Monolithic acceptance
recipe. PR839 was merged externally, but explicitly requested Build 46892197675 failed before
compilation on source provenance and CI routing. Entry-point repairs await a fresh manual run; see
[candidate status](../../Tests/Hardening/cloud-integration-validation.md). Native tests remain
unexecuted; merging does not satisfy native/24h/production gates.

---


The earlier selected-source Linux 86-case cloud matrix and its full pre-merge Build have passed;
see [the source-bound receipt](../../Tests/Hardening/cloud-native-acceptance-2026-12-03.md).
✅ The later optional AIIntegration cell owner passed both client link modes at `fb26d3b8` in
manual Build 47156396622. Actual Runtime grants, footprint pins and Core jobs drive cooked NavMesh
without changing either core module's dependency direction. Demand-aware path gates, bounded
quota/retirement, stopped-pool refusal and explicit retry passed native cases. The selected matrix
now has 28 client / 16 headless cases per link mode: 88 executions, no skips/failures. See
[new native evidence](../../Tests/Runtime/navmesh-cell-streaming-validation.md). Full M7 remains open.

# Milestone Index


```text
✅ V2-M0  Migration / Baseline
✅ V2-M1  Clang Reflection / DDC / Headless Toolchain
✅ V2-M2  GPUScene
V2-M3  GPU-driven Renderer
V2-M4  Large World V2
✅ V2-M5  Dedicated Server / Transport
✅ V2-M6  Replication / Interest / Prediction / Replay
V2-M7  Navigation / Crowd / AI V2
V2-M8  Animation V2
V2-M9  Timeline / UI V2 / Audio / Media V2
V2-M10 Shared DDC / Distributed Build / LiveOps
V2-M11 Remote Tools / Diagnostics
V2-M12 Hardening / Shipping
```


---

# AI Final Submission Format

When each construction task is completed, report：

```md
# Result

## Summary
What was completed.

## Files Changed
- path
- path

## Architecture Contract
Which existing contracts were followed.

## API / ABI
Whether there were any public API / ABI / schema changes.

## Threading
New job / queue / thread interactions.

## Memory
allocation / ownership / lifetime。

## Serialization
version / migration / compatibility。

## Tests
Tests executed and their results.

## Performance
Whether any hot path / allocation / sync point was added.

## Risks
Remaining risks.

## Next
The next smallest work package.
```

Do not reply only with：

```text
Done
```

Verifiable evidence must be provided.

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
