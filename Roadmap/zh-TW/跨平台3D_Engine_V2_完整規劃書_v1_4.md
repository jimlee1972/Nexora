# 跨平台 3D Engine — V2 完整規劃書

**文件版本：Master Draft v1.4**
**Engine 世代：V2.x — Scale-Up / Production**

> **進度：46%**（✅ V2-M0 至 ✅ V2-M2 與 ✅ V2-M4 至 ✅ V2-M6 已通過 portable repository gate；V2-M3、V2-M7 至 V2-M12 仍待完成。V2-M7 與 V2-M8 已有 portable foundation，但仍屬進行中且尚未驗收。Native target evidence 維持獨立 gate。）

> 本文件為 **V2 Master Plan**，所有 V1 Contract 預設繼承；只有本文件明確標示「V2 supersede」的項目可以改變 V1 行為。
>
> V2 的主題不是重寫引擎，而是把 V1 擴張到 GPU-Driven、Large World V2、Networking / Dedicated Server、進階 AI / Navigation / Animation、Distributed Build、LiveOps 與 Production Tooling。
>
> 本文件末端包含完整 V1 Master Baseline，使此檔可獨立閱讀。


**文件版本：Draft v1.0**  
**對應 Engine 世代：V2.x**  
**基線：V1 / Architecture Completion Baseline 已完成並通過 Gate 後進入**  
**定位：Scale-Up / GPU-Driven / Large World / Networking / Production Tooling**

> **V2 圖形範圍擴充（2026-10-16）：** [V2 進階圖形能力計畫](V2_Advanced_Graphics_Capability_Plan.md) 新增 V2-GFX-1～V2-GFX-5，全部為 V2 最終驗收的待完成 gate：平行命令錄製與 CPU 開銷量測、Tessellation、Enhanced Barriers、DXR 基礎至 DXR 1.2／SER、Mesh Shader、VRS、Sampler Feedback、Work Graphs、SM 6.9 與 SM 6.10 Preview。進階路徑依能力啟用並須驗證 fallback。本計畫對新增項目的規範優先於舊 scope matrix，不代表已交付功能。既有 46% 為原始 6/13 里程碑比例，未計入本次擴充。
> **有界圖形路徑驗收（2026-10-17）：** ✅ 原生 Tessellation、Enhanced Barriers、MeshTriangle 與 Per-draw VRS 已合併，具 Hosted 原生／後備證據，詳見聚焦圖形計畫。Node／Ray Program 驗證中；五個完整 Gate 與實機效能驗收維持開放。

---

# 一、V2 的定位

V1 的目標是：

```text
可以完整製作、Build、Profile、發布一款 3D 遊戲。
```

V2 不重新設計一套新引擎。

V2 的目標是：

```text
在不破壞 V1 核心架構 Contract 的前提下，
把引擎從「可完成一般 3D 遊戲」
提升到：

大型無接縫世界
+
高密度 GPU-driven Rendering
+
多人連線 / Dedicated Server
+
大型團隊內容製作
+
更成熟的 Editor / Build Farm / LiveOps
+
更進階的 AI / Animation / Navigation
```

V2 不是「把所有 Future 功能全部打開」。

V2 仍遵守：

```text
Profile-driven
Platform-aware
Budget-driven
Optional Framework
No hidden expensive path
```

---

# 二、V2 不改變的核心 Contract

下列 V1 Contract 在 V2 繼續成立。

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

不新增：

```text
UniquePtr Alias
WeakPtr Alias
```

Engine / GPU Resource 繼續優先使用：

```text
Handle
ResourceID
EntityID
UUID
```

而不是跨系統 shared ownership。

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

V2 不把這些重新合成一個 God Object。

---

```text
World
≠ Scene
≠ StreamingCell
```

V2 只增加更強的 partition / streaming 能力。

---

```text
Physics Gameplay Truth
→ CPU Authoritative / Jolt
```

V2 不改成 GPU-authoritative gameplay physics。

---

```text
Runtime UI
≠ Editor ImGui
```

Dear ImGui 仍只屬於 Editor / Debug Tool。

---

```text
Shader Source
→ Slang
```

不因 V2 Renderer 增加：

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

GPU-driven / async compute 不允許繞過 RenderGraph 偷送 command。

---

```text
Bundle
→ Data / Asset only

Native Code
→ Never remote-downloaded as content bundle
```

V2 LiveOps 不改變這條安全邊界。

---

# 三、V2 主要目標

V2 分成八個主要方向：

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

# 四、V2 Scope Matrix

符號：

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

V2 新增圖形規劃（全部待完成；驗收依前述 V2-GFX 計畫）：

| Gate | 新增渲染範圍 |
| --- | --- |
| V2-GFX-1 | 平行錄製、能力矩陣、CPU 開銷實測 |
| V2-GFX-2 | Tessellation、Enhanced Barriers |
| V2-GFX-3 | DXR 基礎至 DXR 1.2、可選 SER |
| V2-GFX-4 | Mesh Shader、VRS、Sampler Feedback、Ultimate 覆蓋 |
| V2-GFX-5 | Work Graphs、SM 6.9、SM 6.10 Preview |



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

# 五、V2 Renderer：GPU-Driven Rendering

V1 Renderer 已有：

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

V2 正式把 rendering submission 改為 GPU-driven first。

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

CPU 不再每 frame 對大量 draw item：

```text
for every object
→ visibility check
→ select LOD
→ submit draw
```

CPU 主要工作：

```text
Update dirty GPU scene records
Build high-level view state
Dispatch culling
Submit indirect passes
```

---

# 六、GPU Scene

V2 建立正式：

```text
GPUScene
```

GPUScene 儲存 rendering-relevant compact state：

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

正式規則：

```text
Scene Entity
≠ GPUSceneObject
```

一個 Entity 可產生：

```text
0
1
N
```

個 GPU scene records。

GPUScene 使用 stable runtime slot / generation handle。

Object Destroy：

```text
Mark Retired
↓
Fence-safe reclaim
```

不得立即 reuse GPU-visible slot。

---

# 七、GPU Culling

V2 至少：

```text
GPU Frustum Culling
GPU Distance Culling
GPU LOD Culling
Hi-Z Occlusion
```

Pipeline：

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

Hi-Z：

```text
Previous / Current Depth
↓
Depth Pyramid
↓
Occlusion Test
```

必須處理：

```text
Camera teleport
Fast rotation
Occluder appearance
Large dynamic object
```

以 conservative policy 避免錯誤消失。

---

# 八、Indirect Draw

RHI 對外提供统一 abstraction：

```text
IndirectDrawBuffer
IndirectDrawCount
```

Backend：

```text
DX12
→ ExecuteIndirect

Vulkan
→ DrawIndirect / DrawIndirectCount

Metal
→ Indirect Command Buffer / equivalent capability path
```

不向上層暴露 backend native command signature。

---

# 九、GPU LOD Selection

LOD 不再要求 CPU 每個 instance 決定。

輸入：

```text
Bounds
Projected Screen Size
LOD Threshold
Quality Tier
Performance Bias
```

GPU：

```text
Select LOD
↓
Append to LOD-specific Draw Bin
```

支援：

```text
Object LOD
Vegetation LOD
Skinned Mesh LOD
HLOD transition candidate
```

HLOD 的 residency 決策仍由 Streaming / World Partition 管理。

GPU 只從已 resident representation 中選擇。

---

# 十、Meshlet Pipeline

V2 高階 profile 可加入：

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

重要：

```text
Meshlet Asset
≠ Requires Mesh Shader
```

即使平台沒有 Mesh Shader：

```text
Meshlet visibility result
→ indirect indexed draw
```

因此 Asset Pipeline 可共用。

Mesh Shader 僅：

```text
Capability-dependent optimization
```

不成為 V2 content compatibility 必要條件。

---

# 十一、Async Compute

V2 RenderGraph 增加 queue-aware scheduling：

```text
Graphics Queue
Compute Queue
Copy Queue
```

Candidate：

```text
VFX Simulation
Skinning
Hi-Z
GPU Culling
Some PostProcess
VT Feedback Resolve
```

RenderGraph Compiler 負責：

```text
Queue Assignment
Cross-Queue Dependency
Semaphore / Fence
Resource Ownership
Overlap Analysis
```

不得由 subsystem 自行：

```text
submit compute command
```

繞過 RenderGraph。

若某 GPU 上 async compute 反而變慢：

```text
Quality / Device Profile
→ collapse to graphics queue
```

---

# 十二、Temporal Upscaler Framework

V2 新增：

```text
ITemporalUpscaler
```

輸入：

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

輸出：

```text
Display-resolution Color
```

Built-in 至少提供：

```text
TAAU-like Engine Backend
```

第三方：

```text
FSR / DLSS / XeSS style plugin
```

由 Plugin / License Policy 決定。

Gameplay 不得依賴某個特定 vendor upscaler。

---

# 十三、Virtual Texturing

V1 Terrain 已預留 VT。

V2 正式提供 Terrain Virtual Texturing：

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

V2 第一階段：

```text
Terrain VT
✅
```

General Material Virtual Texturing：

```text
△
```

需先 profile：

- Content size。
- IO pressure。
- Mobile memory。
- Tile border cost。
- Shader sampling overhead。

---

# 十四、HLOD V2

V1 已有 Offline HLOD。

V2 增加：

```text
Multi-tier HLOD
✅ Impostor
Material Atlas
Streaming-aware HLOD
GPU-driven HLOD selection hints
Incremental Distributed Build
```

Hierarchy：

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

V2 HLOD Builder 支援：

```text
Static Mesh Merge
Material Merge
Texture Bake
Impostor
Vegetation Cluster Proxy
Custom Proxy
```

---

# 十五、Large World V2

V2 把 V1 foundation 升級成完整大型世界 runtime。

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

V1 的 Character Terrain Streaming Boundary Contract（Occupied Cell Set → Physics Collision Pinned、`StreamingPending` Ground State）正式延伸適用於 V2 的 Adaptive Quadtree / CellGroup / 3D Volume Partition：不論底層 partition 形狀如何變化，凡是 Character 的 Physical Footprint 覆蓋到的最小 Cell 單位（Adaptive Cell、Octree Leaf 或 Explicit Volume Cell），其 Physics Collision Residency 一律視為 Pinned，判定邏輯不因 partition 從 V1 Stable Fixed Grid 換成 V2 Adaptive/3D 結構而改變。

---

# 十六、Adaptive Quadtree Cell Generation

V1：

```text
Stable Fixed Grid
+
Loose Quadtree Spatial Index
```

V2 可由 cooker 根據 density / content cost 建立 variable resolution partition。

例如：

```text
Dense City
→ small cells

Forest
→ medium cells

Empty Region
→ large cells
```

但仍維持：

```text
QuadtreeNode
≠ Persistent Cell Identity
```

使用：

```text
Stable CellKey
```

由：

```text
Scene UUID
Partition Domain
Logical Region
Stable Spatial Key
```

生成。

Partition rebuild 不應無必要讓所有 Cell identity 重新編號。

---

# 十七、Hierarchical Cell Group

V2 新增：

```text
CellGroup
```

用途：

```text
Streaming
HLOD
Budget
Prefetch
Build Distribution
```

例如：

```text
Region
├─ CellGroup A
│  ├─ Cell 1
│  ├─ Cell 2
│  └─ Cell 3
└─ CellGroup B
```

CellGroup 不是 Scene。

也不是 Bundle。

```text
CellGroup
→ Runtime / Build hierarchy node
```

---

# 十八、3D Volume Partition

V2 正式支援非地表型世界：

```text
High-rise
Space
Underground multi-level
Flying world
```

提供：

```text
VolumePartition
```

V1 fixed XZ grid 不再是唯一 outdoor spatial mode。

可使用：

```text
3D Grid
Loose Octree
Explicit Volume
```

Octree：

```text
△
```

由專案 profile 決定。

---

# 十九、World Origin Rebasing

V1 已使用高精度 World Position foundation。

V2 正式加入：

```text
✅ World Origin Rebasing
```

但它是 runtime optimization，不是 gameplay-visible teleport。

概念：

```text
Global WorldPosition
→ remains stable

Local Simulation Origin
→ shifts

Render Origin
→ camera-relative
```

所有需要 origin shift awareness 的 subsystem：

```text
Physics
Navigation
Particles
Audio
Debug Draw
Editor Runtime Gizmo
```

都透過 World Coordinate Service。

禁止 subsystem 自行保存假設永遠不變的 float world origin。

---

# 二十、Cell Persistent State

V2 把 Save 與 World Partition 深度整合。

```text
Scene Asset
+
Persistent World State
+
Cell Runtime Delta
↓
Runtime Cell
```

例如：

```text
Chest opened
Boss dead
Door destroyed
Resource depleted
NPC moved
```

Persistent Delta 的擷取時機與 Cell 是否可 unload 是兩件事：即使 Cell 已符合 Persistent State 擷取條件，若該 Cell 仍在某 Character 的 Occupied Cell Set 內（見 Character Framework 的 Terrain Streaming Boundary Contract），其 Physics Collision 仍必須維持 Pinned、不得先行卸載；Persistent Delta 可正常擷取存檔，但 Runtime Collision Unload 需等待 Character 離開該 Cell。

Cell unload 前：

```text
Extract Persistent Delta
↓
PersistentWorldState
↓
Unload
```

Reload：

```text
Scene Defaults
+
Persistent Delta
↓
Runtime State
```

不是保存整份 Runtime Memory Snapshot。

---

# 二十一、World Partition Commandlets

大型世界不能要求整個 World 都載進 Editor 才 Build。

V2 提供 headless tools：

```text
WorldPartitionBuild
HLODBuild
NavBuild
ProbeBuild
Validation
CellCook
```

可：

```text
Region-only
Changed-only
Distributed
CI
```

---

# 二十二、Networking Framework

Networking 在 V1 刻意不做。

V2 正式建立，但保持：

```text
Networking
≠ Gameplay Model
```

Engine 提供：

```text
Transport
Connection
Replication
Prediction
Interest
Replay
Server Runtime
```

遊戲定義：

```text
Match Rules
Lobby Rules
Gameplay Commands
Authority Policy
Specific Replicated State
```

---

# 二十三、Transport Layer

正式介面：

```text
INetTransport
```

V2 Built-in realtime transport：

```text
Datagram / UDP-oriented
```

提供 channel：

```text
Unreliable
UnreliableSequenced
ReliableOrdered
ReliableUnordered
```

內部：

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

加密不得自行發明 cryptographic algorithm。

安全層使用成熟 library / platform backend。

---

# 二十四、Connection Handshake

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

Mismatch：

```text
Reject with explicit reason
```

不得讓不同 replication schema 靜默連線。

---

# 二十五、Network Entity Identity

正式：

```text
NetworkEntityID
≠ EntityID
≠ UUID
```

`EntityID`：

```text
Local Runtime Handle
```

`UUID`：

```text
Persistent Authoring Identity
```

`NetworkEntityID`：

```text
Connection / Session Replication Identity
```

Server spawn：

```text
Server Entity
↓
NetworkEntityID
↓
Client Entity Mapping
```

Client EntityID 可完全不同。

---

# 二十六、Replication Schema

利用 canonical reflection metadata codegen：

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

標記：

```text
Replicated
OwnerOnly
InitialOnly
ReliableEvent
Quantized
PredictionState
```

但 reflection metadata 只是 schema source。

Hot path 不使用 slow reflection traversal。

Cook / Codegen：

```text
Metadata
↓
Generated Replication Codec
```

---

# 二十七、Snapshot Replication

Server：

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

Client：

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

Snapshot Tick 與 Render Frame 解耦。

---

# 二十八、Interest Management

直接整合：

```text
World Partition
Spatial Query
Gameplay Relevancy
Network Ownership
```

不是：

```text
replicate all entities to everyone
```

Interest Source：

```text
Player
Camera
Party
Quest
Spectator
Server gameplay rule
```

輸出：

```text
Relevant NetworkEntity Set
```

支援：

```text
Distance
Zone
Portal / Room
Team
Ownership
Custom Filter
```

---

# 二十九、Network Dormancy

遠端物件長時間不改變：

```text
Dormant
```

不持續發 snapshot delta。

Wake：

```text
State Change
Gameplay Event
Interest transition
Explicit Wake
```

Dormancy 與 Scene streaming 分離：

```text
Network Dormant
≠ Cell Unloaded
```

---

# 三十、Client Prediction

Character Framework 直接提供 prediction hook：

```text
InputCommand
↓
CharacterMotor
↓
Predicted State
```

Server：

```text
Same command
↓
Authoritative result
```

Client：

```text
Authoritative State
↓
Compare
↓
Reconcile
↓
Replay pending InputCommands
```

CharacterController collision 結果不要求 bitwise deterministic。

使用：

```text
State Correction
+
Re-simulation
```

而不是假設不同 CPU / platform 浮點完全一致。

---

# 三十一、Rollback Islands

V2 不承諾：

```text
Entire engine deterministic rollback
```

可支援：

```text
Rollback Simulation Island
```

例如：

```text
Fighting combat
Projectile logic
Small deterministic gameplay layer
```

這些 gameplay state 必須：

```text
Explicit Snapshot
Deterministic Tick
Deterministic RNG
No uncontrolled wall-clock input
```

PhysicsWorld 不自動成為 deterministic rollback state。

---

# 三十二、Dedicated Server

V2 正式建立：

```text
Headless Server Build Profile
```

預設目標：

```text
Linux x64
Windows x64 optional
```

Server stripping：

```text
No Renderer
No Runtime UI
No GPU assets
No Editor
Minimal Audio or none
```

保留：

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

# 三十三、Session / Lobby / Matchmaking Boundary

Engine Core 提供：

```text
ISessionService
ILobbyService
IMatchmakingService
```

V2 Built-in：

```text
Local / LAN / Direct Connect reference backend
```

Cloud services：

```text
Steam
EOS
Console service
Custom backend
```

以 Plugin 實作。

不把單一 commercial service 寫死到 Engine Core。

---

# 三十四、Replay Framework V2

Input Replay foundation 升級為：

```text
Gameplay Replay
Network Replay
```

Replay chunk：

```text
Header
Build ID
Schema Version
Initial State
Input / Network Frames
Events
Checkpoints
```

用途：

```text
Bug Reproduction
Spectator
Network Debug
AI Training Data
Regression Test
```

---

# 三十五、Navigation V2

V1：

```text
Recast / Detour
Tile NavMesh
Async Query
Streaming
```

V2：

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

# 三十六、Hierarchical Pathfinding

長距離：

```text
Start
↓
High-level Region / Portal Graph
↓
Target Region
↓
Local NavMesh Path
```

避免：

```text
一次 A* 搜整個大陸 NavMesh
```

High-level node：

```text
NavRegion
Room
World Partition Region
Portal
OffMesh Connection
```

---

# 三十七、Navigation Query Scheduler

Nav query 不允許所有 NPC 任意同步 pathfind。

正式：

```text
NavigationQueryScheduler
```

Request：

```text
Priority
Start
Goal
AgentType
CostProfile
Deadline
MaxWork
```

Frame budget：

```text
Critical
High
Normal
Background
```

可跨 frame 完成。

---

# 三十八、Crowd System

V2 建立：

```text
CrowdAgentPool
```

不建立大量 per-agent heavy object。

功能：

```text
Local Avoidance
Desired Velocity
Neighbor Sampling
Path Corridor
Density / Flow
Separation
```

Crowd output：

```text
Desired Motion
↓
CharacterIntent
↓
CharacterMotor
```

Crowd 不直接改 Character transform。

---

# 三十九、AI Framework V2

V1：

```text
Perception
Blackboard
Behavior Tree
AI LOD
```

V2 增加：

```text
Utility AI
Influence Field
Hierarchical AI
Learned Policy Interface
Self-play Tooling Boundary
```

仍維持：

```text
Engine does not force one decision model
```

---

# 四十、Utility AI

提供 data-oriented scoring framework：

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

Hot path：

```text
Batch Evaluate
```

不強迫每個 Consideration 使用 virtual object。

Editor 可視覺化：

```text
Action
├─ Consideration
├─ Weight
├─ Curve
└─ Runtime Score
```

---

# 四十一、GOAP

GOAP：

```text
△ Optional Module
```

原因：

- 適合特定策略 / 模擬型遊戲。
- 規劃成本與 debug 較重。
- 不應讓所有 AI 專案負擔。

Interface：

```text
WorldState
Action Preconditions
Effects
Cost
Planner
```

可建立在同一 Blackboard / Action execution framework。

---

# 四十二、AI Perception Budget

Perception：

```text
Sight
Hearing
Damage
Area Trigger
Gameplay Signal
```

V2 正式加入：

```text
Perception LOD
```

例如：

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

Physics query 使用 batch API。

---

# 四十三、Influence / Cost Field

大型策略、RPG AI 可使用：

```text
InfluenceField
ThreatField
CoverCostField
HeatMap
```

底層 representation 可為：

```text
Grid
Tile
Sparse Region
```

不綁死 NavMesh polygon。

Navigation 可讀取：

```text
Dynamic Cost Provider
```

---

# 四十四、Learned Policy Interface

建立：

```text
IAIPolicy
```

輸入：

```text
ObservationBuffer
PolicyState
```

輸出：

```text
Action / Intent
```

Engine Core 不知道：

```text
Neural Network
Behavior Tree
Rule Table
```

Policy backend 可以：

```text
Native
ONNX plugin
External trainer bridge
```

---

# 四十五、Self-Play Training Boundary

V2 不在 Shipping Runtime 內放完整 trainer。

正式：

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

支援：

```text
Headless Simulation
Multiple Worlds per Process
Accelerated Simulation Time
Deterministic Seed
Episode Reset
Metrics
Replay Capture
```

Trainer 可使用：

```text
Python
JAX
PyTorch
Other
```

不寫死。

產出的 policy 可轉：

```text
Engine-native data
or
ONNX
```

---

# 四十六、Animation V2

V1 已有：

```text
Animation Graph
State Machine
CPU Pose Evaluation
GPU Vertex Skinning
BAT Crowd Animation
```

V2：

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

# 四十七、Compute Skinning

```text
Bone Matrix Buffer
+
Bind Pose Vertex Buffer
↓
Compute Skinning
↓
Skinned Vertex Buffer
```

適合需要重複使用 skinned vertex 的：

```text
Depth
Shadow
Main
Outline
Motion Vector
```

Runtime 根據：

```text
Pass Count
Vertex Count
GPU Capability
Memory Budget
```

選：

```text
Vertex Skinning
or
Compute Skinning
```

不強制所有角色都 compute。

---

# 四十八、GPU Pose Sampling

大量 NPC：

```text
Animation Clip Data
↓
GPU Sampling
↓
Bone Pose / Skin Matrix
↓
Skinning
```

Gameplay-authoritative：

```text
Root Motion
Animation Event
Hit Window
```

仍由 CPU / Gameplay timing 管理。

不得讓 GPU event readback 成為 gameplay authority。

---

# 四十九、Compressed Pose Storage

V2 可加入：

```text
CompressedTRS
QuantizedTRS
DualQuaternion
```

Canonical runtime interface：

```text
AnimationPoseStorage
```

Consumer 不依賴具體 compression。

平台 profile 可選不同格式。

---

# 五十、Motion Warping

Character animation 可：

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

使用案例：

```text
Vault
Mantle
Execution
Attack alignment
Door interaction
Climb
```

Physics resolve 仍是最終 authority。

---

# 五十一、Inertialization / Sync Group

Animation Graph 增加：

```text
SyncGroup
Marker Sync
Inertial Blend
```

降低：

```text
Long crossfade
Pose popping
Locomotion phase mismatch
```

---

# 五十二、Pose Search / Motion Matching

V2 建立通用：

```text
PoseDatabase
FeatureExtractor
PoseSearch
```

Motion Matching：

```text
△ Optional Framework
```

原因：

- Asset authoring 成本高。
- 不適合每種遊戲。
- Engine 應支援，但不是角色動畫唯一 workflow。

Editor 提供：

```text
Pose DB Builder
Feature Visualization
Query Debug
Trajectory Debug
```

---

# 五十三、Physics V2

CPU Gameplay Truth 保持 Jolt。

V2 強化：

```text
Physics LOD
GPU Cloth
GPU Debris
Deferred Query
Destruction optional
```

---

# 五十四、Physics LOD

距離 / importance：

```text
Near
→ Full Character / RigidBody

Mid
→ Reduced update / simplified collider

Far
→ Sleeping / proxy / no dynamic simulation
```

切換必須由 explicit policy 管理。

不允許隱式讓重要 gameplay body 進入 approximation。

---

# 五十五、GPU Cloth V2

V1 foundation 升級：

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

Gameplay 不依賴 cloth particle result。

Collision proxy 可：

```text
Capsule
Sphere
SDF
Simplified Mesh
```

---

# 五十六、Destruction / Fracture

```text
△ Optional Module
```

Authoring：

```text
Mesh
↓
Fracture Tool
↓
Chunk Graph
↓
Cooked Destruction Asset
```

Runtime：

```text
Gameplay state
→ authoritative coarse destruction

Visual fragments
→ GPU / pooled simulation
```

避免每一塊碎片都成 Scene Entity。

---

# 五十七、Runtime UI V2

V1 UI 已有 Retained Mode、Layout、Input、WorldSpace。

V2 增加：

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

# 五十八、Flex-like Layout

支援：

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

但不照搬完整 CSS runtime。

Engine 定義：

```text
UIFlexStyle
```

Cook 成 compact computed style data。

---

# 五十九、Advanced Grid Layout

支援：

```text
Fixed Track
Auto Track
Fraction Track
Row / Column Span
Gap
```

用於：

```text
Inventory
Skill grid
Settings
Complex panel
```

---

# 六十、RichText

V2：

```text
RichTextElement
```

支援：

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

Parsing 在 content/build 或 cache layer，避免每 frame parse markup。

---

# 六十一、UI StyleSheet / Theme

```text
UIStyleSheet
↓
Selector / StyleClass
↓
Computed Style
```

不追求 full browser CSS。

支援：

```text
Type
Class
State
Theme Variable
```

例如：

```text
.primary-button
.danger
:hover
:disabled
```

Cook / runtime 做快速 style resolution。

---

# 六十二、RenderTexture Surface UI

V1：

```text
WorldSpace Direct Geometry
```

V2 增加：

```text
UIDocument
↓
Offscreen UI Render
↓
RenderTexture
↓
Mesh / Material
```

用途：

```text
Curved Screen
Monitor
Vehicle dashboard
3D terminal
```

Input：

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

# 六十三、Offscreen WebView

```text
△ Platform-dependent
```

架構：

```text
WebView
↓
Offscreen Surface
↓
GPU Texture
↓
Runtime UI / World Mesh
```

若平台原生 WebView 不支援可靠 offscreen capture：

```text
Capability = Unsupported
```

不得用極高成本 CPU screenshot path 假裝正常支援。

---

# 六十四、Accessibility Foundation

V2 Runtime UI 增加：

```text
Semantic Role
Accessible Name
Accessible Value
Focus Order
Text Scale
High Contrast Hook
Reduced Motion Hook
```

平台 adapter 再對接：

```text
iOS Accessibility
Android Accessibility
Desktop accessibility API
```

不要求 V2 一次實作所有平台完整 feature，但 runtime semantic tree 必須存在。

---

# 六十五、Web / Native UI Input V2

持續使用：

```text
InputLayer → UILayer Matrix
```

增加：

```text
Accessibility Focus
Remote Control Focus
Multiple UI User
Surface UI Pointer
```

Native overlay 和 GPU UI 仍必須 single-owner routing。

---

# 六十六、Audio V2

Audio runtime 保留 Backend abstraction。

V2：

```text
Room / Portal Acoustics
HRTF / Spatial Profile
Convolution Reverb
Advanced Occlusion
Audio Authoring Graph V2
Middleware Backend optional
```

---

# 六十七、Room / Portal Acoustics

直接利用 World Room / Portal graph：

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

避免所有聲源每 frame 多次 physics raycast。

Physics raycast 可作：

```text
Near-field refinement
```

---

# 六十八、Audio DSP Graph

提供限定、安全的 authoring graph：

```text
EQ
Filter
Compressor
Limiter
Delay
Reverb Send
Spatializer
```

Runtime audio thread：

```text
No allocation
No lock
No file IO
```

規則保持不變。

---

# 六十九、Cinematic / Timeline Framework

V2 正式新增 V1 尚未建立的完整系統：

```text
Timeline
```

這不是 Animation State Machine。

Timeline 是：

```text
Time-based Multi-System Sequencing
```

---

# 七十、Timeline Asset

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

支援：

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

# 七十一、Timeline Runtime

```text
TimelinePlayer
↓
Evaluate at Time
↓
Track Outputs
↓
Presentation Commands
```

Track 不直接持有 raw engine pointer。

使用：

```text
ObjectBindingID
Entity UUID / Runtime Binding
PropertyID
Resource Handle
```

Editor scrub 不必啟動完整 Gameplay simulation。

---

# 七十二、Camera Rig V2

Camera Framework 增加：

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

Timeline 可驅動 Rig。

Gameplay 也可驅動。

Camera Rig 不硬綁 Timeline。

---

# 七十三、Editor V2

V1 Editor 已可製作遊戲。

V2 目標：

```text
Large Team
Large World
Diffable Content
Headless Automation
Remote Device Workflow
```

---

# 七十四、Clang AST Reflection Generator

V1：

```text
Macro / constexpr producer
```

V2：

```text
Clang AST Header Tool
↓
Canonical Metadata Schema
```

Consumer 不變：

```text
Serialization
Inspector
Prefab
Networking
AI Tool
Property Binding
```

正式：

```text
Producer Changes
Consumer Contract Does Not
```

Tool output deterministic。

CI：

```text
Duplicate TypeID
Duplicate PropertyID
Schema Break
Nondeterministic Output
```

全部 hard fail。

---

# 七十五、Externalized World Entity Files

大型 Scene 不應只是一個巨大 monolithic authoring file。

V2 支援：

```text
Scene Header
+
External Entity Records
```

例如：

```text
Town.scene
Town/Entities/uuid-A.entity
Town/Entities/uuid-B.entity
...
```

用途：

```text
Git merge conflict reduction
Large World partial load
Editor checkout
Incremental cook
```

Runtime cook 後仍轉 compact cell blob。

不讓 shipping runtime 去掃數十萬 authoring entity files。

---

# 七十六、Scene Diff / Merge

V2 Editor 提供 structural diff：

```text
Entity Added / Removed
Component Added / Removed
Property Changed
Hierarchy Change
Reference Change
Prefab Override Change
```

不能只做純文字 diff。

輸出：

```text
Ours
Theirs
Base
```

支援 interactive merge。

---

# 七十七、Prefab Conflict / Rebase UI

Prefab V2 工具：

```text
Prefab Asset Changed
↓
Instance Overrides
↓
Rebase
↓
Conflict Detection
```

UI 顯示：

```text
Base
New Base
Instance Override
Resolved Value
```

對：

```text
Added child
Removed child
Component replacement
Property rename / migration
```

都有明確處理。

---

# 七十八、Editor Commandlet / Headless Mode

Editor executable 或 tool executable 支援：

```text
--headless
--command=<...>
```

Command：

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
```

讓 CI 不依 GUI automation。

---

# 七十九、Remote Device Inspector

Editor 可連：

```text
Android device
iOS device
Desktop build
Dedicated server
```

查看：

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

Shipping build 預設關閉或需要 secure dev entitlement。

---

# 八十、Source Control Provider

Editor 不綁死 Git。

```text
ISourceControlProvider
```

可提供：

```text
Git
Perforce
Custom
None
```

Editor 使用：

```text
Status
Checkout if required
Add
Delete
Move
Diff
History link
```

Git workflow 不要求 checkout。

---

# 八十一、Asset Pipeline V2

V1：

```text
Importer
Cook
Asset DB
Bundle
Streaming
```

V2：

```text
Content-addressable DDC
Shared DDC
Import Worker
Distributed Cook
Incremental Patch
```

---

# 八十二、Content-Addressable DDC

Key：

```text
Source Content Hash
Importer ID
Importer Version
Settings Hash
Platform
Feature Profile
Engine Build / Relevant Cooker Version
```

Value：

```text
Derived Artifact
Metadata
Dependency Hashes
```

同樣 input：

```text
→ same output key
```

---

# 八十三、Shared / Remote DDC

Local：

```text
L1 Local Cache
```

Remote：

```text
L2 Shared DDC
```

流程：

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

Remote DDC 失效：

```text
Build still works locally
```

不能讓網路服務成為開發完全不可用的單點失效。

---

# 八十四、Import Worker Process

高風險 importer：

```text
FBX
Image codec
Third-party converter
```

可在：

```text
ImportWorker
```

獨立 process 執行。

Importer crash：

```text
Editor survives
↓
Import marked failed
↓
Previous valid runtime artifact preserved
```

---

# 八十五、Distributed Build Worker

統一 worker protocol：

```text
Task
Input Hash
Tool Version
Platform Profile
Output Hash
```

Candidate：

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

Worker 不直接修改 Asset DB authoritative state。

Coordinator 驗證 output hash 後 commit。

---

# 八十六、Incremental Patch Build

V2 Content Build：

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

支援：

```text
Add
Replace
Retire
```

不做 native executable hot patch。

---

# 八十七、DataTable V2

V1 Runtime 可用 typed immutable tables。

V2：

```text
.tablebin
Packed Memory Block
Memory Mapping
Data Overlay
LiveOps Layer
```

---

# 八十八、Packed Runtime Table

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

可：

```text
Single / Few allocations
or
Memory-mapped read-only block
```

C++ / Zig view 都不暴露 STL pointer。

---

# 八十九、Data Overlay

Live configuration 可：

```text
Base Table
+
Patch Overlay
↓
Resolved Table Generation
```

仍遵守：

```text
Immutable after finalize
```

更新：

```text
Build N+1
↓
Validate
↓
Atomic Registry Swap
↓
Old Generation remains pinned until refs drain
```

不允許 row 原地 mutate 造成 thread race。

---

# 九十、General Serialization V2

Cooked binary format 升級為：

```text
Relocatable
Versioned
Endian-defined
Pointer-free
```

目標：

```text
Fast load
Memory map where appropriate
Skip unknown optional section
Schema migration at cook/editor
```

Shipping runtime 不承擔任意歷史 authoring format migration。

---

# 九十一、File System / IO V2

增加：

```text
IO Batch
Read Coalescing
Priority Inheritance
Cancellation
Streaming Trace
Optional Direct IO backend
```

Asset Streaming 可提交：

```text
IORequestBatch
```

而非大量微小 read syscall。

---

# 九十二、Package / Plugin V2

Project package system：

```text
Package Manifest
Version
Dependency
Optional Feature
Platform Filter
Editor-only
Runtime
```

Lock：

```text
Project.lock
```

保證 CI 與其他開發機拿相同 plugin / package version。

---

# 九十三、Platform V2

新增正式：

```text
Linux Headless
Linux Desktop △
```

Headless Linux：

```text
✅ V2 Networking / Server required
```

Linux Desktop：

```text
△
```

若產品需求存在則啟用 Vulkan desktop backend。

WebGPU / WASM：

```text
△ R&D
```

不列 V2 release gate。

Console：

```text
△ SDK / business-dependent
```

Engine interface 保持可移植，但不在沒有 SDK 的情況假裝完成。

---

# 九十四、Save / Cloud V2

V1 Save：

```text
Local Slot
Profile
Migration
Atomic Write
Recovery
```

V2：

```text
Cloud Save Adapter
Conflict Metadata
Cross-device Revision
Server-authoritative Boundary
```

Cloud backend 以 plugin。

核心只定義：

```text
Revision
Timestamp
DeviceID
Content Hash
Conflict State
```

Engine 不自動選擇哪份存檔勝出。

Gameplay / Product policy 決定。

---

# 九十五、Localization V2

V1 已完成 locale / ICU foundation。

V2 加：

```text
Remote Localization Pack
DLC Locale Bundle
Localized Voice Pack
Pseudo Localization
Localization Coverage Report
```

CI：

```text
Missing Key
Unused Key
Missing Font Glyph
Placeholder mismatch
Plural form missing
```

---

# 九十六、Profiler / Diagnostics V2

V2 把 profiler 變成跨 process / remote 工具。

```text
Trace Producer
↓
Local Ring
↓
Stream / File
↓
Editor Profiler
```

事件：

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

# 九十七、Unified Trace ID

跨 subsystem 使用：

```text
FrameID
WorldID
EntityID when safe
JobID
AssetID
CellID
NetworkEntityID
```

例如一次卡頓可追：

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

# 九十八、Runtime Developer Console V2

V1 developer console 升級：

```text
Command
CVar
Watch
Remote Command
Role / Permission
```

Remote server build：

```text
Readonly
Developer
Admin
```

權限必須可限制。

Shipping 預設：

```text
disabled
or
authenticated restricted mode
```

---

# 九十九、LiveOps / Remote Content

V2 正式支援：

```text
Remote Content Manifest
DataTable Overlay
Localization Pack
Asset Bundle Patch
Event Configuration
```

仍禁止：

```text
Native DLL / dylib / executable remote content update
```

Gameplay native module 更新仍需正常 App / executable update。

---

# 一百、Feature Flag System

V2 Project Settings 增加：

```text
FeatureFlag
```

類型：

```text
Build-time
Cook-time
Runtime Data-driven
Server-authoritative
```

Feature flag 不應使用任意字串散落 gameplay。

可由 schema / ID 管理。

---

# 一百零一、Security Boundary

V2 因 Network / LiveOps 增加，正式建立：

```text
Untrusted Network Data
Untrusted Remote Content Manifest
Untrusted Web Content
Untrusted Save / User Data
```

所有解析器：

```text
Bounds Checked
Size Limited
Version Checked
No raw pointer serialization
```

Remote manifest 必須：

```text
Signature / Integrity verification
```

具體 cryptographic implementation 採成熟 library，不自行實作 crypto primitive。

---

# 一百零二、Performance Budget V2

每個 Platform Profile 不只 Quality Tier。

新增：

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

Subsystem 可以：

```text
Request
Observe
Degrade
Recover
```

而不是各自硬編碼。

---

# 一百零三、Scalability Governor

V2 可加入：

```text
ScalabilityGovernor
```

輸入：

```text
GPU time
CPU time
Memory Pressure
Thermal
Battery
Frame target
```

輸出：

```text
Dynamic Resolution
Shadow Budget
Vegetation Distance
VFX Budget
Animation LOD
AI LOD
Streaming aggressiveness
```

但：

```text
Gameplay Authority
```

不得被 presentation scalability 任意改變。

---

# 一百零四、Thermal / Mobile V2

Mobile 可根據：

```text
Thermal State
Battery State
Sustained GPU Time
```

進入：

```text
Normal
Warm
Hot
Critical
```

由 Performance Profile 提供 downgrade policy。

避免只靠 FPS 掉了才降設定。

---

# 一百零五、Editor Quality / Device Preview

Editor 可以：

```text
Preview Device Profile
```

例如：

```text
Android Low
Android High
iPhone class
Desktop Mid
Desktop Ultra
```

Preview：

```text
Texture Residency
Shadow
LOD
UI Safe Area
Dynamic Resolution target
Feature Strip
```

不是只改一個 graphics quality dropdown。

---

# 一百零六、V2 Project Migration

V1 Project 升 V2：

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

不直接覆蓋唯一 project copy。

Editor 提供：

```text
Migration Report
```

列出：

```text
Changed Schema
Deprecated Setting
Plugin ABI mismatch
Missing migration
Rebuild required
```

---

# 一百零七、ABI / Plugin Migration

V2 major version 可以更新 internal ABI。

但 Plugin：

```text
Plugin API Version
Engine ABI Hash
Build Configuration
Platform
Architecture
```

握手。

Mismatch：

```text
Reject Load
```

不得 crash 後才發現。

Stable C Gameplay ABI：

```text
保持 versioned compatibility strategy
```

但 major schema 不保證二進位完全不重編。

---


---

# V2 施工 Milestone（Implementation Milestones）

> V2 建立在 **V1 全部 Gate 已通過** 的前提下。  
> V2 不重寫核心；施工重點是先把「Production Metadata / Toolchain」穩定，再往 GPU-Driven、Large World、Networking 與高階 Gameplay Framework 擴張。

## ✅ V2-M0 — V1 → V2 Migration / Production Baseline

> **Repository 狀態：portable gate 已驗收。** `Tools/Migration/ScanV1Project.py` 會稽核 canonical module schema、gameplay ABI、plugin manifest，以及必要的 Development／Shipping profile。穩定的 content fingerprint 同時作為 reference-project snapshot 與 regression-baseline identity；`build.v2_migration_scanner` 證明 deterministic output 與可採取行動的 failure report。Native target performance 仍屬 target-host gate。


施工：

```text
V1 Project Migration Scanner
Plugin / Package ABI Audit
Schema Audit
Build Profile Audit
Performance Baseline
Reference Project Snapshot
```

**Gate：**

```text
✓ V1 Project 不開任何 V2 feature 仍可正常 build
✓ Migration Report 可列出 schema / plugin / rebuild requirements
✓ V1 benchmark 成為 V2 regression baseline
```

---

## ✅ V2-M1 — Clang Reflection / DDC / Headless Toolchain

> **Repository 狀態：portable gate 已驗收。** `Tools/Production/NexoraTool.py` 從 Clang JSON AST
> 產生排序後的 canonical metadata、保存不可變的 content-addressed artifact、以獨立 worker
> process 執行每次 import，並提供適合 CI 的 validate／import／cook commandlet。Versioned external
> entity manifest 與 deterministic structural JSON diff 奠定 scene 基礎；
> `build.v2_production_toolchain` 覆蓋 deterministic output、worker crash、cache reuse 與 headless
> cook path。

先做：

```text
Clang AST Reflection Generator
Canonical Metadata Output
Content-addressable DDC
Import Worker Process
Headless Commandlet
Externalized World Entity Files
Structural Scene Diff foundation
```

原因：後面的 Networking Schema、Distributed Cook、Large World Build 都依賴穩定 metadata 與 headless tool。

**Gate：**

```text
✓ Reflection output deterministic
✓ Import worker crash 不拖垮 Editor
✓ Headless Cook / Validate 可在 CI 跑
✓ DDC same input → same artifact hash
```

---

## ✅ V2-M2 — GPUScene / Render Extraction V2

施工：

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

先不做完整 GPU culling。

**Gate：**

```text
✓ CPU extraction 可穩定更新 GPUScene
✓ Destroy / reuse 不發生 GPU stale slot
✓ CPU reference path 與 GPUScene rendering 可比對
```

已交付證據：`GPUScene` 提供穩定的 generational object slot、分類且 deterministic 的 dirty
upload、current／previous transform、bounds、mesh／material resource index、visibility 與 LOD
metadata，以及 fence-safe retirement。其 deterministic CPU reference snapshot 可在啟用 GPU
culling 前完整比較 identity 與 render data。Contract tests 覆蓋 create、update、destroy／reuse、
stale handle、dirty batch、transform history、fence reclamation 與 reference snapshot。

---

## V2-M3 — GPU-Driven Rendering

目前證據：deterministic CPU reference 已實作 frustum／distance／LOD culling、具明確
invalidation 的 conservative Hi-Z、visible-instance compaction、material／mesh／LOD
classification 與 indirect-command generation。Portable command contract 現已記錄 compute
dispatch 與 indirect drawing、將 backend output 與 CPU reference 比較、追蹤 normal-path
readback diagnostics，並由 RenderGraph 發出明確的 compute／graphics ownership barrier。
Linux Vulkan 現已有完整 frustum／distance／LOD／Hi-Z／compaction／classification／indirect-generation 實作。Slang-enabled RenderGraph 專項測試於 Mesa lavapipe 執行，強制要求 native backend 可用，並在 indirect draw 前將有限輸出與 CPU reference 比對。GitHub Actions run `36609837931` 已通過 Linux Development configure/build/完整 CTest，以及 Linux shipping、package/evidence、sanitizer 與 TSan build-contract job，因此 Linux Vulkan Phase 2 已驗收。Indirect record 已固定為 C++／Slang 共用的 36-byte ABI，並以前四個 word 作為 Vulkan／D3D12／Metal 共通的 non-indexed draw prefix；backend 不得自行重訂。D3D12 execution 現已有本機 Windows target-host comparison record；Metal execution 與完整 target-tier parity 仍待完成。
[V2-M3_GPU_Driven_Native_Execution_Plan.md](V2-M3_GPU_Driven_Native_Execution_Plan.md)
把剩餘工作拆成分階段計畫，並對照原始碼逐一確認了每個 backend 的
`Dispatch`/`DrawIndirect` 覆蓋現況；Phase 1a／1b 與 Linux Vulkan Phase 2 已驗收，D3D12 target 執行已在本機 Windows host 記錄，Metal target 執行仍待完成。

順序：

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

再加入：

```text
Temporal Upscaler Interface
Compute Skinning
Meshlet metadata
```

**Gate：**

- ✅ Portable command path 會將大量 instance 分批，不再由 CPU 逐 object 發出 draw。
- [ ] 在 target host 上證明 native DX12／Vulkan／Metal target-tier parity。
- ✅ Contract diagnostics 驗證 normal portable path 不會執行 GPU readback。
- ✅ Portable contract 中的 queue transition、barrier 與 resource lifetime 由 RenderGraph 擁有。
- ✅ CPU fallback 會對 recorded backend output 進行 deterministic correctness comparison。

已勾選項目代表 repository-level contract 證據。V2-M3 只會在剩餘 native target-host parity
項目通過後驗收；因此該 milestone 仍未勾選，整體進度仍為 46%。

---

## ✅ V2-M4 — Large World V2

Portable implementation 現已交付 deterministic adaptive hierarchy、CellGroup、fixed-grid／explicit 3D volume partition、維持 gameplay absolute identity 的 quantized origin rebase、ready-gated HLOD V2／deterministic impostor、persistent delta materialization，以及支援 changed-region 的 headless partition commandlet。下列 Linux gate 提供 repository acceptance evidence。

施工：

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

**Gate：**

```text
✅ Origin rebase 對 gameplay identity 不可見
✅ Partition build deterministic
✅ HLOD switch 不出現 hole
✅ Persistent cell unload/reload state 正確
✅ Changed region 可 incremental rebuild
✅ Character 跨 Adaptive/3D Partition Cell 邊界不失去 Collision（Occupied Cell Pinned 延伸至 V2 Partition）
```

---

## ✅ V2-M5 — Dedicated Server / Transport Foundation

Portable implementation 現已提供僅設定 renderer-free server closure 的 `linux-headless` preset、caller-owned loopback 與 simulated `INetTransport` pair、portable socket-provider boundary、UDP-oriented datagram、protocol／build handshake rejection、明確 channel semantics，以及 deterministic seeded loss／latency／jitter simulation。Server 擁有 fixed-step scheduling、bounded graceful drain、admission、per-client packet／byte budget、ordered replay capture 與 canonical state hash。Headless acceptance 涵蓋 4,096 筆 malformed corpus、精確 simulation timing、deterministic trace、10,000 次 reconnect／disconnect cycle，以及宣告與 configured-target dependency closure。✅ Linux 原生參考 transport 現已提供非阻塞 IPv4／IPv6 UDP、有上限的可靠 ACK／重送／排序、heartbeat 存活檢查，以及可選 OpenSSL DTLS 1.2 PSK／AES-GCM。獨立程序測試涵蓋真實握手、加密的最大尺寸應用封包與斷線；原生測試另涵蓋遺失／重排、backpressure／重連、身分拒絕、竄改／重播及不可用後端拒絕。詳見[原生驗收證據](../../Tests/Network/native-transport-acceptance.md)。✅ Connection wire v2 新增 nonce pair session 隔離、四階段 challenge admission、冪等重複控制、有上限的重試／期限，以及 entropy 不可用時拒絕連線。Portable、UDP 與 DTLS 測試會拒絕延遲舊 unreliable 封包與控制重播，保留目前 inbox／sequence，並涵蓋重建 Connection 物件。兩端必須同步升級；公開 freshness tag 不取代 DTLS 認證。其他目標平台驗收、host／listener／key provisioning 及 production 物理 prediction 整合仍待完成；此範圍不代表 production deployment 已驗收。

先做：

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

不要一開始就做 Prediction。

**Gate：**

```text
✅ Linux headless server 無 Renderer dependency
✅ Client / Server connect / disconnect 穩定
✅ Loss / latency / jitter simulator 可用
✅ Protocol mismatch clean reject
✅ Malformed handshake 會被拒絕且不接受 user traffic
✅ Seeded simulation trace 在 headless test 中具 deterministic
✅ 10,000 次 reconnect／disconnect cycle 會重設 per-session state
✅ Fixed-step ownership、bounded catch-up、admission、budget 與 graceful drain 具 deterministic
✅ Packet replay capture 與 canonical server state hash 可重複
✅ Portable socket-provider contract 先於 native adapter
```

---

## ✅ V2-M6 — Replication / Interest / Prediction / Replay

> **✅ 角色物理 Prediction Linux 參考實作已驗收（2026-12-04）：** 選配 NetworkIntegration
> 將有界 session 輸入歷史接到真實 Runtime motor、controller 與碰撞狀態校正／重播。嚴格
> server tick／ack 與版本化 command／correction payload 保留交易式發佈。既有 motor 已移除
> 上幀平面解算速度回授，避免行走加速與放開滑行。Network 與 Runtime
> 維持獨立依賴，宣告 graph 增至33模組、無循環。原生 UDP／DTLS 與八組 profile graph／
> stripping 已於 `b02d442f` 的手動 Cloud Action `47255917761` 通過：
> 每種連結模式 client35／headless16，共102次、零跳過／失敗／錯誤；詳見
> [範圍與驗證](../../Tests/Runtime/character-prediction-validation.md)。完整 production 物理、
> 歷史／動態世界 rollback、Jolt、非 Linux／裝置與實機驗收仍未完成。

✅ V2-M6 已完成 portable reference scope：server-authoritative generational identity、含 cross-build hash 的 versioned schema、deterministic snapshot、baseline delta compression、connection-scoped interest、具 per-connection acknowledgement 與 re-entry baseline invalidation 的 dirty-generation dormancy、具序號的 client prediction、會 replay pending input 的 authoritative reconciliation，以及 versioned network replay log。Headless tests 已為 malformed／truncated rejection、baseline expiry、non-global interest、dormant wake-up、connection isolation、測試 latency 下的 deterministic simulation 與 replay reproduction 提供驗收證據。其他原生目標平台驗收、production transport hosting／session 整合與 production physics backend prediction 仍屬獨立 backend／integration gate。

順序：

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

**Gate：**

```text
✅ Client / Server local EntityID 可完全不同
✅ Interest 不會 global replicate
✅ Character prediction 在測試 latency 下可玩
✅ Reconciliation 可 replay pending input
✅ Replay 足以重現 network bug
```

---

## V2-M7 — Navigation / Crowd / AI V2

> **✅ 背景 policy 工作 Linux 參考實作已驗收（2026-12-04）：** Core-only JobPolicyRuntime 擁有同步 provider、
> 有上限的執行中／最新待處理／退役工作，以及不可變觀測快照。取消、嚴格遞增的重設／模型 epoch
> 與有序 agent 檢查會拒絕舊結果；原始觀測 tick 在完成與共用快取重用後仍保留。
> 受控 worker 與實際 CPU ONNX 工作測試已於 `b67594da` 的手動 Cloud Action
> `47267666841` 通過：每種連結模式40 client／21 headless，共122次、零跳過／失敗／錯誤。詳見[契約與驗證](../../Tests/AI/policy-jobs-validation.md)。
> GPU、正式模型佈署、分散式訓練與完整 V2-M7 仍待完成。

> **✅ 實際 CPU ONNX policy Linux 參考實作已驗收（2026-12-04）：** 選配 AIInference 擁有
> 真實 CPU ONNX session、不可變模型／設定身分與經驗證的 dynamic-batch float32 observation／
> score tensor，將有限分數 argmax 接回共用 AIAction。既有 fallback cache 現會比對 agent 順序
> 及 policy ID／版本。AI 仍僅依賴 Core，34模組 graph 保留 renderer-free headless 支援。
> 實際推論／self-play／失敗案例、八組 profile 與缺 SDK 拒絕已於 `27ca7485` 的手動
> Cloud Action `47260908312` 通過：每種連結模式 client38／headless19，共114次、零跳過／失敗／
> 錯誤；四份 SDK 紀錄均符合固定 archive／檔案雜湊。詳見[契約與驗證](../../Tests/AI/onnx-policy-validation.md)。GPU 推論、
> 已訓練策略品質、production 模型佈署與分散式訓練仍未完成。

> **✅ Runtime cell 導航 Linux 參考實作已驗收（2026-12-04）：** 選配 AIIntegration owner 將
> 實際 StreamingManager 核准 residency／occupied pin 接到 cooked tile 的 Core 工作，具備
> occupied／鄰近優先配額、有界卸載、過期路徑拒絕與明確失敗重試。Runtime 與核心 AI
> 未新增反向依賴。兩個 client link mode 的新增案例均於手動 Build 47156396622、來源
> `fb26d3b8` 通過；四組 Linux profile 共 88 次執行，無跳過／失敗（每種 link mode 為
> client28／headless16）。詳見[來源綁定原生證據](../../Tests/Runtime/navmesh-cell-streaming-validation.md)。
> Recast／匯入、動態 revision／障礙與 production V2-M7 gate 仍未結案。

> **✅ 烘焙網格串流 Linux 參考實作已驗收（2026-12-04）：** 有界版本化三角面 Tile、
> 真實目錄／Core 讀取解碼 Job、共邊 Portal、原子拓樸替換／卸載與世代驗證表面路徑，
> 已於上述來源四組 Linux profile 通過 `ai.navmesh_streaming`。案例涵蓋檔案／取消／Worker
> 生命週期、配額、接縫缺口與同大小替換過期；詳見
> [驗收證據](../../Tests/AI/navmesh-streaming-validation.md)。Recast 烘焙、動態障礙與正式
> V2-M7 驗收仍未完成。

> **施工狀態：進行中。** 第一個 portable vertical slice 新增 renderer-free 的 `NexoraAI`
> module，包含 hierarchical region/node routing、hard-budget navigation query scheduler、
> generic influence/cost field、只輸出 `CharacterIntent` 的 local crowd avoidance、
> deterministic Utility AI、支援 far/dormant 的 perception／decision／navigation LOD、
> 與傳統 AI 共用 `AIAction` 的 framework-neutral batch `IPolicyRuntime`，以及同步
> self-play reset/step bridge。`ai.v2_m7_navigation_crowd_policy` contract test 會排入
> 5,000 個 navigation request 並限制每 tick 最多 32 個 query，也會驗證 5,000 個 far
> agent 的 phase staggering。新增的 optional `NexoraAIIntegration` module 可將有效 AI
> `CharacterIntent` locomotion 投影到 Runtime 的水平 motor input，並維持兩模組的依賴邊界。
> ✅ Core JobSystem adapter 已提供有預算上限的非同步導航派送、持有的拓撲快照、
> 排隊／執行中取消，以及呼叫端執行緒的過期／失敗結果發布。`ai.navigation_jobs` 驗證
> 併發／生命週期契約及四個 worker 上的 5,000 筆查詢；驗證狀態見
> [驗收證據](../../Tests/AI/navigation-jobs-acceptance.md)。Production NavMesh streaming
> 與 production 模型佈署／GPU 推論仍待完成。Portable
> multi-world self-play coordinator 現可依 world ID 推導 deterministic seed、限制每 tick 服務
> 數量、輪轉公平排程、隔離各 world 的 deferred-policy cache，並限制環境失敗影響範圍。Production
> training 與 distributed orchestration 仍待完成，
> 因此 V2-M7 尚未驗收。

施工：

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

**Gate：**

```text
✓ Thousands AI 不會同 frame synchronous pathfind
✓ Far AI 可降頻 / dormant
✓ Crowd 輸出 CharacterIntent，不直接改 Transform
✓ Learned Policy 可被同一 Action Interface 消費
```

---

## V2-M8 — Animation V2

> **✅ 原生 Compute Skinning 雲端參考實作已驗收（2026-12-04）：** 選配 GpuSkinning 消費實際
> CharacterPoseRuntime affine palette／四權重網格，將 inverse-transpose 法線打包到共用固定 ABI，
> 透過真實 RHI compute 輸出自有緩衝區並保留完成 fence。Vulkan／DX12／Metal 加入有界 artifact／
> buffer 接單；validation 不模擬 GPU。Animation 維持僅依賴 Foundation，root-motion 權限不移至
> GPU。39 模組圖保留預設 OFF／Shipping／headless 移除；一般雲端174次及 Linux／Windows 原生
> 軟體執行、macOS C++／離線 Metal 的聚焦28次矩陣，已於 `211065da` 的手動 Action `47293750627`
> 通過，共202次、零選定案例跳過／失敗／錯誤。四組實際執行原生軟體 compute；macOS 兩組
> 通過真正 Apple Metal 離線編譯。詳見
> [契約與驗證](../../Tests/GpuSkinning/gpu-skinning-validation.md)。Metal 裝置執行、實體品質／效能、
> GPU pose sampling、一般繪製／editor／cook／plugin 整合與完整 V2-M8／GFX 仍待完成。

> **✅ CPU Motion Matching Linux 參考實作已驗收（2026-12-04）：** 選配 MotionMatching
> 擁有 canonical PoseSearch 資料、壓縮 clip／root track 與 CharacterPoseRuntime。明確的搜尋頻率／
> 停留／改善門檻／tag 政策選擇播放；中斷慣性修正輸出 in-place CPU palette，獨立 clip-space
> 區間維持 gameplay root 權限。Tick／generation 與失敗／重設交易保護避免重播或部分發佈。
> 35 模組圖保留兩個 Foundation-only 邊界與 Runtime 獨立性；原生選姿／歷史／root／motor
> 已於 `43180c58` 的手動 Cloud Action `47270731272` 通過兩種 client 連結模式；
> 十組選配圖檢查通過全部四組，每種連結模式 client44／headless22，共132次、零跳過／失敗／錯誤。詳見[契約與驗證](../../Tests/MotionMatching/motion-matching-validation.md)。
> GPU、正式 cook／streaming／event 接線、移動品質與完整 Motion Matching／V2-M8 仍待完成。

> **✅ 固定 warp／Motor Linux 參考實作已驗收（2026-12-04）：** 選配 AnimationIntegration 擁有
> 固定平移視窗、CPU 姿態歷史與 root-authority motor。嚴格 tick 身分、零時間 bootstrap／seek、
> StreamingPending 凍結／恢復與碰撞誤差回報保留實際位移權威。Motor 新增明確拒絕入口，
> 避免無效數值仍推進動畫時鐘。Animation 仍僅依賴 Foundation，Runtime 未新增反向依賴。
> 原生案例與八組 profile graph／stripping 已於 `88e80674` 的手動 Cloud Action `47249388487`
> 通過：每種連結模式 client31／headless16，共94次、零跳過／失敗／錯誤。平地與台階支撐
> 探測保持正確接地，32模組 graph 無循環。詳見
> [契約與驗證](../../Tests/Runtime/warped-character-runtime-validation.md)。
> 完整 V2-M8、自適應／旋轉／GPU warping 與 production graph／event／cook 仍未結案。

> **選定 Linux CPU root 平移／視窗原生驗收（2026-12-03）：** ✅ `RootTranslationTrack`
> 與 `RootTranslationWarp` 已在 main `6401bd55` 的 Modular／Monolithic client profile 通過
> 真實角色 consumer 原生案例。四組矩陣共通過 86 次選定測試，無 skip／失敗；詳見
> [驗收範圍](../../Tests/Animation/root-translation-validation.md)。旋轉軌跡／動態 warping、
> 碰撞回饋、壓縮 clip-root 擷取、production graph／event／cook、GPU 與完整 V2-M8 仍未結案。

> **CPU 角色姿態 consumer（2026-12-02）：** ✅ `CharacterPoseRuntime` 將完整 TRS
> 取樣接到可見姿態歷史、殘差速度、中斷／重設政策與 CPU hierarchy／inverse-bind palette。
> 明確連結 Runtime 的參考流程將壓縮同步 Idle／Walk／Run 姿態接到 skinning palette 與
> authored-root-motion motor，包含固定輸入重播與瞬移／重新啟用測試。
> 詳見[驗收證據](../../Tests/Animation/character-runtime-acceptance.md)。Clip root curve 擷取、
> production state／event／cook 整合、motion warping 與 GPU gate 仍待完成。
> V2-M8 與 V2 整體進度維持不變。

> **Portable 慣性 TRS blend 切片（2026-10-08）：** ✅ `InertialPoseBlend` 持有 local
> translation、principal rotation-vector 與 log-scale offset，接受 caller 提供的殘差速度。
> Quintic correction 保留初始殘差位置／速度，並在有限期限歸零位置／速度／加速度。
> 更新失敗保留時間；可直接消費 synchronized compressed TRS graph 輸出。
> `animation.v2_m8_inertial_pose_blend` 驗證初始速度、密集獨立多項式參考、rotation、移動 target、
> graph 串接、期限、溢位拒絕及容量。詳見[驗收證據](../../Tests/Animation/inertial-blend-acceptance.md)。
> Production state／event 整合、clip root-motion 擷取、motion warping、GPU 及 authoring gate 仍待完成。
> V2-M8 保持未完成；V2 整體進度維持 46%。

> **Portable 同步 TRS graph 切片（2026-10-08）：** ✅ `SynchronizedPoseGraph`
> 將持有的 QuantizedTRS clip 接到 marker clock，產生正規化加權的 local TRS 混合姿態。
> 每個 joint 的 rotation 對齊 leader hemisphere；local retargeter 可直接消費完整結果。
> 驗證 skeleton identity、joint count、總 sample 預算與失敗時狀態保留。
> `animation.v2_m8_synchronized_trs_graph` 覆蓋 marker 驅動取樣、ownership/order、leader、rotation、
> pause、數值極端、容量及 retarget 串接。詳見[驗收證據](../../Tests/Animation/pose-graph-acceptance.md)。
> 此切片為 portable visual blend graph；Production event／clip-root-motion adapter、marker authoring、
> motion warping 與 GPU gate 仍待完成。V2-M8 保持未完成；V2 整體進度維持 46%。

> **Portable marker synchronization 切片（2026-10-08）：** ✅ `NexoraAnimation` 的 `SyncGroup`
> 提供有上限的 looping clock、deterministic weight leader、相容具名 cyclic marker 對齊，
> 並在 marker layout 不相容時退回 normalized phase。權重改變保留同步時鐘；無效更新保留狀態。
> `animation.v2_m8_marker_sync` 驗證領導權、marker wrap、fallback、容量與數值極端；
> `build.animation_profiles` 驗證停用時剝除所有 Animation source。`AnimationGraph::Synchronize` 提供
> visual seek，不將 seek 位移發布為 root motion，由 `runtime.v1_m9_presentation` 驗證。
> Marker authoring、production state／event 整合、clip root-motion 擷取、motion warping 與 GPU gate 仍待完成。
> V2-M8 仍進行中；V2 整體進度維持 46%。

> **Portable 壓縮姿態／local retarget 切片（2026-10-07）：** ✅ `NexoraAnimation`
> 新增版本化 little-endian QuantizedTRS 儲存、具容量限制的 transactional load/build、
> quaternion canonicalization、fractional-frame sampling 與驗證階層對應的 local bind-space retarget。
> `animation.v2_m8_pose_storage_retarget` 驗證 8,192 筆姿態、損壞資料、數值極值、move 安全及
> retarget 拒絕行為；`build.animation_profiles` 檢查六種 profile 的啟用／剝除 target 與 source graph。
> 詳見[模組 contract](../../Engine/Animation/README.md)與[驗收證據](../../Tests/Animation/acceptance.md)。
> GPU 執行、motion warping、inertial history adapter、sync group authoring/Runtime adapter、改變拓樸的 retarget 與 editor/cook 整合仍待完成。
> V2-M8 仍進行中；V2 整體進度維持 46%。

> **Portable Pose Search 切片（2026-10-07）：** ✅ `NexoraPoseSearch` 提供只依賴
> Foundation 的 optional feature extractor、deterministic weighted pose database builder、
> canonical fingerprint、clip/time reference 與精確 tag-constrained search。輸入順序與 signed
> zero 不影響產物；無效重建會保留舊資料庫。`animation.v2_m8_pose_search` 以 65,536 筆資料
> 比對獨立 reference；`build.pose_search_profiles` 驗證六種 profile 的啟用／停用 target 與
> source graph。Translation-only Pose Search feature 不代表 motion warping、
> inertialization、sync group、GPU execution、editor tooling 或 Motion Matching 已驗收。
> V2-M8 仍進行中；V2 整體進度維持 46%。

施工：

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

**Gate：**

```text
✓ Compute / Vertex Skinning 可 profile-driven 選擇
✓ GPU crowd animation 不成為 gameplay event authority
✓ Motion Warping 最終仍經 CharacterMotor / Controller resolve
✅ Portable Pose Search database 可重建且 deterministic（GPU／editor gate 仍待完成）
```

---

## V2-M9 — Timeline / UI V2 / Audio / Media V2

> **✅ Presentation 音訊播放 Linux 參考實作已驗收（2026-12-04）：** 選配 AudioPlayback 將實際
> AudioEngine 事件駐留接到既有 GameplayAudio PCM／WAV 混音與輸出，串接命名 gain、循環／暫停／
> 停止／自然完成與 RoomAudioGraph 衰減快照。Master 事件只乘一次 Master；失敗已消耗區塊仍回收
> 完成聲部，reopen 不重播。有界聲部／bus／PCM 世代與私有邏輯／混音 ID 沿用既有 C／Zig／裝置
> adapter。38 模組圖保留預設 OFF／Presentation-OFF／Shipping／headless 移除；實際 CPU 樣本／
> 生命週期／混音／駐留／presentation 已於 `debffdbd` 的手動 Cloud Action `47282805815` 通過兩種 client
> 連結模式；九組選配圖通過全部四組，每種連結模式 client59／headless25，共168次、零跳過／失敗／錯誤。
> 提交計數只作診斷，不充當裝置／A-V
> 時鐘。詳見[契約與驗證](../../Tests/AudioPlayback/audio-playback-validation.md)。實體聲音／驅動、
> DSP／HRTF、串流 codec、正式品質與完整 V2-M9 仍待完成。

> **✅ Runtime 段落排版 Linux 參考實作已驗收（2026-12-04）：** 選配 RuntimeTextLayout 使用
> 實際 ICU 段落／逐行 bidi、grapheme-safe script-run 字型回退、greedy Unicode 換行、對齊、
> 原始 byte shaped-cluster caret 與自有多 texture UiDrawData。共用非 raster 原生 shaping 與
> 文件 clip／密度準備沿用既有 RuntimeText 路徑；Runtime／RuntimeText 未增加反向 ICU／layout
> 相依。37 模組圖保留預設 OFF／Shipping／headless 移除；真實字型 bidi／wrap／caret、獨立
> CPU packet／本地化已於 `23afae99` 的手動 Cloud Action `47280017991` 通過兩種 client
> 連結模式；十組選配圖通過全部四組，每種連結模式 client51／headless24，共150次、零跳過／失敗／錯誤。
> 實際連結 ICU 版本符合保留的 SDK／字型紀錄。
> 詳見[契約與驗證](../../Tests/RuntimeTextLayout/paragraph-validation.md)。GPU／顯示／行動平台、
> 進階控制字／script／style／metric／編輯、正式品質與完整 V2-M9 仍待完成。

> **✅ CPU 影片解碼 Linux 參考實作已驗收（2026-12-04）：** 選配 MediaDecoder 以實際 FFmpeg
> 軟體後端，從純記憶體獨立 fMP4／H264 解碼自有 RGBA／PTS，並提供有上限的 Core 工作、
> 取消／重設／晚到 ticket 保護與既有 HTTP／VideoPlayer 接線。Runtime／MediaStreaming
> 未新增反向依賴；36 模組圖保留預設 OFF／Shipping／headless 移除。實際 B-frame／像素／
> PTS／quota／worker／HLS＋DASH 已於 `c9fb3875` 的手動 Cloud Action `47274392323` 通過兩種 client
> 連結模式；十組選配圖通過全部四組，每種連結模式 client48／headless23，共142次、零跳過／失敗／錯誤。
> 實際連結 FFmpeg 版本符合保留的 SDK 紀錄。
> 詳見[契約與驗證](../../Tests/MediaDecoder/media-decoder-validation.md)。裝置 texture／顯示／音訊、
> GPU／行動平台、正式 live／DRM／品質與完整 V2-M9 仍待完成。

> **✅ Runtime 文字 Linux 參考實作已驗收（2026-12-04）：** 選配 RuntimeText 的實際
> HarfBuzz／FreeType 明確單一 run shaping、有界 RGBA 字集貼圖、本地化文件封包與 CPU
> consumer 已於 `c9fb3875` 的手動 Cloud Action `47274392323` 通過兩種 client 連結模式。
> 142 次矩陣零跳過／失敗／錯誤；詳見[來源綁定驗收](../../Tests/RuntimeText/runtime-text-validation.md)。
> ✅ 選配 RuntimeTextLayout 已驗收有上限的 CPU 段落 bidi／script／字型回退、換行與 cluster-caret
> 對映（見上方150次來源綁定紀錄）；豐富樣式／排版／編輯、GPU／顯示／行動平台與完整 V2-M9 仍待完成。

> **✅ VOD 傳輸 Linux 參考實作已驗收（2026-12-04）：** 選配 MediaStreaming 的實際 curl
> HLS fMP4／靜態 DASH catalog、實測 ABR、Core 工作與有界 seek 世代 VideoPlayer 交接，
> 已於上述來源通過兩種 client 模式的 policy 與獨立 HTTP／FFmpeg／ffprobe 案例。
> 詳見[來源綁定驗收](../../Tests/MediaStreaming/media-streaming-validation.md)。實際獨立 H264 CPU
> 解碼另有上方限定範圍驗收；裝置 texture／音訊、live／DRM／一般格式、正式品質／SLO 與完整 V2-M9 仍待完成。

> **Portable foundation 進行中（2026-09-27）：** `PresentationV2` 已提供可 deterministic
> scrub／seek 的 Timeline data model、priority Camera Rig、Flex／Grid layout、沿用既有
> `LocalizationTable` 的 RichText、StyleSheet／Theme resolution、accessibility semantics、
> world ray → UV → UI 投影、room／portal audio routing，以及維持 V1 `VideoPlayer`
> decoded-frame contract 的 HLS／DASH segment layer。DRM 與 capture／encoder boundary
> 均為 compile-time optional 且預設關閉。Production shaping／rendering、device audio、
> production streaming transport／ABR、DRM 實作與 capture codec 仍待完成，因此 V2-M9 尚未驗收。

施工：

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

**Gate：**

```text
✓ Timeline 可 scrub / seek
✓ Surface UI world ray → UV → UI hit 正確
✓ RichText 走既有 shaping / localization
✓ Media Streaming 不改壞 V1 local VideoPlayer contract
✓ DRM / Capture / Encoder 可完全 strip
```

---

## V2-M10 — Shared DDC / Distributed Build / LiveOps

> **Portable foundation 進行中（2026-09-27）：** production commandlet 現已定義
> content-addressed artifact、shader／HLOD／cook deterministic derivation／work ID、
> local-first Shared DDC fallback、transactional patch verification、generation pin／drain、
> data-only overlay／localization pack，以及依副檔名與 binary magic 拒絕 native executable。
> `build.v2_production_toolchain` 涵蓋這些 headless contract。✅ Shared DDC 參考服務現已新增
> bearer 認證 HTTP、具 quota 的交易式持久化不可變儲存、驗證後 remote fill，以及實際 import／cook
> 命令整合。`build.shared_ddc_service` 涵蓋獨立程序、並行衝突／去重、重啟與離線 fallback；詳見
> [驗收證據](../../Tools/Production/shared-ddc-acceptance.md)。Numeric loopback 以外的遠端 client
> 必須使用 HTTPS。✅ Raw cook coordinator 現可接收 deterministic job，將有上限的租約 attempt
> 交給獨立 worker，拒絕過期／已取消結果，並在同一筆持久化交易中發布產物與完成狀態。
> `build.distributed_cook_workers` 涵蓋重啟／崩潰、逾時、並行接單與取消競態；詳見
> [Worker 證據](../../Tools/Production/distributed-cook-acceptance.md)。✅ 固定 executor 現可透過
> 獨立 worker 產生實際 CPU merged-mesh 幾何與可選 Slang compute SPIR-V，並使用 source／SDK／
> platform 指紋與 capability 篩選租約。幾何會保留 inverse-transpose 法線、鏡像繞序與材質群組；
> 詳見[Executor 證據](../../Tools/Production/production-executors-acceptance.md)。完整 asset／shader
> profile、engine ingestion、worker fleet／hosted availability、保留紀錄管理、簽章與 production rollout
> 仍待完成，因此 V2-M10 尚未驗收。
>
> Signed LiveOps 程式碼現已加入，但待使用者明確要求的手動驗收：domain／context 綁定 Ed25519
> manifest、不可變 trusted-key action、交易式持久化世代啟用、明確健康確認後的向前回滾、持久化
> pin／drain 與有上限的內容／snapshot 接單。測試矩陣已撰寫、尚未執行；詳見
> [驗證狀態](../../Tools/Production/signed-liveops-validation.md)。簽章／rollout gate 在取得執行證據前
> 維持未標記。

施工：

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

**Gate：**

```text
✓ Remote DDC 掛掉仍能本機開發
✓ Two workers same input → same artifact hash
✓ Patch 驗證完成前不能 activate
✓ Old generation pins until refs drain
✓ Remote content 不可帶 native executable code
```

---

## V2-M11 — Remote Tools / Device Profiling / Production Diagnostics

> **雲端實作，待驗收（2026-12-02）：** Network 已加入強制 DTLS 的固定端點診斷傳輸、
> 驗證身分的註冊／到期端點目錄、有界分段記錄／收集器，以及讀取實際 Linux process
> CPU／RSS／IO 的介面。新增三項測試含獨立 producer／collector 程序，但依手動建置規則，
> **尚未編譯或執行**，須等待使用者明確要求手動 Action。詳見
> [驗證狀態](../../Tests/Network/remote-diagnostics-validation.md)。正式探索、Host instrumentation、
> 其他作業系統／裝置後端及 V2-M11 驗收仍未完成。

> **Portable foundation 進行中（2026-09-27）：** Core 現已擁有版本化 remote diagnostics
> wire schema 與 headless `TraceAggregator`，支援 unified Trace ID、streaming／network／
> memory／GPU／IO correlation、resource 一致的 IO → cook artifact → GPU upload chain，
> 以及 PluginID cost attribution。Android／iOS／Desktop／Server 的 transport、discovery、
> authentication 與實際 host adapter 仍需 target-host evidence，因此 V2-M11 尚未驗收。

施工：

```text
Remote Device Inspector
Remote Profiler
Unified Trace ID
Streaming Trace
Network Trace
Memory / GPU / IO correlation
Build Size / Feature report foundation
```

**Gate：**

```text
✓ Android / iOS / Desktop / Server 都可遠端觀察
✓ 一次 streaming hitch 可跨 IO → cook artifact → GPU upload 追蹤
✓ PluginID 可做 cost attribution
```

---

## V2-M12 — V2 Hardening / Reference Projects / Shipping

> **選定 Linux 雲端矩陣通過（2026-12-03）：** ✅ 已合併 main `6401bd55` 的 client27／
> headless16 均在 Modular／Monolithic 通過，共 86 次選定測試，無 skip／失敗，並獨立核對
> 來源／recipe／JUnit 與 client feature 剝除。詳見
> [實際驗收證據](../../Tests/Hardening/cloud-native-acceptance-2026-12-03.md)。此短測未結案
> 完整 M12／參考專案／24h／裝置／正式 gate。

> **雲端整合候選版本，執行仍待驗收（2026-12-02）：** 已將 PR831–836 的固定來源整合至
> 同一候選分支，保留兩個選配原生模組與各 gate，並加入真實檔案 NavMesh → 查詢／過期 →
> 驗證身分診斷的串接案例。僅手動啟動的四工作 client／headless × Modular／Monolithic
> 矩陣要求測試註冊／無 skip 與 client feature 剝除。PR839 已由外部操作合併；明確要求的
> Build 46892197675 因來源快照過期與 CI 路由缺漏，在編譯前失敗。入口修正已備妥，
> 待重新手動執行；**原生測試仍未執行**。詳見
> [候選狀態](../../Tests/Hardening/cloud-integration-validation.md)。完整參考專案、24h 證據與
> 目標裝置／正式驗收仍未完成。

> **合併後檢視（2026-12-03）：** PR844 已合併，但另有兩個 production 檔案快照須補入
> 已檢視的數值位址綁定說明／SQLite 測試連線關閉調整。近期 `6ebdeaa5` 的綠燈 Action
> 屬獨立回歸／2D 診斷，未提供四工作雲端矩陣證據。
> [來源修正與證據](../../Tests/Hardening/cloud-integration-validation.md#post-merge-source-inspection-2026-12-03)
> 仍待修正版本的明確手動驗收要求，未結案任何 M12 gate。

> **連續 Headless 工具已備妥，待手動驗收（2026-12-02）：** Linux AI／Core／Network
> 工作負載已整合真實 Job 快照／Region 重載、DTLS echo／重連、mapping 回收與程序 RSS／CPU／
> FD／執行緒量測，並以單一程序／雙時鐘驗證證據。Hosted 短測及持久自管 runner 的 24h／
> 收集手動 Action 已撰寫，但**尚未執行原生或 24 小時測試**。詳見
> [驗證狀態](../../Tests/Hardening/headless-soak-validation.md)。Runner 清單 API 回傳 403，可用性
> 尚未確認；完整參考專案、待合併功能整合、裝置／熱測與正式驗收仍未完成。

> **Portable foundation 進行中（2026-09-27）：** 五個 reference project 現已有
> machine-readable capability catalog；快速 hardening gate 涵蓋 bounded streaming-style
> sample、disconnect／reconnect mapping drain、known-good rollback、save corruption rejection、
> thermal-throttle evidence semantics，以及 V1-like footprint growth limit。此快速 gate 不會
> 被視為 24h+／physical-device 驗收；完整 reference-project 執行、長時間 soak 與真實 mobile
> thermal evidence 仍待完成，因此 V2-M12 尚未驗收。

執行：

```text
Massive Outdoor
Indoor Portal Dungeon
Network Arena
Crowd City
Mobile Stress
```

長時間測：

```text
Streaming Soak
Network Soak
Memory Pressure
Thermal
Patch Rollback
Save Corruption
Server Reconnect
```

**Gate：**

```text
✓ V2 reference projects 全過
✓ 24h+ streaming soak 無 unbounded growth
✓ Network mapping disconnect 後無 leak
✓ Patch rollback 可回 known-good
✓ V2 feature 關閉後 V1-like project footprint 不異常膨脹
```

---

## V2 施工依賴圖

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


# 一百零八、V2 Development Phases

V2 不一次平行全部做。

建議順序：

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

# 一百零九、Phase V2-A — Production Foundation

內容：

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

Gate：

```text
Reflection generated deterministically
Large Scene can use external entity storage
Editor survives importer worker crash
Headless cook works in CI
Scene diff understands entity/component/property changes
Shared metadata consumer remains compatible
```

---

# 一百一十、Phase V2-B — GPU Driven Renderer

內容：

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

Gate：

```text
100k+ static instances do not require one CPU draw submission each
GPU-driven path has backend parity on DX12 / Vulkan / Metal target tier
No hidden sync GPU readback in normal culling path
RenderGraph owns all transitions / queue sync
GPU culling can be disabled for debug and compared against CPU reference
```

---

# 一百一十一、Phase V2-C — Large World V2

內容：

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

Gate：

```text
Large test world streams for hours without cell leak
Origin rebasing does not visibly move gameplay world
Cell unload/reload preserves persistent gameplay delta
HLOD never leaves visible empty hole during switch
Partition build is deterministic
Changed region can rebuild without full world rebuild
```

---

# 一百一十二、Phase V2-D — Networking

內容：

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

Gate：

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

# 一百一十三、Phase V2-E — AI / Navigation / Animation

內容：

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

Gate：

```text
Thousands of AI do not synchronously pathfind in one frame
Far AI automatically reduces simulation cost
Crowd drives CharacterIntent, not transforms directly
Training simulation can run headless multiple worlds
GPU crowd animation does not become gameplay event authority
```

---

# 一百一十四、Phase V2-F — Runtime Feature Expansion

內容：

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

Gate：

```text
Timeline can scrub in Editor
Camera / Animation / Audio tracks remain synchronized
Surface UI receives correct UV-mapped input
RichText uses existing localization / shaping pipeline
Audio portal routing works without per-source expensive raycast requirement
```

---

# 一百一十五、Phase V2-G — Distributed Build / LiveOps

內容：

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

Gate：

```text
Remote DDC outage does not stop local development
Two build machines produce matching artifact hash for same input
Patch cannot activate before full validation
Old generation remains usable until refs drain
Remote content cannot introduce executable native code
```

---

# 一百一十六、Phase V2-H — Hardening

內容：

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

Gate：

```text
24h+ streaming soak without unbounded residency growth
Network disconnect/reconnect leaves no leaked entity mapping
Crash report includes build / module / trace metadata
Patch rollback returns to known valid content
Mobile thermal policy behaves deterministically by profile
```

---

# 一百一十七、V2 Reference Test Projects

V2 不只靠 unit test。

至少建立以下 internal reference projects。

## Project A — Massive Outdoor

```text
Large Terrain
Vegetation
Town
HLOD
Adaptive Streaming
Vehicle-speed traversal
```

驗證：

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

驗證：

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

驗證 Networking。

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

# 一百一十八、V2 Performance Targets

實際數值由硬體 profile 決定，不將單一數字寫死成全平台 Contract。

但 V2 必須建立 benchmark class。

例如 Desktop Reference：

```text
Large visible instance count
High draw-source count
Thousands of animated agents
Large streaming world
```

Mobile Reference：

```text
Thermal-stable sustained session
Memory budget respected
No emergency allocation storm
```

每個 benchmark 必須紀錄：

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

# 一百一十九、V2 CI Gates

新增：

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

# 一百二十、V2 Fuzz / Robustness

對不可信輸入：

```text
Network Packet
Save File
Remote Manifest
Data Overlay
WebView Message
```

建立：

```text
Fuzz Test
Size Limit
Malformed Data Test
Timeout
```

避免 parser / decoder 成為 crash surface。

---

# 一百二十一、V2 Memory Model

V2 增加大量 GPU / Network / Streaming 系統，但不因此回到 uncontrolled allocation。

Memory Tags：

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

Profiler 可看：

```text
Current
Peak
Lifetime
Allocation Count
Fragmentation Estimate
```

GPU-driven temporary buffers：

```text
Frame / Ring / Pool
```

不用 per-frame heap new/delete。

---

# 一百二十二、V2 Network Memory

Packet / Snapshot 使用：

```text
Packet Pool
Snapshot Arena
Bitstream Buffer Pool
```

Network thread 不把 arbitrary STL object graph 跨 thread 傳給 gameplay。

使用：

```text
POD Message
Handle
Batch
```

---

# 一百二十三、V2 AI Memory

Blackboard / BT / Utility Runtime：

```text
Data-oriented Instance State
```

Static tree / utility definition：

```text
Shared immutable asset
```

每個 NPC 只保存：

```text
Runtime state
Blackboard values
Active node / action
```

不 clone 整棵 graph object。

---

# 一百二十四、V2 Timeline Memory

Timeline Asset immutable。

TimelinePlayer 保存：

```text
Current Time
Binding Table
Track Runtime State
Active Section Cache
```

不複製所有 keyframe data。

---

# 一百二十五、V2 Threading

新增 thread / task 類型不等於新增固定 OS Thread。

仍使用：

```text
Job System
IO Service
Render Thread / Backend needs
Audio Thread
Network IO thread/service
```

AI / Nav / HLOD runtime work：

```text
Jobs
```

而不是：

```text
AI Thread
Nav Thread
Streaming Thread
```

各一條固定 thread。

---

# 一百二十六、V2 Server Tick

Dedicated Server：

```text
Fixed Simulation Tick
```

可與 client render 完全分離。

Server 無：

```text
Render interpolation
GPU presentation
```

可配置：

```text
Tick Rate
Max Catch-up
Network Snapshot Rate
AI Budget
Physics Budget
```

---

# 一百二十七、V2 Multi-World Server

為 AI training / server instance 預留：

```text
Process
├─ World A
├─ World B
├─ World C
└─ ...
```

每個 World：

```text
Own Entity Registry
PhysicsWorld
NavigationWorld
Gameplay state
Time
```

共用：

```text
Immutable Assets
Data Tables
Global code
Optional resource cache
```

這同時支援：

```text
Dungeon instances
Self-play simulation
Server instance hosting
```

---

# 一百二十八、V2 MMO Boundary

V2 Networking 可以做：

```text
Online RPG
Co-op
MOBA
Arena
Session-based game
Moderate persistent world server
```

但：

```text
Global seamless MMO shard
Cross-server handoff
Distributed authoritative simulation
Massive persistence cluster
```

不列 V2 Core Definition of Done。

只預留：

```text
World Partition server hooks
NetworkEntity identity
Session transfer hooks
Persistent backend adapter
```

避免過度設計。

---

# 一百二十九、V2 Database / Backend Boundary

Engine 不內建遊戲後端 database ORM。

提供：

```text
IGamePersistenceBackend
```

Server gameplay 可接：

```text
Custom Service
SQL service layer
Cloud backend
```

但 Engine Core 不直接讓 gameplay thread 執行 blocking SQL query。

---

# 一百三十、V2 Asset Security

Remote Bundle：

```text
Manifest
Hash
Signature
Size
Dependency
Version
```

驗證完成才進：

```text
Verified Cache
```

再：

```text
Atomic Activate
```

壞 Patch：

```text
Rollback
```

與現有 generation pinning 完整整合。

---

# 一百三十一、V2 Build Profiles

Build Profile 增加：

```text
Client
DedicatedServer
Editor
Tool
Benchmark
TrainingHeadless
```

每個 Profile 能做：

```text
Module Strip
Asset Strip
Shader Strip
Platform Feature
Logging Policy
Telemetry Policy
```

---

# 一百三十二、Training Headless Profile

```text
TrainingHeadless
```

移除：

```text
Renderer
Runtime UI
Audio Output
Expensive presentation
```

保留：

```text
Gameplay
Physics if needed
Navigation
AI
Data
Replay / Metrics
```

可：

```text
Run faster than realtime
```

前提 gameplay logic 不依賴 wall clock。

---

# 一百三十三、V2 Determinism Policy

Engine 不宣稱：

```text
All systems deterministic
```

而定義：

```text
Deterministic-capable subsystem
```

例如：

```text
DataTable
Gameplay RNG Service
Timer Tick
Selected AI logic
Rollback island
```

不可控：

```text
GPU Simulation
Rendering
Audio
General floating physics cross-platform
```

明確區分。

---

# 一百三十四、V2 Random Service

建立：

```text
RandomStream
```

Seed：

```text
World Seed
System Seed
Entity / Gameplay Seed
```

支援：

```text
Replay
AI Training
Test Reproduction
```

Gameplay 不應大量使用 process-global `rand()`。

---

# 一百三十五、V2 Testing API

Headless Test World：

```text
CreateWorld()
LoadScene()
StepFixedTicks(N)
InjectInput()
QueryState()
CaptureSnapshot()
DestroyWorld()
```

用於：

```text
Gameplay regression
Network prediction
AI
Save
Scene lifecycle
```

---

# 一百三十六、V2 Editor Automation

提供：

```text
EditorAutomation API
```

能力：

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

可供：

```text
CI
Internal Tool
AI coding agent
Test harness
```

但權限明確，不暴露 unrestricted OS operations 給 runtime content。

---

# 一百三十七、V2 AI-Assisted Tooling Boundary

引擎可以允許 AI 工具：

```text
Read Scene Metadata
Read Asset Metadata
Create Editor Command
Generate Config
Run Validation
```

但 AI 不直接修改 private engine memory。

所有 mutation 走：

```text
Editor Command / Transaction
```

因此：

```text
Undoable
Auditable
Validatable
```

---

# 一百三十八、V2 Documentation Generation

Reflection / Settings / Console / Plugin metadata 可生成：

```text
API Reference
Property Reference
CVar Reference
Project Settings Reference
```

避免文件與 runtime schema 完全手動同步。

---

# 一百三十九、V2 Deprecation Policy

API：

```text
Deprecated
↓
Warning
↓
Migration Guide
↓
Removal no earlier than planned major boundary
```

Asset schema：

```text
Migration function
```

C ABI：

```text
Versioned function table
```

不做 silent behavior change。

---

# 一百四十、V2 Non-Goals

V2 明確不做為核心要求：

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

Visual scripting 若未來需要：

```text
Plugin / Future
```

---

# 一百四十一、V2 Definition of Done

V2.0 可以正式稱為完成，至少必須：

```text
1. V1 Project 可經 migration 升級並重新 cook。
2. GPU-driven renderer 在目標 desktop backend production usable。
3. Mobile 可使用 compatible reduced path，不要求所有高階 GPU feature。
4. Large World V2 可長時間無接縫 streaming。
5. Adaptive partition / HLOD build deterministic。
6. World origin shift 對 gameplay identity 不可見。
7. Dedicated server 可 headless build。
8. Snapshot replication / interest / prediction production usable。
9. Character prediction 與 reconciliation 有 reference implementation。
10. Navigation hierarchical query / crowd production usable。
11. AI LOD / Utility AI production usable。
12. Compute skinning / GPU crowd path production usable。
13. Timeline / cinematic 可完整 author / preview / runtime。
14. Shared DDC 與 headless cook 可用於 CI。
15. Scene / Prefab structural diff / merge 可使用。
16. Remote device profiling 可追 CPU/GPU/IO/Streaming/Network。
17. Asset patch / Data overlay 有 rollback。
18. No subsystem bypasses established lifetime / RenderGraph / ABI contracts。
19. V2 reference projects 全部通過 CI / soak。
20. Documentation / migration / profiler / crash diagnostics 可支援實際 production。
```

---

# 一百四十二、最終 V2 架構摘要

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

# 一百四十三、V1 → V2 思想上的差別

V1：

```text
「引擎能不能完整做出遊戲？」
```

V2：

```text
「同一套架構能不能在更大的世界、更大的內容量、
更多角色、更大的團隊、多人伺服器與長期營運下仍然成立？」
```

所以 V2 的核心不是單純多加效果。

真正的 V2 是：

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

# 一百四十四、V2 最優先開發順序

若 V1.0 已穩定，我建議實作優先序：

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

原因：

```text
Toolchain / Metadata
```

要先穩，

後面的：

```text
Networking
Large World
Distributed Build
```

才不會建立在不穩定 schema 上。

---

# 一百四十五、V2 最終設計原則

V2 仍遵循整個引擎最重要的方向：

```text
Engine 提供 Capability
而不是強迫 Gameplay Workflow。
```

```text
High-level Framework
→ Optional

Low-level Control
→ Always available
```

```text
Editor 可很方便
Runtime 必須保持 Data-Oriented / Budgeted / Explicit
```

```text
Small Game
→ 不需要支付 Large World / Network / GPU Crowd 的成本

Large Game
→ 不需要換另一套 Engine Architecture
```

因此同一套 Engine V2 可以：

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

不需要為每個遊戲類型建立另一套核心。


---


# V2 Media / Video Expansion

V1 已完成：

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

V2 將 Media Framework 擴展為可選的 Streaming / Capture / Encode / DRM 能力。

## Media Plugin 結構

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
```

全部為 Optional；一般遊戲只需要 V1 `Media.Video`。

## Adaptive Streaming

正式模型：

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

支援：

```text
HLS
MPEG-DASH
```

ABR 輸入：

```text
Measured Throughput
Buffer Duration
Decode Capability
Display Size
Thermal / Performance Profile
User Quality Policy
```

輸出：

```text
Selected Representation
```

禁止單純用最近一次下載速度立即上下跳畫質。

至少使用：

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

Cache Key：

```text
URL / Content ID
Range
ETag / Version
DRM state where applicable
```

不與 Asset Bundle Cache 混為同一 semantic ownership，但可共用 VFS / disk quota infrastructure。

## DRM Boundary

`Media.DRM.Core` 只定義：

```text
License Request
Session
Key Status
Secure Decode Requirement
Error Translation
```

實際 Widevine / FairPlay / PlayReady 全部 Provider Plugin。

Engine 不自行實作 DRM crypto protocol。

## Capture

`Media.Capture` 可提供：

```text
Camera Capture
Microphone Capture integration
Screen / RenderTarget Capture
```

Capture frame：

```text
CaptureSource
↓
Frame Queue
↓
Optional Processing
↓
Encoder / Gameplay Consumer
```

不允許 Capture callback 每 frame跨 Stable ABI 送大型 heap object。

使用：

```text
FrameHandle
PlaneView
Timestamp
```

## Encoder

`Media.Encoder`：

```text
VideoFrame
+
Audio PCM
↓
Encoder
↓
Container Writer
```

優先使用平台硬體 encoder。

用途：

```text
Replay Export
User Recording
UGC Capture
Tooling
```

V2 不要求所有平台都具有相同 codec encoder。

## Media Compositor

Optional：

```text
Media.Compositor
```

用途：

```text
Video + UI overlay
Video + Camera
Multi-video
Subtitle burn-in for export
Transition
```

Realtime game presentation 仍優先由 Renderer / UI composition，不要求所有畫面先經 Media Compositor。

## WebRTC

```text
Media.WebRTC
△ Optional Provider
```

用於：

```text
Low-latency remote video
Remote tool
Cloud rendering experiment
Voice/video communication
```

不列 V2 Core DoD。

## V2 Media DoD

```text
✓ HLS / DASH framework 可透過 Plugin 啟用
✓ ABR 有 buffer-aware policy
✓ DRM 為 Provider Plugin
✓ Video Capture / Encoder 可完全從一般 client strip
✓ Streaming / DRM 不改 V1 VideoPlayer 基本 local-playback contract
✓ Media cache 可被 profiler / quota manager 觀察
✓ Headless / Dedicated Server 預設不帶 Media
```


---

# V2 Plugin / Third-party SDK 詳細 Contract（Normative）

# 跨平台 3D Engine — V2 Plugin / Feature Module 模組化規劃

**文件版本：Draft v1.1**  
**對應 Engine 世代：V2.x**  
**前提：沿用 V1 Plugin Contract，不改核心規則。**

---

# 一、V2 模組化目標

V2 增加大量 Production / Large World / Networking / GPU 高階功能。

因此核心原則更重要：

```text
大型 Production 能力
≠
所有遊戲都必須攜帶
```

V2 要做到：

```text
Small Game
→ 不支付 Networking / HLOD V2 / Vendor SDK / ML / Distributed Build 成本

Large Game
→ Enable 所需 Feature Plugin
```

---

# 二、V2 仍沿用的 V1 Contract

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

Development：

```text
Dynamic / Modular
```

Shipping：

```text
Selected Plugins only
→ Static / Monolithic allowed
→ LTO / WPO
```

---

# 三、V2 Core 不新增重量級 Optional 功能

V2 Core 仍只保持：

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

Networking、ML、RT、Timeline 等不升成永遠存在的 Core。

---

# 四、Networking Plugins

```text
Network.Core
Network.Transport.UDP
Network.Replication
Network.Interest
Network.Prediction
Network.Replay
```

單機遊戲：

```text
Network.*
→ 全部 strip
```

多人遊戲可依需求只選：

```text
Network.Core
Network.Transport.UDP
Network.Replication
```

不一定要 Prediction / Replay。

---

# 五、Dedicated Server

不是普通 runtime feature，而是：

```text
BuildProfile.DedicatedServer
```

典型：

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

# 六、Online Provider Plugins

```text
Online.Core
Online.Steam
Online.EOS
Online.PlayFab
Online.Custom
```

只編使用的 provider。

Engine Core 不綁任何 commercial service。

---

# 七、Voice Chat Plugin

```text
VoiceChat.Core
VoiceChat.Provider.*
```

完全 Optional。

不使用：

```text
codec
capture
network voice
platform voice SDK
```

全部不進包。

---

# 八、Cloud Save Plugins

```text
CloudSave.Core
CloudSave.Provider.*
```

可獨立於 Local Save。

---

# 九、Temporal Upscaler Plugins

```text
Upscaler.Core
Upscaler.EngineTAAU
Upscaler.FSR
Upscaler.DLSS
Upscaler.XeSS
```

專案可：

```text
EngineTAAU only
```

不需要 vendor SDK。

---

# 十、Virtual Texturing Plugins

```text
RenderFeature.VirtualTexture
Terrain.VirtualTexture
Material.VirtualTexture
```

可分層。

例如：

```text
Terrain VT
✓

General Material VT
✕
```

---

# 十一、Mesh Shader Plugin

```text
RenderFeature.MeshShader
```

Capability-dependent。

不支援平台：

```text
完全不編譯
```

Meshlet Asset 仍可走：

```text
Indexed Indirect fallback
```

---

# 十二、GPU-Driven Renderer Features

可拆：

```text
RenderFeature.GPUScene
RenderFeature.GPUCulling
RenderFeature.HiZ
RenderFeature.Indirect
RenderFeature.AsyncCompute
```

但若專案選：

```text
GPUDrivenRenderer
```

建議由 meta-plugin 拉進必需 dependency。

例如：

```text
RenderFeature.GPUDriven
depends:
→ GPUScene
→ GPUCulling
→ Indirect
```

---

# 十三、Compute Skinning Plugin

```text
Animation.ComputeSkinning
```

角色少的遊戲：

```text
Vertex Skinning only
```

可以不加入。

---

# 十四、GPU Pose Sampling Plugin

```text
Animation.GPUPose
```

大量 crowd 才需要。

一般 RPG：

```text
Optional
```

---

# 十五、Pose Search / Motion Matching Plugins

```text
Animation.PoseSearch
Animation.MotionMatching
```

Motion Matching 依賴：

```text
Animation.PoseSearch
```

不使用 Motion Matching 的專案完全不必攜帶 Pose DB runtime / editor tooling。

---

# 十六、GPU Cloth Plugin

```text
Physics.GPUCloth
```

依賴：

```text
Physics.Core
RenderGraph
```

不用 cloth：

```text
strip
```

---

# 十七、Destruction Plugin

```text
Physics.Destruction
Physics.FractureEditor
```

Runtime / Editor 分離。

Fracture editor：

```text
Editor-only
```

---

# 十八、Timeline / Cinematic Plugins

```text
Timeline.Core
Timeline.Camera
Timeline.Animation
Timeline.Audio
Timeline.UI
Timeline.Editor
```

純 gameplay project 可完全不加入。

若只需要簡單 camera cinematic：

```text
Timeline.Core
Timeline.Camera
```

即可。

---

# 十九、Camera Rig Plugin

```text
Camera.Rig
Camera.Cinematic
```

不讓 Camera Core 綁死複雜 cinematic。

---

# 二十、Surface UI Plugin

```text
UI.Surface
```

用途：

```text
3D Monitor
Curved Screen
Vehicle Dashboard
World Terminal
```

一般 Screen UI 不需要。

---

# 二十一、Advanced UI Plugins

```text
UI.Flex
UI.AdvancedGrid
UI.RichText
UI.StyleSheet
UI.Accessibility
```

`UI.Runtime` 可存在但不必攜帶全部高階功能。

---

# 二十二、Offscreen WebView Plugin

```text
UI.WebView.Offscreen
```

獨立於：

```text
UI.WebView.NativeOverlay
```

平台不支援：

```text
Capability = Unsupported
```

不做高成本 fake fallback。

---

# 二十三、AI Utility Plugin

```text
AI.Utility
```

Optional。

與：

```text
AI.BehaviorTree
```

可並存。

---

# 二十四、GOAP Plugin

```text
AI.GOAP
```

Optional。

不讓所有 AI 專案都承擔 planner cost。

---

# 二十五、ML Policy Runtime Plugins

```text
AI.Policy
AI.Policy.ONNX
```

只有使用 learned policy 才加入。

---

# 二十六、Self-play Training Bridge

```text
AI.TrainingBridge
```

僅：

```text
Editor
TrainingHeadless
Tool
```

Shipping Client：

```text
strip
```

---

# 二十七、Shared DDC Plugin

```text
Tool.DDC.Remote
```

僅：

```text
Editor
CI
Cooker
Build Farm
```

Shipping 0 byte。

---

# 二十八、Distributed Build Plugins

```text
Tool.DistributedBuild
Tool.ShaderWorker
Tool.HLODWorker
Tool.CookWorker
```

全部 Tool-only。

---

# 二十九、Source Control Plugins

```text
Editor.SourceControl.Git
Editor.SourceControl.Perforce
```

只載需要的 provider。

---

# 三十、Scene Externalization Plugin

```text
Editor.SceneExternalization
```

Authoring-only。

Cook：

```text
External Entity Files
↓
Runtime Cell Blob
```

Shipping 不需要外部 authoring parser。

---

# 三十一、World Partition V2 Modules

建議拆：

```text
WorldPartition.Core
WorldPartition.AdaptiveQuadtree
WorldPartition.Volume3D
WorldPartition.HLOD
WorldPartition.Impostor
WorldPartition.Editor
WorldPartition.Commandlet
```

小型遊戲：

```text
WorldPartition.*
→ 可以全部不加入
```

一般大型地圖：

```text
Core
HLOD
```

真正需要 adaptive partition 才加入：

```text
AdaptiveQuadtree
```

---

# 三十二、Origin Rebasing Plugin

```text
World.LargeCoordinate
World.OriginRebase
```

LargeCoordinate foundation 可是 Core-compatible capability。

真正 Rebasing：

```text
Optional Feature
```

小地圖不需要。

---

# 三十三、HLOD V2 Plugins

```text
HLOD.Core
HLOD.MeshMerge
HLOD.TextureBake
HLOD.Impostor
HLOD.Editor
HLOD.Worker
```

Runtime 只需：

```text
HLOD.Core
```

Builder：

```text
Editor / Cooker / Worker only
```

---

# 三十四、Advanced Navigation Plugins

```text
Navigation.Hierarchical
Navigation.Crowd
Navigation.InfluenceField
```

可獨立。

例如 RPG：

```text
Hierarchical + Crowd
```

策略遊戲可能：

```text
InfluenceField
```

---

# 三十五、Profiler / Remote Tools

```text
Tool.RemoteInspector
Tool.RemoteProfiler
Tool.NetworkProfiler
Tool.StreamingProfiler
```

Development-only。

Shipping：

```text
strip
or
secure restricted diagnostics mode
```

---

# 三十六、DataTable V2 Modules

```text
DataTable.BinaryRuntime
DataTable.MemoryMapped
DataTable.LiveOverlay
```

不需要 LiveOps：

```text
LiveOverlay
→ strip
```

---

# 三十七、LiveOps Modules

```text
LiveOps.Manifest
LiveOps.BundlePatch
LiveOps.DataOverlay
LiveOps.LocalizationPack
```

單機 boxed product 可完全不加入。

---

# 三十八、Plugin 與 Shader Cook

V2 尤其重要：

```text
Enabled Render Plugin
+
Used Material Feature
+
Target GPU Capability
↓
Shader Variant Set
```

例如未啟用：

```text
MeshShader
RayTracing
VirtualTexture
DLSS
```

相關 shader entry / PSO 不應出現在 build。

---

# 三十九、Plugin 與 Backend SDK

第三方 SDK 只跟對應 Plugin 走。

例如：

```text
DLSS SDK
→ Upscaler.DLSS

FMOD SDK
→ Audio.FMOD

EOS SDK
→ Online.EOS
```

Project 沒選就完全不下載 / 不編譯也應可行。

---

# 四十、V2 Build Profiles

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

每個 profile 可有不同 Plugin set。

---

# 四十一、V2 常見組合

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

Strip：

```text
Renderer
UI
Audio
VFX
PostProcess
WebView
```

---

# 四十二、V2 Definition of Done

```text
1. Networking 可完全從單機 build 移除。
2. Vendor upscaler SDK 僅在對應 plugin 啟用時存在。
3. HLOD builder / DDC / distributed worker 不進 shipping client。
4. DedicatedServer profile 不依賴 Renderer / UI / Audio。
5. GPU Driven feature 可以以 meta-plugin 開啟。
6. Motion Matching / GOAP / ML Policy 可以獨立開關。
7. World Partition V2 不強迫小地圖 project 攜帶 adaptive partition。
8. Disabled plugin shader family 不進 cook。
9. Provider SDK 完全由 provider plugin ownership。
10. Project.lock 可固定 plugin / provider version。
```

---


# 四十四、V2 Third-party Plugin SDK 擴充

V2 沿用 V1：

```text
PluginHost
Stable C ABI
Service Registry
Extension Registry
Bridge Plugin
```

並增加大型 Production Extension Point。

---

# 四十五、Render Feature Plugin SDK

第三方可註冊：

```text
Render Feature
RenderGraph Pass Factory
GPU Resource Declaration
Shader Family
Material Extension
Debug Visualization
```

流程：

```text
Third-party Render Plugin
↓
Register Pass Factory
↓
RenderGraph
↓
RHI
```

禁止：

```text
Plugin
→ arbitrary vkCmd*
→ arbitrary ID3D12GraphicsCommandList*
```

繞過 RenderGraph。

RenderGraph 仍掌握：

```text
Barrier
Lifetime
Aliasing
Queue
Dependency
Synchronization
```

---

# 四十六、Custom Navigation Backend

V2 可提供：

```text
INavigationBackend
```

第三方可實作：

```text
Grid Navigation
Voxel Navigation
Flying Navigation
Custom Crowd Navigation
```

Public boundary：

```text
NavHandle
QueryBatch
POD Result
```

不暴露 Recast native pointer。

---

# 四十七、Custom AI Decision Plugin

Decision Model 可獨立擴充：

```text
AI.BehaviorTree
AI.Utility
AI.GOAP
AI.Policy
AI.CustomDecision
```

只需接：

```text
Blackboard
Perception Snapshot
Action Interface
CharacterIntent / Gameplay Command
```

Engine 不要求所有 AI 都走同一 graph。

---

# 四十八、Timeline Track Plugin

第三方可註冊：

```text
Custom Timeline Track
Custom Clip
Custom Binding Resolver
Custom Editor Drawer
```

例如：

```text
Weather Track
Quest Track
Dialogue Track
Camera Lens Track
Custom Gameplay Parameter Track
```

Track evaluation 不持有 raw Engine pointer。

---

# 四十九、Network / Online Provider Bridge

V2 正式允許：

```text
Custom Transport
Custom Online Provider
Custom Matchmaking
Custom Lobby
Custom Voice
Custom Cloud Save
```

透過：

```text
Provider Service API
```

而不是修改 Network Core。

---

# 五十、Distributed Build Worker Plugin

Build Farm 可註冊：

```text
Custom Build Task
Custom Worker Capability
Custom Artifact Validator
```

例如：

```text
World Generator
Custom Nav Bake
Proprietary Texture Cooker
ML Data Preprocessor
```

Worker 只輸出 artifact，不直接修改 authoritative Asset DB。

---

# 五十一、Remote Tool Plugin

Editor 可以讓第三方新增：

```text
Remote Device Panel
Network Debug Panel
Custom Profiler Track
Server Console Panel
Streaming Visualization
```

使用 Unified Trace / Remote Inspector Public API。

---

# 五十二、Plugin Package / Dependency Lock

V2 Project Package System 可管理第三方 Plugin：

```text
Plugin Package
├─ Manifest
├─ Binary / Source
├─ Editor Part
├─ Runtime Part
├─ ThirdParty
└─ License Metadata
```

`Project.lock` 固定：

```text
Plugin Version
Provider Version
Dependency Version
```

CI 與開發機必須解析成相同 dependency graph。

---

# 五十三、Plugin Build Variants

同一 Plugin 可提供：

```text
Editor
DesktopClient
MobileClient
DedicatedServer
TrainingHeadless
```

不同 implementation / stripping。

例如：

```text
MyOnlinePlugin
├─ Client
└─ Server
```

不要求所有 profile 使用同一 binary。

---

# 五十四、Plugin Profiling / Cost Attribution

Profiler 新增：

```text
PluginID
```

作為 trace dimension。

可統計：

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

因此可以回答：

```text
這個第三方 Plugin 實際成本多少？
```

---

# 五十五、V2 Third-party Plugin Gate

額外 Gate：

```text
11. Third-party Render Feature 可透過 RenderGraph extension 接入。
12. Custom Navigation Backend 可替換 Recast 而不改 Gameplay API。
13. Custom AI Decision Model 可接同一 Perception / Blackboard / Action framework。
14. Timeline 可載入第三方 Track。
15. Online / Matchmaking / Voice / Cloud provider 可用 Bridge Plugin。
16. Build Worker 可註冊 custom cooker task。
17. Project.lock 可固定第三方 Plugin dependency。
18. Profiler 可依 PluginID 追 CPU / memory / GPU / IO 成本。
19. DedicatedServer / Client 可對同一 Plugin 使用不同 build variant。
20. Third-party Plugin 不能繞過 RenderGraph / ABI / lifetime contract。
```


# 四十三、V2 最終原則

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

V2 越強，越不能讓所有遊戲一起背成本。


---

# V2 Complete Scope / Gate

V2 在 V1 已完成的基礎上，正式增加：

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
```

```text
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

V2 完成後才進 V3。


---

# Appendix — V1 Contract Reference

V1 Master Baseline 不再於本文件內複製全文，避免內容與來源文件分岔、需要人工重複同步。V2 完整繼承 V1 的所有 Architecture Contract（見「二、V2 不改變的核心 Contract」），完整內容請參閱來源文件本身：

```text
《跨平台3D_Engine_V1_完整規劃書》
→ 目前對應 Master Draft v1.2
→ 含 Character Framework 的 Terrain Streaming Boundary Contract

《跨平台3D_Engine_V1_AI施工技術與系統規劃》
→ 目前對應 AI Technical Draft v1.2
```

V1 Plugin / Third-party SDK / Video & Media 詳細 Contract、V1 Master Definition of Done 兩份附錄，同樣請見 V1 文件本身，不在此複製。

閱讀順序建議：施工或審閱本文件前，先確認上述 V1 文件版本是否為最新；本文件（V2）只描述新增與變更的部分，未在本文件提及的既有系統一律以 V1 文件為準。

PR633 原生驗收：兩輪 Windows314/314 實際執行有界 Work Graph 及 Pipeline／Inline Ray，36檢查通過後 Squash 合併；Linux365/365、Metal304/304 Compute 後備通過。詳見[圖形規劃](V2_Advanced_Graphics_Capability_Plan.md)，完整圖形 Gate 維持開放。

新型 Compute 後續：獨立啟用的 Agility／WARP／DXC Preview Runtime 與三種有界 SM6.9／6.10 程式實作中，Windows 原生執行待驗證。詳見[進階圖形規劃](V2_Advanced_Graphics_Capability_Plan.md)，完整 Gate 持續開放。

有界 SER 後續加入真實 SM6.9 HitObject／Reorder／Invoke 與獨立 OPTIONS22 實際重排回報，Windows 原生證據待驗證。WARP 不證明執行緒重排。詳見[圖形規劃](V2_Advanced_Graphics_Capability_Plan.md)，完整 DXR／SER Gate 保持開放。

DXR1.2 後續加入獨立啟用的二狀態 Subdivision1 OMM Array／BLAS／TLAS 建置及明確允許 OMM 的 Traversal；全部16遮罩對照 CPU 與真實顯式微幾何 Compute，Windows 原生證據待驗證。詳見[圖形規劃](V2_Advanced_Graphics_Capability_Plan.md)，完整 Gate 持續開放。

VRS Tier2 後續加入有界不可變 Rate Image、Snapshot／Reset／Generation 准入與硬體 SV_ShadingRate Witness；Windows Preview 原生證據待驗證，保留明確 Full-rate 後備。詳見[圖形規劃](V2_Advanced_Graphics_Capability_Plan.md)，完整 Ultimate Gate 維持開放。

現代運算的較低 profile 等效路徑施工中：明確的 LongVectorReference、LinearAlgebraReference、GroupSharedReference 以基準 Slang DXIL6.0／SPIR-V／Metal 保留已驗收固定配方的 buffer ABI。沿用明確 preferred／fallback 選擇；不宣稱這些變體執行 SM6.9／6.10。Linux 原生對照及生命週期／同步驗證記錄於進階圖形計畫；驗收前仍須完整託管平台驗證。


> **✅ NavMesh 地表 Funnel Linux 參考實作已驗收（2026-12-04）：** 明確的 ResolveFunnel 消費既有排程
> 三角形 corridor，保留有向共邊並移除 XZ 中心／中點繞路；依序交點保留真實地形高度與坡折。
> 重複、過期或數值無法解出的 corridor 在有界掃描／儲存下整體拒絕。選配 Runtime 駐留 owner
> 通過需求／退役檢查後使用平滑路徑；gameplay 仍擁有移動權限。原中點 API、排程 cost 與 NXNM
> 格式維持。直線／L／U／反向／坡面／邊界案例納入每種連結模式 client62／headless27，共178次，
> 已於 `287bb8f9` 的手動 Action `47296966739` 通過四組，零跳過／失敗／錯誤；兩組 client
> 同時通過實際 Runtime 駐留消費者。詳見 [契約與驗證](../../Tests/AI/navmesh-funnel-validation.md)。Off-mesh links、
> clearance／Recast／障礙物、全域／geodesic 最佳路徑與完整正式 V2-M7 仍待完成。


> **✅ 獨立 AAC CPU 解碼 Linux 參考實作已驗收（2026-12-04）：** 選配 MediaDecoder 加入純記憶體
> AAC-LC 單／雙聲道8–48kHz 解碼，回傳自有正規化 PCM；共用有界 fMP4／custom AVIO 契約與
> 既有 FFmpeg SDK（聲道配置 API 明訂5.1+）。單工作 Core owner 保留取消／epoch／生命週期。
> 獨立 CLI 樣本／頻率／聲道／削波、worker 及實際 HLS HTTP 到 GameplayAudio 擷取案例，
> 每種連結模式 client65／headless27，共184次，已於 `b7c54844` 的手動 Action `47301246990`
> 通過，零跳過／失敗／錯誤。兩組 client 通過真實 codec／worker／HTTP／混音器與既有 H264 回歸；
> 四組通過選配 SDK／移除圖。詳見
> [契約與驗證](../../Tests/MediaDecoder/audio-decoder-validation.md)。實體可聽性、混合 A/V／裝置
> 時鐘、encoder priming 無縫連續、live／DRM 與完整 V2-M9 仍待完成。


> **✅ 具型別 NavMesh off-mesh 路徑 Linux 參考實作已驗收（2026-12-04）：** 複製且有界的單／雙向
> catalog，僅在兩端 tile 皆駐留時建立穩定 anchor pair；原子拓撲更新讓舊排程快照結果過期。
> ResolveRoute 回傳地表 Funnel 段與明確 gameplay 動作交接，純地表 API 拒絕 connector。
> Runtime owner 即使尚未完成實際退役，也檢查兩端是否已映射／選取／就緒。真實圖／worker／
> 容量／同 tile 島／方向與 Runtime 檔案／駐留案例納入每種連結模式 client66／headless28，
> 共188次，已於 `7a43a067` 的手動 Action `47304780899` 通過，零跳過／失敗／錯誤；
> 兩組 client 通過真實 Runtime 檔案／駐留動作 gate。詳見 [契約與驗證](../../Tests/AI/navmesh-offmesh-validation.md)。
> Gameplay 動作執行、agent 能力／碰撞／動畫、Recast／clearance／障礙物、正式 authoring
> 與完整 V2-M7 仍待完成。


> **✅ 每次查詢的導航能力／成本策略 Linux 參考實作已驗收（2026-12-04）：** 有界 canonical 動作／
> 成本值在 Submit 複製，供同步／Core 工作使用；有向拓撲 metadata 與 off-mesh 作者／每角色
> 成本讓同一世界各 agent 選擇可用路線。完成路徑保留完整策略快照；明確的 typed／Runtime
> 消費者不只依賴 mesh generation，也拒絕已變更策略或禁止動作。舊未過濾行為保留，過濾路徑
> 須明確消費。真實路徑／metadata／值／快照／coalescing 與 Runtime 檔案／駐留案例，納入
> 每種連結模式 client67／headless29，共192次，已於 `8d6dd242` 的手動 Action `47308755697`
> 通過，零跳過／失敗／錯誤；兩組 client 通過真實 Runtime 檔案／駐留策略核對。詳見
> [契約與驗證](../../Tests/AI/traversal-policy-validation.md)。角色動作執行／clearance／碰撞／動畫、
> Recast／障礙物、正式 authoring 與完整 V2-M7 仍待完成。


> **✅ 連續位移 Warp 重定向 Linux 參考實作已驗收（2026-12-04）：** 明確呼叫的剩餘視窗 Hermite 修正
> 承接原要求修正速度、保留原截止時間，並複製實際 double 世界位置與新目標。
> AnimationIntegration 保留單一 motor/controller 移動權、既有姿態歷史、串流暫停／最新目標恢復，
> 以及交易式 tick／seek 限制。獨立三軸／導數、真實壓縮姿態／牆面碰撞後重定向／重播案例
> 已於 `d2ed047e` 的手動 Action `47311977574` 通過兩組 client；四組每種連結模式
> client68／headless29，共194次，零跳過／失敗／錯誤。詳見
> [契約與驗收](../../Tests/Runtime/retargeted-character-runtime-validation.md)。旋轉、自動目標追蹤／避障、
> 速度／加速度限制、graph／event／cook、實機及完整 Motion Warping／V2-M8 仍開放。


> **✅ 原生 Recast 來源烘焙 Linux 參考實作已驗收（2026-12-04）：** 預設關閉的 NavMeshCook 使用
> 真實 Recast 體素化／過濾／高度／半徑／台階／區域／輪廓／多邊形流程，在受限輸入與體素範圍內
> 只輸出擁有資料的嚴格 NXNM 三角形。AI 保留 Core-only；明確啟用的 headless cooker 不依賴
> Runtime／Renderer／RHI。Shipping／選用 SDK 剝除、缺 SDK 拒絕、實際角色規格幾何、Core 烘焙、
> 檔案串流與排程曲面查詢案例已於 `3a52d93d` 的手動 Action `47317612351` 通過四組；
> 每種連結模式 client70／headless31，共202次，零跳過／失敗／錯誤。
> 詳見[契約與驗收](../../Tests/NavMeshCook/recast-cook-validation.md)。多 tile 接縫／細節／動態障礙的
> 正式烘焙、authoring／rollout、實機及完整 V2-M7 仍開放。


> **✅ 單次烘焙的精確接縫 atlas Linux 參考實作已驗收（2026-12-04）：** NavMeshCook 將同一次既有
> 受限 Recast 烘焙結果分割為1..32個具識別碼 cell。驗證過的整數網格搭配受檢查精確分數／角點／
> 平面插值，保留位元一致的3D接縫；保留邊界點的三角化與逐面精確面積總和，不使用 epsilon 焊接。
> 各 tile 與合併拓樸均沿用嚴格 NXNM 門檻。真實分數／斜坡／32-cell／載入順序／Core／檔案／
> 排程路徑與 Runtime mapped-ready 駐留退場案例納入每種連結模式 client71／headless32，
> 共206次，已於 `8524a9fe` 的手動 Action `47322878951` 通過，零跳過／失敗／錯誤；
> 兩組 client 通過真實 Runtime 駐留退場限制。詳見[契約與驗收](../../Tests/NavMeshCook/atlas-validation.md)。
> 獨立 padding tile／更大範圍／細節／動態障礙、正式 catalog／rollout、實機及完整 V2-M7 仍開放。


> **✅ 保守動態 NavMesh 阻擋覆層 Linux 參考實作已驗收（2026-12-04）：**
> AI 持有最多64個有限閉合 AABB，以保守3D三角面／連結弦線相交判定停用整面或已驗證的
> off-mesh 連結，保留 NXNM 幾何、修訂與駐留。相同目錄不重建，無效更新原子拒絕；既有世代
> 檢查與目前阻擋設定涵蓋檔案發布／重載。真實 Core 過期／繞路及 Runtime 幾何就緒／
> 退場限制已於 `550d3954` 的手動 Action `47327603679` 通過；每模式72 client／33 headless，
> 共210次，零跳過／失敗／錯誤。
> 詳見[契約與驗收](../../Tests/AI/navmesh-blockers-validation.md)。宿主提供淨空擴張與實際移動權限；
> carving／避障、正式目錄／rollout、實機／非 Linux 與完整 V2-M7 仍開放。


> **✅ 串流表面角色移動 owner Linux 參考實作已驗收（2026-12-04）：**
> 選配 AIIntegration 持有已驗證駐留需求的路徑副本與實際 StandardCharacterMotor；每個有效 tick
> 從實際腳底重算 funnel，最多走到下一轉角，僅依碰撞解算後位置推進已准入路徑前綴。
> 世代／需求／偏離、碰撞未就緒、零速與抵達均可停止並清除速度；無效／action／policy 更新保留舊狀態。
> 真實 Core／檔案／Runtime／L 形轉角／牆壁／退場案例與八組設定來源圖，已於 `63ddb3d0`
> 的手動 Action `47332033079` 通過；每模式74 client／34 headless，共216次，零跳過／失敗／錯誤。詳見[契約與驗收](../../Tests/Runtime/navmesh-character-follower-validation.md)。
> Runtime／AI 相依方向不變；正式移動品質／避障、root-motion／具型別動作交接、實機／非 Linux
> 與完整 V2-M7 仍開放。


> **✅ 有界非同步導航目標 Linux 參考實作已驗收（2026-12-04）：**
> AIIntegration 持有最多64個目標／角色 follower 與64筆查詢紀錄，共用1..32個 Core job 預算；
> 最新目標合併等待已取消／移除角色的實際工作回收，依請求／目標／世界身分拒絕晚到結果。
> 腳底節點／目標／世代的失敗快取避免重試風暴；禁止所有 action 的表面路徑驅動既有實際 motor，
> 過期／需求退場／偏離自動非同步重算。已新增真實 gated worker／Runtime／檔案／64角色／
> 背壓／解構案例，已於 `480a7f43` 的手動 Action `47335750232` 通過；
> 每模式75 client／34 headless，共218次，零跳過／失敗／錯誤。
> 詳見[契約與驗收](../../Tests/Runtime/navmesh-navigation-goals-validation.md)。正式移動／避障、
> root-motion／action 編排、實機／非 Linux 與完整 V2-M7 仍開放。


> **✅ Core-only CPU 擷取編碼後端 Linux 參考實作已驗收（2026-12-04）：**
> 預設關閉的 MediaEncoder 接收有界不透明 RGBA／固定幀率與選配正規化 PCM，以真實系統
> libx264／AAC 及有容量上限、可 seek 的記憶體 MP4 writer 完整收尾；單一複製 Core 工作／
> 未消費結果槽保留取消與世代生命週期，worker 不借用 owner。可明確啟用無 Runtime／RHI 的
> headless CPU 匯出；已新增12組選配／共用SDK／缺SDK來源圖及真實原生／CLI畫面／PCM／PTS／
> worker 案例，已於 `58b899cb` 手動 Action `47344933436` 通過；
> 每模式79 client／38 headless，共234次，零跳過／失敗／錯誤。
> 詳見[契約與驗收](../../Tests/MediaEncoder/capture-encoder-validation.md)。宿主保留擷取／讀回／時鐘
> 權限；實機／非 Linux、硬體／直播／正式編碼、任意影音時鐘／無縫剪輯與完整 V2-M9 仍開放。


> **✅ 壓縮局部 GPU 姿態取樣雲端參考實作已驗收（2026-12-04）：**
> 選配 GpuSkinning 現可擁有未解碼的相鄰 NPS1 樣本，以原生 compute 取樣1..256關節的
> TRS／最短弧四元數內插，提供固定 ABI 防護與明確結果／消費者生命週期。CPU 取樣保持獨立，
> 正式路徑不新增 GPU 讀回。每原生 profile40組 CPU／GPU 比對與12組 raw 防護納入六組專項
> 矩陣（共38次），另有236次一般雲端案例，已於 `81356b76` 手動 Action `47348668579`
> 通過，共274次、零選定跳過／失敗／錯誤；四組實際執行 Vulkan／DX12 軟體 compute，
> macOS 兩組以真正 Apple SDK 離線編譯 Metal。詳見
> [契約與驗收](../../Tests/GpuSkinning/pose-sampling-validation.md)。階層／inverse-bind palette、
> 混合／歷史／圖／root motion、繪製／cook 接線、實機／Metal 裝置／效能與完整 V2-M8／GFX 仍開放。


> **✅ GPU 姿態階層變形雲端參考實作已驗收（2026-12-04）：**
> 選配 GpuSkinning 現以三段原生 compute 串起壓縮姿態取樣、深度≤64的階層／inverse-bind
> normal palette 與1..4096頂點變形，以明確 buffer barrier 排序；單一結果物件保留 pipeline／
> 資源與後續消費者 fence，正式路徑不讀回 CPU 姿態／矩陣／頂點。原地 root 平移維持 CPU
> gameplay／root-motion 權責。49組 CPU 階層／法線／頂點比對與13組 raw 防護納入四組原生軟體
> profile，另有兩組真正離線 Metal（共48次專項）及238次一般案例，已於 `618845e2` 的
> 手動 Action `47353748438` 通過：共286次、零選定跳過／失敗／錯誤；四組實際執行 Vulkan／DX12
> 軟體 compute，macOS 兩組真正離線編譯三份 Apple Metal shader。
> 詳見[契約與驗收](../../Tests/GpuSkinning/animated-skinning-validation.md)。完整混合／歷史／圖／
> retarget／root-motion／cook／繪製接線、實機／Metal 裝置／效能、非同步 RHI 生命週期及完整
> V2-M8／GFX gate 仍開放。


> **✅ 雙姿態 GPU 遮罩混合雲端參考實作已驗收（2026-12-04）：**
> 選配 GpuSkinning 現可取樣兩段壓縮 clip，以1..256關節遮罩及加權四元數 nlerp 混合，再算階層／
> normal palette 與頂點，五段 GPU 運算以四個明確 dependency 排序，正式路徑不讀回 CPU。
> 有效權重端點保留選中姿態位元；結果擁有資源／消費者 fence，單動畫入口仍維持三段。
> 每原生 profile46組 CPU／端點／頂點比對流程及15組 raw 驗證納入四組 Vulkan／DX12 軟體與
> 兩組離線 Metal（共58次專項），另有240次一般案例，已於 `7a88a944` 手動 Action
> `47360616659` 通過：共298次、零選定跳過／失敗／錯誤；四組實際執行 Vulkan／DX12 軟體
> compute，macOS 兩組真正離線編譯四份 Apple Metal shader。詳見
> [契約與驗收](../../Tests/GpuSkinning/pose-blending-validation.md)。多路／additive／慣性／圖／時鐘／
> root-motion／retarget／繪製／cook 接線、實機／Metal 裝置／效能、非同步 RHI 生命週期及完整
> V2-M8／GFX gate 仍開放。


> **✅ 雙 clip 同步 GPU 播放雲端參考實作已驗收（2026-12-04）：**
> 選配 GpuSkinning 擁有兩段壓縮 clip／遮罩，以既有 SyncGroup marker／phase／leader 時鐘
> 驅動五段 GPU 取樣／混合／階層／變形。Preview 不推進；Update 僅在原生提交成功後發布時鐘。
> 固定 clip 順序、權重正規化、全零暫停、原子 rebind／失敗與來源／結果生命週期均有明確契約。
> 每原生 profile36組 CPU 時鐘／姿態／頂點比對，納入四組 Vulkan／DX12 軟體及兩組離線 Metal
> （共68次專項）及240次一般案例，已於 `4e4fa04b` 手動 Action `47365459774` 通過：
> 共308次、零選定跳過／失敗／錯誤；四組實際執行 Vulkan／DX12 軟體 compute，兩組 macOS
> 編譯 C++ 及四份真正離線 Apple Metal shader。詳見
> [契約與驗收](../../Tests/GpuSkinning/synchronized-skinning-validation.md)。多路／additive／慣性／
> retarget／root-motion／事件／繪製／cook、實機／Metal 裝置／效能、非同步 RHI 與完整
> V2-M8／GFX gate 仍開放。


> **✅ 原生 UDP Linux／macOS 存活雲端參考實作已驗收（2026-12-04）：**
> 保留原始 macOS mimalloc 失敗紀錄、5ms 心跳／25ms 逾時／100tick 與目前1ms kernel 排程節奏。
> 新增實際雙向有界 ping／pong、無應用封包與 silent／遺失 Close 精確邊界；另行量測舊式不等待
> 的診斷實驗，其關閉結果不算原生測試成功。四組獨立 headless Linux／macOS link mode 要求真正
> mimalloc／OpenSSL、各19案例與50次原始 UDP 重跑（276次專項），另有240次一般回歸，
> 已於 `b011230e` 手動 Action `47369751363` 通過：共516次、零選定跳過／失敗／錯誤。
> macOS 不等待診斷重現加速時鐘導致關閉，各原生 profile51次既有節奏 UDP 均通過；診斷關閉
> 結果明確排除於原生成功次數之外。
> 詳見[範圍與證據](../../Tests/Network/native-udp-liveness-cloud-validation.md)。Windows、實機、
> hosted／listener／key／PKI／NAT／物理 prediction 與完整 V2 gate 仍開放。


> **✅ Windows 原生網路雲端參考實作已驗收（2026-12-04）：**
> 將既有 headless mimalloc／OpenSSL 矩陣擴至 Windows Modular／Monolithic，使用真正 MSVC 與
> hosted 完整 SDK／runtime DLL 身分。執行檔綁定實際 CTest 指令，SDK library 綁定 imported target；
> 正式 transport、原始19案例／50次 UDP 重跑／心跳／逾時／零跳過斷言維持不變。
> 六組 Linux／macOS／Windows profile 已於 `e6c28004` 手動 Action `47374483409` 通過
>414次專項與240次一般案例：共654次、零選定跳過／失敗／錯誤；兩組 Windows 實際執行
> IPv4／IPv6／DTLS／process／session／diagnostics／allocator 與各50次 UDP 重跑，已獨立核對
> 選定 SDK／runtime／CTest／JUnit／原始日誌身分。詳見
> [範圍與證據](../../Tests/Network/native-windows-cloud-validation.md)。實機、hosted／listener／
> key／PKI／NAT／物理 prediction 與完整 V2 gate 仍開放。


> **✅ 有界共用埠 UDP／DTLS router 雲端參考實作已驗收（2026-12-04）：**
> Network 現擁有一個綁定埠，以明確 canonical peer 註冊、各 peer／全域封包／payload byte／MTU／
> pump 上限、擁有式 FIFO、固定 peer／回壓 socket 及 root 顯式 pump 分流。未知流量丟棄且不配置
> peer；child／移除／重用／root-close 生命週期彼此隔離。實際三 peer IPv4／IPv6 UDP／DTLS
> 與四程序 host 已於 `c98e9d54` 手動 Action `47384498945` 通過六組原生 profile（432次專項）
> 及252次一般案例：共684次、零選定跳過／失敗／錯誤；已獨立核對十組 job／ZIP／JUnit／
> SDK／source／原始日誌及每組三種 router 實際證據 marker。詳見
> [契約與驗收](../../Tests/Network/datagram-router-validation.md)。自動／cookie 接納、wire epoch／
> key／PKI／NAT／探索／遷移、實機／效能／production 與完整 V2 gate 維持原權責並仍開放。


> **✅ MotionMatching 角色 owner Linux 參考實作已驗收（2026-12-04）：**
> 選配 MotionMatchingIntegration 擁有暫存播放／歷史及單一真實 Runtime motor、複製的 yaw／
> root 轉換、串流暫停與 query／數值／碰撞失敗原子復原。Clone 只共享不可變資產；
> Reset／Bind 保留 tick fence，root 診斷只套用一次。42模組圖維持下層 Foundation-only／
> Runtime 邊界。實際壓縮選姿／中斷／碰撞／暫停／瞬移／退役及1,000tick 獨立解析重播，
> 加上12組選配／Shipping／headless 設定圖，已於 `2e42e955` 手動 Action `47389288701`
> 通過260次一般雲端執行、零選定跳過／失敗／錯誤；已獨立核對四組 job／ZIP／source／
> recipe／JUnit／SDK／stripping 身分。詳見
> [契約與驗收](../../Tests/MotionMatching/character-runtime-validation.md)。實機、正式 graph／
> event／cook／catalog、root 旋轉／warping、GPU 品質及完整 MotionMatching／V2-M8 仍開放。


> **✅ 有界 authored clip 事件 Linux 參考實作已驗收（2026-12-04）：**
> Foundation-only Animation 擁有 canonical 事件軌、半開區間／接縫順序及輸出預算預檢。
> MotionMatching 擁有可選同 duration／loop 事件軌，只回傳實際新選中／接受的 root／pose 區間；
> 跳過／bootstrap／零時間 tick 不合成事件。角色 owner 暫停時清除舊封包，motor／配額失敗
> 保留事件／角色／時鐘／歷史／tick，允許原 tick 重試；gameplay 保留派送／去重權責。
>4,096區間獨立參考、實際循環／切換／clamp／clone 及碰撞／暫停／復原已於 `19de0903`
> 手動 Action `47396559981` 通過268次、零選定跳過／失敗／錯誤；已獨立核對四組 job／ZIP／
> source／recipe／JUnit／SDK／stripping 及三種實際事件 marker。八來源／八 profile
> Animation 剝除維持 Foundation-only。詳見
> [契約與驗收](../../Tests/Animation/clip-events-validation.md)。正式 state／graph／dispatcher／
> schema／cook／catalog、反向事件、GPU 權威、實機／品質及完整 V2-M8 仍開放。

> **✅ 原生命令延後提交所有權 — 限定雲端參考已驗收：**
> RHI 採預設關閉的明確選入，最多64 份命令清單由固定容量佇列持有，輪詢實際 Vulkan fence／
> D3D12 queue fence／Metal command buffer，完成後才回收。原有借用式 Submit 維持同步。
> GPU Skinning、壓縮姿態取樣與五階段同步動畫只在明確啟用的裝置使用此路徑；結果擁有者先
> 回收命令，再釋放資產。接受前拒絕與已接受但完成值不確定的保留／drain 分別處理。
> 詳見[契約與驗收](../../Tests/Renderer/owned-submission-validation.md)。手動 Action `47409071444` 於 `93fdb93c`
> 通過270 項一般加90 項專項、合計360 項，零選定跳過／失敗／錯誤；已獨立核對十組
> source-bound ZIP／JUnit／SDK／Shader／所有權證據。Vulkan／DX12 原生輸出與 macOS
> 編譯／離線 Metal 證據分開記錄。
> 完整平行錄製、graph 持有的非同步回收、跨 Queue family／Timeline／Aliasing 與實機／完整 gate 仍開放。

> **✅ RenderGraph 延後完成所有權 — 限定雲端參考已驗收：**
> 明確選入的 ExecuteDeferred 回傳可搬移的最後 cohort 完成值與 graph 暫存貼圖擁有者。
> 所有錄製工作先 join，再使用已准入的 RHI SubmitOwned；後續 callback 前只等一次完成值，
> 每批最多64 份命令，先回收命令再釋放暫存資源。原有 Execute 維持同步。
> graph／pool 結束、搬移／重試／析構／保留及取消／錯誤生命週期有獨立 portable 契約；
> 實際像素與 Compute／WAW／Indirect 的 CPU 比對已於 `0669544a` 手動 Action `47415352226`
> 通過276 項一般加116 項專項、合計392 項，零選定跳過／失敗／錯誤；已獨立核對十組
> ZIP／source／recipe／JUnit／SDK／Shader／native／model 證據。
> 詳見[契約與原生驗收](../../Tests/Renderer/deferred-graph-validation.md)。實機／Metal 裝置、
> 原生 Queue family／Timeline／Aliasing、效能與完整平行錄製／V2-GFX gate 仍開放。

> **✅ 帶遮罩的 CPU additive 姿態圖層 — 限定 Linux 原生參考已驗收：**
> AdditivePoseMixer 持有最多16 層壓縮姿態／參考姿態／遮罩與512 關節，總樣本上限1,048,576。
> 依作者順序疊加補償平移、最短 parent-local 旋轉差值與比例縮放；無效資產／輸入／結果不改舊綁定。
> 實際角色 palette、慣性中斷、360 次 motor tick、碰撞／暫停／復原及1,024 組獨立矩陣比對
> 已於 `504f588e` 手動 Action `47423679904` 通過280 項，零選定跳過／失敗／錯誤；
> 已獨立核對四組 ZIP／source／recipe／JUnit／SDK／proof 與八份來源雜湊。四組 profile
> 均提供九來源／八配置的 Foundation-only 與剝除證據。
> 詳見[契約與原生驗收](../../Tests/Animation/additive-pose-validation.md)。GPU additive、
> state／clock／event／cook／authoring、實機／效能及完整 M8 gate 仍開放。


> **✅ 限定 GPU additive 雲端參考已驗收（2026-12-04）：**
> 獨立且持有資料的參考姿態／遮罩 config，讓現有四綁定姿態合成程式新增一層 parent-local
> 最短主旋轉 additive，保留原 nlerp 位元格式。獨立 Shader variant 與三後端在錄製前檢查完整 config 長度；
> 可選 owner 以五階段／四相依完成壓縮 base／overlay 取樣、疊加、階層／palette 與蒙皮。
> 實際58組 CPU 姿態／矩陣／法線／頂點比對、18組 raw 拒絕與118筆 owned command 回收已於
> `b1230c0a` 手動 Action `47430757783` 通過282項一般加130項專項、合計412項，零選定跳過／失敗／錯誤。
> 十組 ZIP／source／recipe／JUnit／SDK／Shader 已獨立核對，含五組實際 Apple Metal 離線編譯產物。詳見[契約與驗證](../../Tests/GpuSkinning/additive-pose-validation.md)。
> 多層 GPU additive、正式時鐘／狀態／事件／歷史／cook／draw、實機／Metal 裝置／效能及完整 M8／GFX
> 維持未完成。


> **✅ Authored 角色播放 Linux 參考已驗收（2026-12-04）：**
> 現有可選 AnimationIntegration bridge 新增64個明確由遊戲選擇的 clip、壓縮 TRS 時鐘、
> incoming-only root／事件、可見慣性切換與單一實際 motor。Catalog 世代、嚴格 tick、
> 零時間 bootstrap／seek／reset 及串流暫停維持交易邊界；palette／quota／motor 失敗保留
> actor／歷史／時鐘／事件以供同 tick 重試。已準備解析式 Idle／Walk／Run、完整 palette、
> 實際 yaw／碰撞、1,024 tick 重播、精確 catalog／sample／event 上限及八組 graph／裁切，
> 已於 `026e1a3f` 手動 Action `47436143846` 通過286項，零選定跳過／失敗／錯誤；
> 四組 ZIP／source／recipe／JUnit／SDK／proof 與九份來源雜湊均已獨立核對。詳見[契約與驗證](../../Tests/Runtime/authored-character-player-validation.md)。
> 自動狀態條件／graph、marker／additive／retarget／GPU adapter、美術製作／cook、實機／效能
> 與完整 V2-M8 維持未完成。


> **✅ 具型別自動角色狀態 Linux 參考已驗收（2026-12-04）：**
> 現有可選 bridge 在已驗收的 authored player 外編譯數字 ID 狀態／切換及 Bool／Float／Int64／
> Trigger 條件。優先權／ID 排序、每個 ready 邊界最多一次切換、停留時間／非循環完成 gate、
> 同 clip／self reentry 維持實際姿態／root／事件／motor 權責。僅完整 tick 成功才消耗 Trigger 並
> 提交狀態；暫停／bootstrap／失敗保留待處理輸入與嚴格世代／tick／clone 契約。
> 實際64／64／256／8 graph 上限、數值極值、回滾／碰撞與1,024 tick 獨立狀態／明確 player／
> root／事件重播已於 `ab8faf22` 手動 Action `47440406468` 通過290項，零選定跳過／失敗／錯誤。
> 四組 ZIP／source／recipe／JUnit／SDK／proof、十二份選定雜湊與八組實際三來源 bridge／裁切
> graph 均已獨立核對。
> 詳見[契約與驗證](../../Tests/Runtime/authored-state-machine-validation.md)。Blend／階層 graph、
> normalized exit phase、marker／additive／retarget／GPU／compiler／cook／editor、實機／效能／
> 非 Linux 與完整 V1／V2 動畫 gate 維持未完成。

> **✅ 角色動畫遮罩加法層時鐘 — Linux 參考已驗收：**
> 現有可選播放器／狀態機 bridge 擁有最多16個壓縮姿態／參考姿態／遮罩層，獨立循環／非循環時鐘、
> 明確啟用權重／重啟及作者指定合成順序。分層目標與前史取樣先於視覺慣性修正及 CPU 骨骼矩陣；
> 主動畫根運動／事件仍只經一次真實角色馬達。Hold／Seek／Reset／Clone，以及矩陣／事件配額／馬達
> 拒絕皆共同暫存層時鐘、歷史、角色、狀態與 Trigger 提交。實際解析 TRS／五次曲線／矩陣、真實牆面、
> 同 tick 重試及1,024步獨立重播，以及16層／512關節／共用1,048,576樣本界限均通過。
> `482f399a` 手動 Action `47444105479` 通過全部294項，零選定跳過／失敗／錯誤。
> 四組 ZIP／source／recipe／JUnit／SDK／proof、十五份選定雜湊與八組實際三來源 bridge／裁切
> graph 均已獨立核對；見[契約與驗證](../../Tests/Runtime/authored-character-layers-validation.md)。
> GPU／標記同步／完整混合圖／Cook／Editor、裝置／效能及完整動畫 gate 維持開放。

> **✅ 全域狀態中斷與正規化退出政策 — Linux 參考已驗收：**
> 明確全域／局部轉場共用確定性優先序／ID 排序，全域自我重入須明確啟用。退出 gate 於先前已接受的
> ready 邊界，以包含進入偏移的未包裹來源進度判定，保留最多1,024循環的跨越；非循環於終點截停。
> Bootstrap／Hold，以及 Trigger／狀態／加法層／播放器／馬達共同提交契約維持。實際精確邊界／
> 跨循環／排序／重入／錯誤資料、真實配額／加法層重試及1,024步獨立狀態／根運動／姿態重播；
> 已於 `60206570` 手動 Action `47446689290` 通過全部296項，零選定跳過／失敗／錯誤。
> 四組 ZIP／source／recipe／JUnit／SDK／proof、十五份選定雜湊（含八份 state input）與實際
> 八組 bridge／裁切 graph 均已獨立核對；見[契約與驗證](../../Tests/Runtime/animation-transition-policy-validation.md)。
> 週期相位視窗、階層／完整混合圖／Cook／Editor、裝置與完整動畫 gate 維持開放。

> **✅ Runtime 段落編輯與 IME bridge — Linux 參考已驗收：**
> 現有可選 RuntimeTextLayout 借用 Runtime TextEditBuffer，整合字素安全的選取／替換／前後刪除，
> 及 codepoint 範圍 IME 單次 undo 提交／取消。精確段落來源比對限制真實雙向／連字／換行點選；
> 來源／邊界／游標／歷史共同暫存提交。保留單點插入／歷史與 Runtime 無 ICU／反向相依契約。
> 實際真實字型／Unicode／IME／過期來源／解構、512步獨立編輯重播及4096 byte／1024 scalar／
> 64筆歷史界限已於 `1df33e3c` 手動 Action `47450762774` 通過全部302項，零選定跳過／失敗／錯誤。
> 四組 ZIP／source／recipe／JUnit／SDK／font／proof、二十五份選定雜湊與實際十組雙來源 layout
> graph 均已獨立核對，見[契約與驗證](../../Tests/RuntimeTextLayout/paragraph-editing-validation.md)。
> 視覺游標親和／選取與預編輯繪製、Rich Style、OS IME／裝置及完整 V2-M9 維持開放。

> **✅ 擁有式段落編輯呈現 — Linux 參考已驗收：**
> 目前編輯快照可投影預編輯文字而不提交；真實 shaping 群集邊界產生選取底色、明確雙向／換行／
> 連字游標親和與預編輯底線，整合為單一擁有式索引 UiDrawData。白色／字形 ID、索引重排、
> 繪製順序、實體裁切、配額／錯誤及字型／編輯器／buffer 解構生命週期維持 host／surface 權責。
> 實際獨立原生度量及索引 Quad CPU 像素、雙向空隙／部分連字／預覽／生命週期／拒絕案例；
> 已於 `6d58541a` 手動 Action `47454913365` 通過全部306項，零選定跳過／失敗／錯誤。
> 四組 ZIP／source／recipe／JUnit／SDK／font／proof、二十八份選定雜湊與實際十組三來源／
> private ICU／裁切 graph 均已獨立核對，見[契約與驗證](../../Tests/RuntimeTextLayout/edit-presentation-validation.md)。
> GPU／顯示／OS IME、視覺鍵盤／Rich 屬性／換行選取標記及完整 V2-M9 維持開放。

> **✅ Runtime 段落視覺導覽 — Linux 參考已驗收：**
> 既有可選 RuntimeTextLayout 保留實際點選／移動的原生游標幾何，加入視覺左右／上下／實體行首尾、
> 選取延伸／收合及垂直目標 X。精確重排回退、預編輯排除與呈現親和共用原生群集邊界，
> 不修改來源／歷史。實際雙向／換行／連字／點選繪製／垂直、1024步重播及配額拒絕案例
> 已於 `68980847` 手動 Action `47457804148` 通過310項，零選定跳過／失敗／錯誤。
> 四組 ZIP／source／recipe／JUnit／SDK／font／proof、二十九份選定雜湊與實際十組三來源／
> private ICU／裁切 graph 均已獨立核對，見[契約與驗證](../../Tests/RuntimeTextLayout/visual-navigation-validation.md)。
> GPU／顯示／OS IME、Rich 屬性／平台鍵盤政策及完整 V2-M9 維持開放。

> **✅ 預配置音訊 DSP 串鏈 — Linux 參考已驗收：**
> 既有可選 AudioPlayback 擁有有界立體聲增益、RBJ 低／高通與峰值 EQ、連動壓縮／限制器及回授延遲，
> 接到實際多聲部加總後、最終裁切前。Process 先驗證完整輸入，不配置／鎖定／IO；配置留在處理之外。
> 32節點／16MiB延遲／4096 frame、歷史／reset／尾音／已消耗失敗與 output 所有的 reload hook
> 保留事件／駐留／匯流排權責。獨立訊號／傳遞函數、1024次無配置及實際混音／reload／界限案例
> 已於 `a6c051ff` 手動 Action `47461003127` 通過316項，零選定跳過／失敗／錯誤。
> 四組 ZIP／source／recipe／JUnit／SDK／proof、三十九份選定雜湊與實際九組雙來源／無反向相依／
> 可選裁切 graph 均已獨立核對，見[契約與驗證](../../Tests/AudioPlayback/dsp-validation.md)。
> 實機音質／驅動、即時排程、完整圖形／自動化／空間音效與完整 V2-M9 維持開放。

> **✅ 預配置音訊 DSP 路由圖 — Linux 參考已驗收：**
> 既有雙來源可選 AudioPlayback 在串鏈與 ID 固定排序的立體聲 DAG 共用已配置節點核心；支援有號權重
> 分支／合流／乾濕路徑，每節點每區間只推進一次，途中不做 float 裁切，處理時無配置／鎖定／IO。
> 32節點／128連線／2228224 scratch byte／16MiB延遲、拓樸／可達性拒絕、擁有式串鏈↔圖替換及
> 實際事件／匯流排／駐留／尾音／消耗失敗權責，已有獨立 scalar／1024步無配置重播、分塊／排列、
> 界限與實際混音案例已於 `eddb21c5` 手動 Action `47463745918` 通過322項，零選定跳過／失敗／錯誤。
> 四組 ZIP／source／recipe／JUnit／SDK／proof、四十份選定雜湊與實際九組雙來源／無反向相依／
> 可選裁切 graph 均已獨立核對，見[驗證](../../Tests/AudioPlayback/dsp-graph-validation.md)。
> 自動化／多輸入／卷積／空間音效、即時排程／實機音質及完整 V2-M9 維持開放。

> **✅ 逐樣本 DSP 圖參數自動化 — Linux 參考已驗收：**
> 既有已配置圖接受256筆有序區塊事件，調整增益／門檻／延遲濕度與回授／有號連線；有界1048576 frame
> double 漸變可跨呼叫、從最後使用值中斷及明確取消／還原 authored 狀態。整批驗證先於 DSP／樣本
> 變更及實際聲部游標消耗；固定暫存、已消耗輸出不重播及模式所有權保留事件／駐留權責。
> 獨立 scalar／分塊／動態門檻／延遲／1024步無配置重播、完整事件與漸變界限及實際 PCM 失敗／重開
> 案例已於 `27a15ebe` 手動 Action `47466303712` 通過328項，零選定跳過／失敗／錯誤。
> 四組 ZIP／source／recipe／JUnit／SDK／proof、四十一份選定雜湊與實際九組雙來源／無反向相依／
> 可選裁切 graph 均已獨立核對，見[驗證](../../Tests/AudioPlayback/dsp-automation-validation.md)。
> 結構／濾波／Timeline／裝置自動化、卷積／空間音效／實機／即時排程與完整 V2-M9 維持開放。


> **✅ Runtime Timeline 接入 DSP 播放 — Linux 參考已驗收：**
> 既有可選 AudioPlayback 模組複製有界純量 Timeline 軌並綁定穩定 DSP 目標，提供播放／暫停／
> 跳轉／循環、區間末樣本取樣、固定256事件整批准入與非循環末段部分區塊。
> 混音消耗診斷讓輸出失敗仍只提交一次控制時間，無重播；不代表實機／全域時鐘或 PCM 跳轉。
> Runtime 純取樣維持單一插值權威；實際雲端證據涵蓋真實 PCM、非整數鍵、分塊／循環、
>1024次配置探測、metadata 上限與 reload 擁有權。見 [驗收](../../Tests/AudioPlayback/timeline-validation.md)。
> 已於 `3dcd2344` 手動 Action `47469623193` 通過334項，零選定跳過／失敗／錯誤。
> 四組 ZIP／source／recipe／JUnit／SDK／proof、四十六份選定雜湊與實際九組三來源／無反向相依／
> 可選裁切 graph 均已獨立核對；其他 Timeline 軌、巢狀／區段／混合、裝置時鐘、實機／即時與完整 V2-M9 保持開放。


> **✅ 有界 3D 空間聲部 profile — Linux 參考已驗收：**
> 既有可選 AudioPlayback 模組擁有 listener／emitter 快照，將正規化方向、等功率聲像、
> 反距離／最遠裁切／指向錐衰減與有界徑向 Doppler 接入真實 PCM 聲道增益與聲部游標速率。
> 明確啟用的立體聲點音源先折成單聲道，Clear 恢復既有立體聲；listener 更新先暫存256份係數，
> render 隨聲部 reload 複製／交換，沿用 event／手動或房間純量權威，於共享 DSP 之前混音。
> 實際雲端驗收包含獨立幾何／速率 oracle、真實 PCM／失敗輸出／游標／reload、metadata 上限與
>1024次配置探測；見 [驗收](../../Tests/AudioPlayback/spatial-validation.md)。
> 已於 `afaa251b` 手動 Action `47471545631` 通過340項，零選定跳過／失敗／錯誤。
> 四組 ZIP／source／recipe／JUnit／SDK／proof、五十份選定雜湊與九組實際四來源／無反向相依／
> 可選裁切圖均已獨立核對。
> HRTF／卷積／幾何遮蔽、高品質重取樣／平滑、多 listener／裝置時鐘、實機／即時與完整 V2-M9 保持開放。


> **✅ 零延遲分段脈衝響應卷積 — Linux 參考已驗收：**
> 既有 serial／DAG DSP 預備並擁有同取樣率單聲道或獨立立體聲1..65536幀 IR，
> 以64 tap 直接 FIR 頭部加128點均勻分段 FFT 尾部，任意區塊維持零額外演算法延遲。
> 總 buffer payload 預設16MiB／最高64MiB，與 delay／scratch 額度分離；ConvolutionWet 沿用
> 步進／漸變／取消／重設及 Runtime Timeline，保留替換擁有權、共享 fanout、聲部結束後尾音與
> 輸出失敗消耗不重播。實際原生獨立 FIR、FFT 邊界／完整最大 IR、1024次配置探測與真實 PCM／
> Timeline／失敗驗收，見 [契約](../../Tests/AudioPlayback/convolution-validation.md)。
> 已於 `e4f6d627` 手動 Action `47473740614` 通過346項，零選定跳過／失敗／錯誤。
> 四組 ZIP／source／recipe／JUnit／SDK／proof、五十三份選定雜湊與九組實際五來源／無反向相依／
> 可選裁切圖均已獨立核對。
> IR 串流／交叉淡化／房間 sends、HRTF／效能／實機／即時與完整 V2-M9 保持開放。


> **✅ Core Job DSP 圖／IR 準備 — Linux 參考已驗收：**
> 既有可選 AudioPlayback 借用 Core JobSystem 準備複製且擁有的 DSP 圖／IR，以共用零配置
> Inspect／Create 計畫統一准入與 footprint，最多八個在途請求、分離複製／預備額度。
> 新請求成功接收才淘汰舊結果，取消／過期額度保留至 terminal 回收，保留64份有界終結紀錄；
> 僅最新 Ready 在音訊擁有者執行緒明確套用，前後不推進聲部／輸出，不相容取樣率／執行緒可重試。
> 實際受閘門控制 Core worker／最新結果／取消／拆除、實際卷積 PCM 與1024次準備／套用
> 驗收，見 [契約](../../Tests/AudioPlayback/preparation-validation.md)。
> 已於 `d80ee0e4` 手動 Action `47476224837` 通過352項，零選定跳過／失敗／錯誤。
> 四組 ZIP／source／recipe／JUnit／SDK／proof、六十份選定雜湊與九組實際六來源／明確 Core 邊／
> 無反向相依／可選裁切圖均已獨立核對。
> IR IO／交叉淡化／房間 sends、HRTF／實機／即時與完整 V2-M9 保持開放。


> **✅ 播放中預備 DSP 圖交叉淡化 — Linux 參考已驗收：**
> 明確1..1048576幀線性逐樣本過渡，保留既有 graph／chain／bypass 與新圖歷史，只以固定
>32768位元組複製舊處理器所需前綴；當前事件僅控制新圖。最多兩份處理狀態，忙碌淡化在轉移前
> 拒絕且 Core Ready 可重試，舊狀態於混音／sink 返回後回收，包含輸出失敗消耗不重播；
> 立即替換／重設／清除／serial 政策與 retiring payload 診斷均明確。實際獨立分塊／最大範圍／
>1024次配置探測、已暖 delay→IR／漸變／尾音／失敗及真實 Core 重試驗收，
> 見 [契約](../../Tests/AudioPlayback/fade-validation.md)。
> 已於 `dc639925` 手動 Action `47478652446` 通過358項，零選定跳過／失敗／錯誤。
> 四組 ZIP／source／recipe／JUnit／SDK／proof、六十三份選定雜湊與九組實際七來源／明確 Core 邊／
> 無反向相依／可選裁切圖均已獨立核對。
> IR IO／房間 sends／HRTF／實機／即時與完整 V2-M9 保持開放。


> **✅ Core VFS 工作載入 WAV IR — Linux 參考已驗收：**
> 共用 Runtime WAV 中繼資料／PCM 解碼，保留 GameplayAudio 正規化與解碼前駐留准入；
> optional AudioPlayback 在單一 Core 工作內讀取、解碼並準備精確取樣率單／雙聲道 IR。
> 編碼預設1MiB／上限4MiB、65536影格與有限±16係數，使用共用尺寸的保守輸入／預備預算，
> 沿用 latest／取消／過期／歷史與擁有執行緒明確套用／淡化。結果擁有資料，可在卸載後使用；
> 失敗不改現有 DSP／輸出／游標。無新 codec SDK／模組；
> [契約與原生案例](../../Tests/AudioPlayback/impulse-validation.md) 已於 `52207bdd` 手動 Action
> `47481636611` 通過364項，零選定跳過／失敗／錯誤。四組 ZIP／source／recipe／JUnit／SDK／proof、
> 七十一份選定雜湊（十九份 IR 輸入）、九組實際八來源／明確 Core 邊／無反向相依／可選裁切圖
> 及共用 Runtime WAV 來源存在性均已獨立核對。
> 漸進長 IR 串流、房間 sends／HRTF、實機／即時／效能與完整 V2-M9 保持開放。


> **✅ 四路房間 auxiliary send／return — Linux 參考已驗收：**
> 既有 Runtime 聲音保存 dry／四路 send 係數，在共用 bus／房間／空間化增益後分流；固定
>131072位元組 send 緩衝供擁有的預備 return 圖，再進主 DSP／最終裁切。槽位0..3採正規化圖輸出
> 與明確0..16 return 增益，靜音／零輸入仍推進尾音。總計16MiB delay／64MiB IR／8912896位元組
> scratch 准入及擁有執行緒／取樣率／指標強保證，透過 ApplyLatestAuxiliary 沿用 Core Ready 結果。
> reload 的 send 隨聲音、hook 隨輸出；失敗已消耗區間不重播。
> [契約／原生案例](../../Tests/AudioPlayback/auxiliary-validation.md) 已於 `871185aa` 手動 Action
> `47483695762` 通過370項，零選定跳過／失敗／錯誤。四組 ZIP／source／recipe／JUnit／SDK／proof、
> 七十四份選定雜湊（十六份 auxiliary 輸入）與九組實際九來源／明確 Core 邊／無反向相依／可選裁切圖
> 均已獨立核對；無新 SDK／模組／反向相依。
> HRTF／漸進串流／場景接線、實機音質／效能／即時與完整 V2-M9 保持開放。


> **✅ 原生提交完成 Timeline — 雲端參考已驗收：**
> 預設 OFF 的明確嚴格准入，選用實際 Vulkan core1.2／KHR timeline semaphore、既有 D3D12 queue
> fence 或 Metal shared event，提供相同 owned submission／RenderGraph 完成值。保留64槽有序擁有、
> SubmitOwned 無隱含 CPU 完成等待、完成後 allocator 重用及先命令後圖像回收；計數器顯示原生來源／
> signal／query／wait 請求，不宣稱重疊效能。
> [原生／模型／圖案例](../../Tests/Renderer/native-timeline-validation.md) 已於 `a827acae` 手動 Action
> `47488982421` 通過372一般加148專項、合計520項，零選定跳過／失敗／錯誤。十組 ZIP／source／recipes／
> JUnit／SDK／shader／proof 與一百零六份選定雜湊（十七份共用輸入）已獨立核對。
> 四組 Vulkan／lavapipe、DX12／WARP 已取得實際原生輸出；macOS C++／離線 Metal 與裝置驗收分開。
> 無新 SDK／模組／反向相依或廣泛功能 gate；獨立 queues／families／GPU waits／aliasing、完整平行／
> V2-M3／V2-GFX 及實機／Metal 裝置／效能 gate 保持開放。


> **✅ RenderGraph GPU 順序 DAG — 雲端參考已驗收：**
> 明確啟用的 deferred-only `GpuOrdered` 模式，僅限能力已准入、共用一條原生 Queue 的 Graphics／Compute。
> 最多六十四個 pass 依相依順序錄製／提交，中途不等待 CPU 完成；預設 CpuWait callback 與同步 Execute 保留。
> 容量不足拒絕；錯誤或取消會排空已接受工作後再釋放資源。最終 execution owner 先回收命令再釋放暫存紋理。
> 模型、原生色彩像素與 compute→indirect CPU oracle 已備妥，
> [驗證](../../Tests/Renderer/gpu-ordered-graph-validation.md) 已於 `353a296d` 手動 Action `47491653160`
> 通過374一般加162專項、合計536項，零選定跳過／失敗／錯誤。四組 Vulkan／lavapipe、DX12／WARP 實際執行，
> 兩組 macOS 編譯／離線 shader 已通過。十組 ZIP／source／recipes／JUnit／SDK／shader／proof
> 與一百零六份選定雜湊（十七份共用輸入）已獨立核對；來源綁定 receipt 保留原始證據。
> 獨立 Queue／family／GPU 等待／Aliasing、完整平行／效能與實機 gate 維持開放。


> **✅ 依完成權杖回收的暫存紋理池 — 雲端參考已驗收：**
> 可選 deferred-only、owner thread 紋理池，依尺寸／格式精確重用 RGBA8／BGRA8，限制六十四張與邏輯位元組。
> 首次 Graphics RenderTarget 寫入替換內容，依已保存的原生狀態修正本次執行的首次 barrier。
> GPU 完成且 owner 回收命令後才歸還 lease；facade 提前銷毀、容量拒絕、失敗丟棄／排空失敗隔離與僅清理
> 閒置資源的 Trim 保留生命週期。預設配置不變。模型與原生重複影格像素／快取／狀態
> [驗證](../../Tests/Renderer/texture-pool-validation.md) 已於 `7ad04fb7` 手動 Action `47494490358`
> 通過376一般加172專項、合計548項，零選定跳過／失敗／錯誤。四組 Vulkan／lavapipe、DX12／WARP 實際執行，
> 兩組 macOS 編譯／離線 shader 已通過。十組 ZIP／source／recipes／JUnit／SDK／shader／proof
> 與一百零六份選定雜湊（十七份共用輸入）已獨立核對；來源綁定 receipt 保留原始證據。
> 不宣稱 heap Aliasing、獨立 Queue／family／GPU 等待、完整平行／效能或實機驗收。


> **✅ 圖內暫存紋理生命週期重用 — 雲端參考已驗收：**
> 明確啟用 deferred pooled 重用，依相容格式與不重疊區間映射邏輯 ID 至實體紋理；晚到讀取／區間重疊／
> 匯入資源不合併，未使用 ID 不配置。按首次使用與 ID 決定配置順序，本次 barrier 追蹤實體狀態與 Queue。
> 實體衝突會分批錄製，不同實體仍可平行；每個實體 lease 僅歸還／丟棄／隔離一次。預設與 compiled plan 不變。
> [模型／原生驗證](../../Tests/Renderer/transient-lifetime-validation.md) 已於 `0cece817` 手動 Action `47497297227`
> 通過378一般加182專項、合計560項，零選定跳過／失敗／錯誤。四組 Vulkan／lavapipe、DX12／WARP 實際執行，
> 兩組 macOS 編譯／離線 shader 已通過。十組 ZIP／source／recipes／JUnit／SDK／shader／proof
> 與一百零六份選定雜湊（十七份共用輸入）已獨立核對；來源綁定 receipt 保留原始證據。
> 這是同一紋理物件的重用，不是不同資源共用 Heap；完整 GFX／獨立 Queue／實機 gate 維持開放。


> **GPU 記憶體管理** — Vulkan、D3D12 與 Metal 的 [RHI 記憶體管理](../../Engine/RHI/README.md#gpu-memory-budgets-and-compaction) 支援預算自動偵測、緩衝區與貼圖分頁、超額回收及非阻塞搬移。RenderGraph 和 GPU 蒙皮可在搬移中交回資源，裝置等複製完成後回收。Vulkan 分別限制各 Heap 的用量。D3D12 可搬移已指定初始狀態的彩色貼圖。編輯器 RHI 上傳緩衝區在預算不足時可回收並重試。共用同一位置的貼圖可整組搬移。自動維護也能合併 Heap 與記憶體類型相同、仍有餘裕的分頁。駐留管理在驅逐資源的幀仍會檢查搬移是否已完成。舊版 Metal 可使用對齊的緩衝區分頁。預算涵蓋暫存、讀回及 D3D12 功能資源。驅動程式和管線的私有記憶體可設定預留額度。自動模式下，RHI 裝置和顯示表面共用同一張顯卡的預算。ProjectPlayer 和 TwoDPlayer 啟用超額回收，並可降低繪製成本重試一次。Player 依記憶體壓力調整靜態網格 LOD、串流圖集 Mip 與快取。TwoDPlayer 與 ProjectPlayer 封裝遊戲在超額重試前會降低符合條件的 Sprite 圖集解析度，封裝遊戲回退時仍提交完整場景。RHI 空頁依後端能力調整駐留狀態。硬體用量回饋會調整共用預留空間與後續管線估算。延遲提交的貼圖池自動整理閒置貼圖。Player 報告包含用量歷史與疑似洩漏統計，另有 Showcase 視窗模式 PBR 貼圖 Mip 串流及 Player 顯示裝置有限次重建。Core 提供配置來源追蹤、對齊的逐幀記憶體與執行緒區域暫存池。手動多視窗壓力測試涵蓋裝置重建、串流畫素、碎片整理與閒置配置餘額。共用預算可短暫沿用最近用量，Metal 依 Registry ID 分組。獨立 RHI 工作階段可重建已宣告的資源，並重試一次可安全重播的渲染工作。Showcase 已用於離屏驗證。原生 Player 遇到連續預算拒絕時會延後繪製、重新核對 Atlas 上傳狀態，並分開統計延後與成功交付的畫面。釋放貼圖時若遺失裝置，Player 可重建裝置並保留累計繪製與回收次數。Player 與 Showcase 在啟動和裝置重建時遇到預算拒絕，會限次延遲重試，並可縮小視窗。建立顯示表面的低預算測試仍待原生驗收。RHI 可依優先級與提交完成狀態驅逐及載回有 CPU 來源的資源。Player 支援三級品質，原生貼圖延後至 GPU 完成後回收，並追蹤長期存留的配置及依顯示卡用量波動調整預留空間。獨立 RHI 駐留管理支援每台裝置同時保有八筆待完成上傳、逐層串流或硬體三線性 Mip 過濾、原生 BC1／BC3 儲存與 CPU 解碼備援、RGBA16F 還原及繪圖指令重播。Player 超額回收改為輪詢已提交畫面，忙碌時延至後續幀重試。獨立 RHI 啟用 Copy Queue 時以該佇列上傳，Player Sprite 批次支援 DDS／KTX2 壓縮圖集，兩條路徑均可替換駐留的 Mip 層級範圍。Player 在背景讀取 Atlas 附屬檔案。Presentation 以獨立複製佇列上傳並在取樣前同步，必要時改用圖形佇列。RHI 的過濾貼圖可透過 D3D12 磚塊資源、Vulkan 稀疏繫結與 Metal 稀疏堆積配置所選 Mip，硬體不支援時改用一般貼圖。Player 顯示表面也支援 [Sprite 圖集稀疏駐留](../../Engine/Presentation/README.md#sparse-sprite-atlases)、圖塊增量更新及完整貼圖相容方案。僅完成靜態檢查，原生裝置遺失、貼圖還原與稀疏駐留驗收待辦。

> **獨立 Queue 與暫存 Heap 仍待原生驗收**
> D3D12、Metal、Vulkan 已實作可選用的 Graphics／Compute 獨立排程、緩衝區 Copy、
> 有容量上限的配置重用，以及不同暫存影像依使用區間共用 Heap 位置。
> 稀疏貼圖可透過獨立複製佇列批次更新。Vulkan 支援獨立稀疏綁定佇列族，逐區檢查傳輸粒度。
> Player 會分開量測跨幀複製與繪圖佇列的重疊時間及同幀傳輸重疊時間。
> Vulkan 可跨 Queue Family 並行共享緩衝區。共用裝置時鐘可支援不同位寬的時間戳，
> 回繞次數不明時清除重疊統計。僅完成靜態檢查，原生正確性、
> 實機重疊與效能仍待驗收。詳見
> [RHI 契約](../../Engine/RHI/README.md#independent-queues-and-gpu-memory-reuse)。

> **✅ 依序原生 Queue 切換 — 雲端參考已驗收：**
> 嚴格預設關閉，要求原生 Timeline。D3D12 Direct／Compute Queue 以 GPU Fence 等待銜接並使用真正 Compute list；
> Vulkan 僅准入同一 Graphics／Compute Family 的兩條 Queue，否則明確拒絕；Metal 使用兩條 Queue，事先保留
> 等待命令，於已錄製工作前提交。全域完成維持有序前綴，涵蓋私人操作／Compute-last idle、owning 回收與
> 圖相依，中途不轉為 CPU 等待。Compute 限 buffer 工作；預設仍為單 Queue。
> [驗證](../../Tests/Renderer/native-queue-validation.md) 已於 `44e8b597` 手動 Action `47501306686`
> 通過 380 項一般加 196 項專項、合計 576 項，零選定跳過／失敗／錯誤。兩組 D3D12／WARP 實際執行原生 Queue；
> 2 組 Vulkan 明確拒絕不可用的第二條 Queue（僅能力證據），兩組 macOS 編譯／離線驗證通過。
> 十組 ZIP／source／recipes／JUnit／SDK／shader／proof 與一百零六份選定雜湊（十七份共用輸入）已獨立核對。不同 Family／Copy Queue／無序 GPU 重疊、Heap Aliasing／
> 完整 GFX／實機／效能 gate 維持開放。


> **✅ GPU 動畫原生 Compute 接線 — 雲端參考已驗收：**
> Skinning、姿態取樣與 sampled／nlerp／additive 階層變形，僅在借用裝置明確啟用嚴格原生 Queue
> 切換時使用真正 Compute list；預設 Graphics 路由、既有 Buffer 相依、結果擁有權回收與播放器時鐘
> 交易性維持。正式 Dispatch 不新增 CPU 等待／讀回，後續 Graphics 消費沿用同一有序完成串流。
> [驗證](../../Tests/GpuSkinning/native-compute-queue-validation.md) 已於 `13b1fe78` 手動 Action `47503122898`
> 通過 380 項一般加 212 項專項、合計 592 項，零選定跳過／失敗／錯誤。兩組 D3D12／WARP 實際執行四組 Compute CPU 比對／防護；
> 2 組 Vulkan 明確拒絕不可用能力（僅能力證據），兩組 macOS 編譯／離線通過。
> 十組產物身分與一百一十一份選定來源雜湊（十九份動畫輸入）已獨立核對。
> 未變更 SDK／模組／ABI，無序重疊、不同 Family／Copy／Texture Compute、實機／Metal GPU／效能／完整 M8／GFX 維持開放。


> **✅ 壓縮 Root 平移提取與角色接線 — 雲端參考已驗收：**
> 明確 BuildFromPoseStorage 將第零關節的量化端點提取為既有 owning 平移曲線，單幀產生靜止曲線。
> 角色 Clip 預設仍使用 SeparateTrack；明確選用壓縮提取時拒絕雙重／未知權限，於 Bind 暫存衍生的
> 不可變曲線。Tick 沿用單一真實 Motor／Controller、Yaw、原地視覺、incoming events、慣性歷史、
> 串流暫停與同 tick 失敗回復；狀態機／Clone 重用 Catalog。
> [驗證](../../Tests/Animation/compressed-root-validation.md) 已於 `3f511c21` 手動 Action `47505459492`
> 通過 384 項一般加 212 項專項、合計 596 項，零選定跳過／失敗／錯誤。兩組 Linux client 執行
> 原始量化位元／2048 區間／完整 Sample／Warp 與 2048 次真實角色碰撞比對；headless 維持剝除，
> 四組一般 Profile 皆通過八組設定圖。GPU 回歸與 macOS 編譯／離線 Metal 獨立通過。
> 十組產物身分與一百二十一份來源雜湊（二十份提取輸入）已獨立核對。無新增 SDK／模組／相依／穩定 ABI／格式；
> 根旋轉、反向／GPU、正式 Cook／Warping、實機／效能與完整 V2-M8 維持開放。


> **✅ CPU Motion Matching 特徵烘焙 — 雲端參考已驗收：**
> 既有可選模組新增受限 CPU 烘焙器，將壓縮原地階層姿態、向後關節相對速度與 clamp／unwrap
> Root 軌跡產生為既有加權 PoseDatabase。Layout／Schema／資料表交易式擁有；查詢分別移除各幀
> Root 原點，float32 時間遵守播放邊界，來源／工作量上限拒絕時保留原資料與借用 View。
> [驗證](../../Tests/MotionMatching/feature-bake-validation.md) 已於 `de4a23dd` 手動 Action `47509464366`
> 通過 390 項一般加 224 項專項、合計 614 項，零選定跳過／失敗／錯誤。原始位元／解析／容量 CPU
> 測試通過兩組 Linux client 與六組 Linux／Windows／macOS 專項；兩組 client 執行產生資料表／2048 次
> 真實角色碰撞比對。四組一般 Profile 通過十組兩來源 matching 與十二組角色設定圖；GPU 回歸／
> 離線 Metal 證據獨立保留。十組產物與一百三十九份來源雜湊（二十八份輸入）已獨立核對。無新增 SDK／模組／穩定 ABI／Cook 格式；正式 Cook、
> 旋轉／品質／訓練／GPU、實機／效能與完整 MotionMatching／V2-M8 維持開放。


> **✅ Motion Matching 特徵資料包 — 雲端參考驗收通過：**
> NXMF1 新增有版本／容量限制的小端序資料、整包 CRC、標準資料表指紋、複製的骨架／來源識別，
> 並以交易式 Load 及播放／角色 BindBaked 核對實際來源。
> [驗證](../../Tests/MotionMatching/feature-packet-validation.md) 已於 `58960fe6` 手動 Action `47512838567`
> 通過640項必要執行（398一般＋242focused），零選取skip／failure／error。八組CPU環境通過獨立跨程序
> 檔案／位元組／雜湊及65536筆資料；兩組Linux client通過載入後2048步角色／物理回放。四組一般環境
> 通過裁剪、十組雙來源Matching與十二組角色graph；GPU回歸／離線Metal分開記錄。十份artifact身分與
> 141筆標準來源雜湊（30筆資料包輸入）已獨立核對。既有 NPS1、模組邊界與穩定 C ABI 不變；正式 cook／認證、
> GPU、品質、實機／效能與完整 Motion Matching／V2-M8 仍開放。


> **✅ Motion Matching 即時查詢觀測 — 雲端參考已驗收：**
> 來源核對後擁有骨架／Layout／Schema，從實際 Local TRS／全域階層觀測產生根相對關節位置與實測速度，
> 接上呼叫端期望軌跡。零時間／Reset 與不可倒退的觀測 tick 有明確政策；owning 查詢與獨立 Clone 可在
> 角色／Motor 失敗時暫存後捨棄。[驗證](../../Tests/MotionMatching/feature-observer-validation.md) 已於
> `7fcea7cb` 手動 Action `47515663604` 通過658項必要執行（404一般＋254focused），零選取跳過／失敗／錯誤。
> 八組CPU通過獨立階層純量／1024觀測間隔／512關節上限／歷史／Clone；兩組Linux client通過載入後
> 2048次實際角色姿態回饋／物理、獨立查詢組合與暫存觀測／Motor失敗同tick重試。十份產物身分與
> 142筆標準來源雜湊（31筆觀測輸入）已獨立核對；四組一般環境裁剪／十組雙來源Matching／十二組角色
> graph維持，GPU回歸／離線Metal分開記錄。
> 既有模組／格式／穩定 ABI 不變；朝向／品質、正式整合、GPU、實機／效能與完整 Motion Matching／V2-M8 仍開放。


> **✅ Motion Matching 觀測角色擁有式 Runtime — Linux雲端參考已驗收：**
> 既有可選整合模組將可見姿態觀測、查詢、播放／歷史、事件與實際 Root Motion Motor 以單一交易提交。
> 明確 Seed／Reset、相容的觀測／播放間隔上限與獨立 Raw／Owned Clone，保留 Tick 邊界與來源釋放生命週期。
> [驗證](../../Tests/MotionMatching/observed-character-validation.md) 已於 `9f0fcaa9` 手動 Action `47518692637`
> 通過662項必要執行（408一般＋254focused），零選取跳過／失敗／錯誤。兩組Linux client通過實際載入資料包／
> 2048幀獨立純量查詢／擁有式角色／物理回放、生命週期／Seed／Tick／Clone／Reset／512關節，以及自動查詢／
> Motor／事件配額失敗回復與同Tick重試。四組一般環境裁剪／十二組單來源整合Graph維持。十份產物身分與
> 143筆標準來源雜湊（32筆角色輸入）已獨立核對。Focused CPU／GPU／離線Metal回歸分開計算，不代表此Runtime擁有者執行。
> 格式／模組／穩定ABI不變；品質、導航／Action／正式協調、GPU、實機／效能與完整V2-M8仍開放。


> **✅ Runtime NavMesh Tile 版本更新 — Linux雲端參考已驗收：**
> 固定 Cell／Tile ID 對應可整批驗證嚴格遞增的新版本，立即遮蔽舊駐留幾何，保留原始待處理Key並逐步
> 取消／回收／載入最新版本。既有每幀兩項／八筆工作／32駐留上限、失敗世代、來源生命週期與Tick邊界維持。
> [驗證](../../Tests/Runtime/navmesh-revisions-validation.md) 已於 `f72e2221` 手動 Action `47523416720`
> 通過666項必要執行（412一般＋254focused），零選取跳過／失敗／錯誤。兩組Linux client通過實際檔案／Core／
> Runtime／Follower／查詢世代、執行中與已完成舊工作、最新版本合併／失敗回復，以及256目錄／八筆飽和工作／
> 32駐留版本回收上限。四組一般環境維持八組導航／裁剪Graph。十份產物身分與167筆標準來源雜湊
> （31筆版本輸入）已獨立核對。Focused Windows／macOS回歸未執行此Runtime擁有者；NXNM／模組／穩定ABI不變，跨Tile整批／
> 碰撞版本協調、正式部署、實機與完整V2-M7仍開放。


> **✅ 角色權威擁有式 Runtime — Linux雲端參考已驗收：**
> 既有單來源可選NetworkIntegration接管同Epoch連續指令接納、Host Tick／碰撞版本邊界、暫存實際Motor
> 狀態／Ack，以及明確初始／Idle／Heartbeat Correction。無效／重複／跳號／舊指令與數值模擬失敗不消耗
> 狀態或Tick；已接納串流Hold確認序號但不追補移動。Snapshot／結果擁有資料；Host排程／認證／世界版本
> 斷言維持明確。[驗證](../../Tests/Runtime/character-authority-validation.md) 已於 `e2cc8667` 手動 Action `47525400456`
> 通過672項必要執行（418一般＋254focused），零選取跳過／失敗／錯誤。兩組Linux client通過2048幀延遲
> 預測／原始Motor回放、交易失敗／同Tick回復／識別上限與實際UDP／DTLS應用層重播／跳號拒絕與連續回復。
> 四組一般環境保留八組可選／裁剪Graph；十份產物身分與186筆標準來源雜湊（26筆權威輸入）已獨立核對。Focused Windows／macOS未執行此擁有者。傳輸／編碼／模組／穩定ABI不變；
> 無渲染權威物理Host、Jolt／歷史Rollback、非Linux／實機／正式部署與完整V2-M6仍未完成。


> **✅ 四路 auxiliary return 獨立漸變 — Linux雲端參考已驗收：**
> 四路準備完成的房間Return各自以相同Send混合正規化前後圖輸出，再套Return Gain／主DSP；空Slot從靜音
> 漸入，主DSP的Bypass不變。新舊圖重疊含回收前用量必須符合128節點／16MiB延遲／64MiB IR／8912896位元組
> Scratch上限；四份固定Prefix另計131072位元組。忙碌／無效／配額拒絕保留指標與Core Ready結果供重試。
> 舊圖完成後僅於Mixer／Sink返回才回收，包含已消耗但輸出失敗的區間；明確Reset／Clear／立即替換與各Slot／
> 主DSP互不影響。[驗證](../../Tests/AudioPlayback/auxiliary-fade-validation.md) 已於 `107fb2a5` 手動 Action `47528971523`
> 通過678項必要執行（424一般＋254focused），零選取跳過／失敗／錯誤。兩組Linux client通過純量／位元一致
> 分塊／靜音／正規化／配置與延後刪除、滿Rack節點／Scratch／延遲／IR重疊上限、溫尾音／失敗輸出相位與
> 實際Core／VFS／WAV佇列重試。四組一般環境保留九組實際九來源／明確Core邊／無反向相依／可選裁剪Graph；
> 十份產物身分、187筆標準來源雜湊（28筆漸變輸入）與五筆建置／控制雜湊已獨立核對。Focused Windows／
> macOS未執行此擁有者。模組／SDK／C／Zig資料不變；裝置／正式聲學品質／即時排程／場景整合與完整V2-M9仍開放。


> **✅ 複合 H264／AAC CPU 解碼 — Linux雲端參考已驗收：**
> 明確成對記憶體解碼僅接納一軌影像與一軌音訊，支援兩種軌道順序；以實際輸出原生PTS中較早者為共同起點，
> 保留兩軌時間差並擁有獨立PCM起始時間。既有單軌入口維持嚴格；各軌配置前限制合計邏輯輸出<=88MiB，第二軌／
> 時間／取消失敗均不發布任何一軌。單一Core工作／Ready成對結果維持停池拒絕、取消計費、Epoch／Reset與生命週期。
> [驗證](../../Tests/MediaDecoder/muxed-av-validation.md) 已於 `82dd92d0` 手動 [Action 47533818002](https://github.com/jimlee1972/Nexora/actions/runs/47533818002)
> 通過686項必要執行（432一般＋254focused），零選取跳過／失敗／錯誤。兩組Linux client通過相反時間差／順序
> 的真實Mux片段、獨立ffprobe PTS／RGBA／PCM、合計與第二軌失敗上限、Core生命週期與實際HTTP／VideoPlayer／
> Mixer樣本時鐘。四組一般環境通過十組實際三來源／SDK／裁剪／無反向相依Graph；十份產物身分與212筆標準
> 來源雜湊（35筆AV輸入）、五筆控制雜湊已獨立核對。Focused Windows／macOS未執行此解碼器。模組／SDK／傳輸／
> Runtime反向相依／穩定C ABI不變；實機／裝置時鐘／DRM／Live／任意Priming／無縫連續／正式部署與完整V2-M9仍開放。


> **✅ 角色動畫Marker同步切入 — Linux雲端參考已驗收：**
> 可選且有界的複製循環標記與明確NormalizedPhase／MarkersOrPhase僅於切換／重啟，以實際SyncGroup將前次
> 已接受的來源相位映射至新片段；姿態／慣性前史／Root／事件共用此起點，不補發略過Root或事件、不持續鎖速。
> Typed本地／AnyState轉移驗證循環前提，Normalized退出門檻使用實際切入時間。Hold／Trigger／Layer／歷史／
> Actor／Tick與Palette／配額／Motor失敗均維持交易。[驗證](../../Tests/Runtime/authored-sync-validation.md)
> 已於 `2956c595` 手動 [Action 47537166529](https://github.com/jimlee1972/Nexora/actions/runs/47537166529) 通過692項必要執行（438一般＋254focused），零選取跳過／
> 失敗／錯誤。兩組Linux client通過循環／Fallback／獨立2048Tick參考、精確64*256*64上限與實際狀態／Motor／
> Layer／牆／回滾／有效退出門檻；四組環境保留八組實際九Animation／三Bridge來源裁剪／無反向相依Graph。
> 十份產物身分與218筆標準來源雜湊（28筆Sync輸入）、五筆控制雜湊已獨立核對。Focused Windows／macOS範圍另計。模組／SDK／來源數／穩定C ABI不變；持續群組混合／步態品質／Authoring／Cook／
> GPU同步／旋轉Warp／實機／正式部署與完整V2-M8仍開放。


> **✅ 有界大型可靠應用訊息 — Linux雲端參考已驗收：**
> 明確Core-only Network擁有者將<=64KiB訊息以單一借用可靠Connection通道分成<=934位元組內容，使用標準
> NXR1 Epoch／ID／Total／Offset封套。TX／RX各八Slot／128KiB，RX預留完整組裝大小，TX保留至最後分片接納。
> Host明確推進時鐘／路由／背壓重試；固定前綴逾時、重複／間隙／Epoch拒絕與完整擁有結果發布維持有界狀態。
> 既有Wire2／Socket／診斷契約不變。[驗證](../../Tests/Network/message-channel-validation.md) 已於 `9b333c98`
> 手動 [Action 47542259366](https://github.com/jimlee1972/Nexora/actions/runs/47542259366) 通過718項必要執行（464一般＋254focused），零選取跳過／失敗／錯誤。四組Linux
> Client／Headless Link通過精確71分片參考／配額／時鐘／重連／生命週期、真實UDP／DTLS丟包／背壓／大型
> Replication與獨立雙程序雙向／Epoch案例。十份產物身分與229筆標準來源雜湊（25筆訊息輸入）、五筆控制雜湊、
> 實際設定OpenSSL匯入Manifest／檔案身分與複製Header內容雜湊已獨立核對。Focused GPU／離線Metal回歸另計。無新模組／
> SDK／Runtime／穩定C ABI變動；正式Hosting／PKI／NAT／壅塞公平、主機／行動／實機與完整V2網路仍開放。


> **✅ 有界Replication Delta封包 — Linux雲端參考已驗收：**
> 標準未知欄位新增／刪除／型別／內容變更改用既有完整NDLT；相同未知資料保留既有精簡位元組。可選38位元組
> NDP1綁定精確Schema／ID，於擁有結果發布前預檢<=64KiB／256欄位。
> [驗證](../../Tests/Network/delta-packet-validation.md) 已於 `3e8df5bc` 手動 [Action 47545953427](https://github.com/jimlee1972/Nexora/actions/runs/47545953427)
> 通過746項必要執行（492一般＋254focused），零選取跳過／失敗／錯誤。四組Linux Client／Headless Link
> 通過獨立位元組／程序／上限／Alias生命週期、真實UDP／DTLS丟包／雙向／背壓、未知欄位更新／精簡／完整、
> 基準過期／拒絕／完整恢復與Epoch2案例。十份產物身分與234筆標準來源雜湊（27筆Delta輸入）、五筆控制
> 雜湊與實際設定OpenSSL匯入Manifest／檔案／Header身分已獨立核對。Focused Windows／macOS回歸範圍另計。
> 無新模組／SDK／Network來源數／Runtime／穩定C ABI變動；ACK／Dormancy／Interest／World擁有者、
> 正式部署／平台／實機與完整網路仍開放。


> **✅ 遠端確認的有界快照串流 — Linux雲端參考已驗收：**
> 明確Core-only擁有者僅選擇收到NRA1確認的保留TX基準產生NDP1 Delta；有界RX淘汰以NRR1要求更新完整快照，
> 基準缺失不發布結果。確認表示已解碼／保留，遊戲狀態套用仍由呼叫端負責。TX／RX各八份標準快照／128KiB、
> 一份Ready擁有結果、配置後接納、明確放棄／延遲確認／單調ID與Channel先行Epoch重置維持有界生命週期。
> [驗證](../../Tests/Network/snapshot-stream-validation.md) 已於 `ffd95447` 手動 [Action 47549747184](https://github.com/jimlee1972/Nexora/actions/runs/47549747184)
> 通過774項必要執行（520一般＋254focused），零選取跳過／失敗／錯誤。四組Linux Client／Headless Link
> 通過真實確認／Delta／未知欄位／淘汰／請求／恢復／雙向／Epoch、精確配額與TX／RX逐一配置失敗、獨立
> Python／原生程序位元組及真實UDP／DTLS丟包／背壓／雙程序／延遲確認。八組實際設定Graph證明14份Network
> 來源／裁剪／無反向相依；十份產物與242筆標準來源雜湊（36筆串流輸入）、五筆控制雜湊與實際設定OpenSSL
> 匯入Manifest／檔案／Header身分已獨立核對。Focused Windows／macOS範圍另計。無新模組／SDK／穩定C ABI；
> Entity／World／Interest／Dormancy擁有者、遊戲提交確認、正式部署／平台／實機與完整網路仍開放。


> **✅ 可選原生Data發送節流 — Linux雲端參考已驗收：**
> 預設關閉的每秒位元組／突發量限制已接納NXD Data封套／內容與重傳；整數小數信用／飽和補充與第一個到期
> 封包優先等待，確保預算／Socket等待不消耗嘗試次數或改動重傳時間。底層控制與DTLS／IP額外流量另計。
> [驗證](../../Tests/Network/datagram-pacing-validation.md) 已於 `0c80e7b7` 手動 [Action 47553533669](https://github.com/jimlee1972/Nexora/actions/runs/47553533669)
> 通過802項必要執行（548一般＋254focused），零選取跳過／失敗／錯誤。四組Linux Link通過獨立Socket／
> 位元組／時序／FIFO／小數／重傳／拒寫／控制／配額／時鐘／MAX／工作上限與Python大整數程序參考。
> 真實節流UDP／DTLS／雙程序大型快照保留ACK基準／NRR／完整恢復／未知欄位／放棄／延遲確認／Epoch／
> 丟包／背壓，所有已接納明文Data區間符合128KiB/s與2048位元組突發量。八組14來源Graph、十份產物、
> 248筆標準來源雜湊（42筆節流輸入）、五筆控制雜湊與實際設定OpenSSL匯入Manifest／檔案／Header已獨立
> 核對。Focused Windows／macOS範圍另計。無新模組／SDK／來源數／Runtime／穩定C ABI；總流量／自適應壅塞／
> 正式部署／平台／實機與完整網路仍開放。


> **✅ 可選可靠Datagram自適應控制 — Linux雲端參考已驗收：**
> 明確新Factory／介面加入有界ACK驅動視窗、定點RTT／Karn估算、固定最舊計時區間、已接受重傳退避與
> 復原排空。舊Factory／Options Layout／基礎VTable／線格式／模組／SDK維持不變；既有Data節流共同運作。
> [驗證](../../Tests/Network/datagram-congestion-validation.md) 已於 `e46e32bd` 手動 [Action 47558222342](https://github.com/jimlee1972/Nexora/actions/runs/47558222342)
> 通過830次必要執行（576一般＋254Focused），必要案例零跳過／失敗／錯誤。四組Linux均通過精確Socket
> 狀態／線格式／獨立有理數／大整數程序參考、邊界／時鐘／MAX／選擇性ACK與真實節流UDP／DTLS／雙程序
> 快照NRR／完整恢復／未知欄位／放棄／延遲確認／Epoch／丟包／Karn／RTT／視窗及全部連續區間Data證人。
> 八組14來源Graph、十份產物與254筆標準來源雜湊（48筆自適應輸入）、五筆控制雜湊及實際OpenSSL匯入
> Manifest／檔案／Header身分已獨立核對。Focused Windows／macOS範圍分列；快速重傳／ECN／不可靠流量
> 公平性／總出口節流／正式環境／平台／實機／完整網路仍開放。


> **✅ 擁有空間／訂閱Interest快照 — Linux雲端參考已驗收：**
> 明確複製不可變Provider提供有界整數距離、先行區域／隊伍條件與訂閱／所有權聯集、標準世代ID及每次64個
> 已檢查候選上限。同一擁有者完整掃描避免部分發布／來源混合；未知Viewer回傳空集合、不降級全域複製。
> [驗證](../../Tests/Network/interest-snapshot-validation.md)於 `0e392f3a` 手動 [Action 47560582090](https://github.com/jimlee1972/Nexora/actions/runs/47560582090) 通過846次
> 必要執行（592一般＋254Focused），必要案例零跳過／失敗／錯誤。四組Linux均通過實際Factory／邊界／
> 無號幾何／游標／MAX參考、獨立大整數程序頁面及兩組Connection／訊息／快照限域接收端，組合實際Manager／
> Dormancy／重新進入／Dirty／世代／遠端基準ACK／Epoch。聚合內容為Host撰寫測試資料，不是新正式世界Codec。
> 八組14來源Graph、十份產物與262筆標準來源雜湊（56筆Interest輸入）、五筆控制雜湊與實際OpenSSL身分已
> 獨立核對。Focused Windows／macOS範圍分列。介面／Layout／模組／來源數／SDK／線格式不變；即時世界接線／
> Portal／自訂篩選／加速索引／正式環境／平台／實機／完整複製仍開放。


> **✅ 完整世代實體視野 — Linux雲端參考已驗收：**
> 明確限域欄位Builder與綁定Schema的NEV1完整視野加入擁有原子接收狀態／變更清單、有界世代上限紀錄、
> 舊影格／舊實體拒絕及協商Epoch重設；同世代Interest重新進入仍允許。
> [驗證](../../Tests/Network/entity-view-validation.md)於 `cb277054` 手動 [Action 47564181510](https://github.com/jimlee1972/Nexora/actions/runs/47564181510) 通過874次必要執行
> （620一般＋254Focused），必要案例零跳過／失敗／錯誤。四組Linux均通過實際標準欄位／未知欄位／Schema／
> 身分／別名／邊界／Provider／History／Epoch／MAX參考、配置失敗交易回復、獨立精確FNV／NEV1／PRSN程序
> 位元組及真實UDP／DTLS／雙程序完整限域欄位轉換、世代替換／重新進入／拒絕舊世代後同影格ID修正、
> 新Epoch2／丟包／重傳／反壓／舊通道Epoch／1200-byte線格式上限。八組14來源Graph、十份產物與268筆標準
> 來源雜湊（62筆視野輸入）、五筆控制雜湊及實際OpenSSL身分已獨立核對。Focused Windows／macOS範圍分列。
> 舊Codec／線格式／介面／模組／來源數／SDK／Runtime／穩定C ABI不變；NEV1為明確新增格式。ECS套用／
> 逐實體Delta／欄位政策／插值／應用提交／正式環境／平台／實機／完整複製仍開放。


> **✅ 擁有複製Transform的Runtime World — Linux Client參考已驗收：**
> 既有可選NetworkIntegration加入具型別80-byte TRS Schema與擁有的Active Play World；先準備實際Root生命週期／
> SetTransforms／本機ID綁定，再准入NEV1接收器並以已證明不拋出的Move發布。
> [驗證](../../Tests/Runtime/replicated-world-validation.md)於 `37739bec` 手動 [Action 47567597476](https://github.com/jimlee1972/Nexora/actions/runs/47567597476) 通過888次必要執行
> （634一般＋254Focused），必要案例零跳過／失敗／錯誤。兩組Client均通過實際World姿態／矩陣、正規化鏡射／
> 非均勻TRS、獨立本機ID、世代／重新進入／舊資料／型別重試／未知欄位／Epoch／ID水位／別名／擁有資料、
> 嚴格邊界與完整Apply／Reset配置失敗回復、獨立IEEE754／FNV程序位元組及真實UDP／DTLS／雙程序World發布，
> 保留丟包／重傳／反壓／舊Epoch／MTU斷言。四組一般環境均證明八組2-Bridge來源／14-Network來源／裁剪／無反向
> 相依Graph。十份產物與278筆標準來源雜湊（76筆擁有者輸入）、五筆控制雜湊及實際OpenSSL身分已獨立核對。
> Headless／Focused Windows／macOS範圍分列。Network／Runtime相依方向維持獨立；其他GameWorld／資源／物理／
> 音訊／階層／插值／無Renderer託管／正式環境／平台／實機／完整複製仍開放。


> **✅ 複製姿態呈現插值 — Linux Client參考已驗收：**
> 明確固定2至32影格Capture複製實際World姿態與精確網路／本機生命週期，完成配置後才以不拋出的操作淘汰／發布。
> 最新成員的擁有式取樣採歷史Clamp、位置／縮放線性插值與正規化Quaternion最短弧SLERP；生命週期／鏡射中斷
> 跳至最新姿態。來源／Epoch／時間戳邊界拒絕不合法資料，不寫入權威World。
> [驗證](../../Tests/Runtime/replicated-interpolation-validation.md)於 `95a452bb` 手動 [Action 47571040079](https://github.com/jimlee1972/Nexora/actions/runs/47571040079) 通過902次必要執行
> （648一般＋254Focused），必要案例零跳過／失敗／錯誤。兩組Client通過實際World／數學／生命週期／Epoch／
> 時間戳／MAX／擁有資料／配置失敗回復、獨立Python數學程序及真實UDP／DTLS／雙程序Capture／中點參考，
> 保留世代／型別重試／未知欄位／丟包／反壓／舊Epoch／MTU斷言。四組一般環境均證明八組2-Bridge來源／
> 14-Network來源／裁剪／無反向相依Graph。十份產物與284筆標準來源雜湊（82筆插值輸入）、五筆控制雜湊及
> 實際OpenSSL身分已獨立核對。Headless／Focused Windows／macOS範圍分列。Bridge來源數／相依／SDK／
> 線格式不變；Render提交／時鐘估計／外推／預測／歷史回滾／正式環境／平台／實機／完整複製仍開放。


> **✅ 權威Transform視圖擷取 — Linux Client參考已驗收：**
> Active Play World／ServerEntityMap／明確本機候選把實際階層World TRS送入完整有界Interest／NEV1篩選。
> 先準備姿態快照／Codec／視圖，再以不拋出的Move取代擁有式輸出；拒絕或配置例外不修改來源／映射／輸出。
> Host擁有識別／時間／Interest中繼資料；階層依精確仿射原點與已記錄Shear下近似TRS政策攤平。
> [驗證](../../Tests/Runtime/replicated-capture-validation.md)於 `5549a8b7` 手動 [Action 47573948211](https://github.com/jimlee1972/Nexora/actions/runs/47573948211) 通過916次必要執行
> （662一般＋254Focused），必要案例零跳過／失敗／錯誤。兩組Client通過實際階層／映射／篩選／標準順序／
> 擁有資料／世代／重新進入／空視圖／遠端World與插值、來源／映射／Scene／候選／選中／型別／位元組／
> Provider／MAX邊界與完整配置失敗回復、獨立Python仿射／旋轉／鏡射IEEE754程序，以及真實UDP／DTLS／
> 雙程序擷取至遠端World／中點參考，保留未知欄位／世代／舊資料／型別重試／丟包／反壓／Epoch／MTU斷言。
> 四組一般環境均證明八組2-Bridge來源／14-Network來源／裁剪／無反向相依Graph。十份產物與290筆標準來源雜湊
> （88筆擷取輸入）、五筆控制雜湊及實際OpenSSL身分已獨立核對。Headless／Focused Windows／macOS範圍分列。
> Bridge／SDK／線格式／相依不變；通用元件／階層／資源／物理權威、推導Interest座標／排程、無Renderer託管／
> 正式環境／平台／實機／完整複製仍開放。


> **✅ 完整實體視圖接入已確認Snapshot Delta — 四組Linux參考已驗收：**
> 無狀態EVS1標準紀錄Slot保留內層PRSN ID0並還原外層影格，攜帶精確Schema／Epoch中繼資料；既有遠端ACK／
> NDP1串流省略未變更紀錄，完整恢復與應用准入維持明確。成員變更可能重排Slot；不宣稱實體內逐欄位Delta
> 或持久Slot政策。[驗證](../../Tests/Network/entity-view-snapshot-validation.md)於 `9a56f2a2` 手動 [Action 47577209419](https://github.com/jimlee1972/Nexora/actions/runs/47577209419) 通過944次必要執行
> （690一般＋254Focused），必要案例零跳過／失敗／錯誤。四組Linux皆通過實際ACKed Channel／Stream／
> 世代接收器、標準順序／ID0／影格／擁有資料／未知欄位與省略未變更30KiB紀錄、64實體／65外層欄位／獨立
> 內層額度／完整NDP1／NDLT／PRSN恰好符合與少一位元組預算、結構無配置預檢／MAX／完整Codec配置失敗回復、
> 獨立Python FNV／PRSN／EVS1位元組及真實UDP／DTLS／雙程序基準淘汰／Full Request／恢復／Abandon／
> 舊ACK／Epoch／反壓／丟包／MTU，保留替換／空視圖／重新進入／未知欄位及基準Decode／ACK後應用拒絕舊世代。
> 各組均通過八組14來源／裁剪／無反向相依Graph。十份產物與296筆標準來源雜湊（94筆轉接輸入）、五筆控制
> 雜湊及實際OpenSSL身分已獨立核對。Focused Windows／macOS範圍分列；既有線格式／相依／SDK需求不變。
> 實機／正式環境／完整複製、反射政策／Dormancy／事件／多Client排程與無Renderer Runtime託管仍開放。


> **✅ 擁有實體視圖串流的應用生命週期 — 四組Linux參考已驗收：**
> 明確Network擁有者在借用專用Channel上組合EVS1／ACKed Stream／世代接收器；Consume／ACK與PumpViews應用
> 准入分離，先完成配置工作再發布接收器／事件，保留Raw資料重試並提供有界擁有式Epoch／視圖／變更／錯誤事件。
> [驗證](../../Tests/Network/entity-view-stream-validation.md)於 `1cbce9e3` 手動 [Action 47580442924](https://github.com/jimlee1972/Nexora/actions/runs/47580442924) 通過972次必要執行
> （718一般＋254Focused），必要案例零跳過／失敗／錯誤。四組Linux皆通過實際ACK／應用分離、事件／後端／
> 同訊息反壓重試、世代／空視圖／重新進入／未知欄位／重設／生命週期、Codec／准入拒絕、有效106／Schema／
> 欄位／數量／來源／MAX與完整Submit／Pump配置失敗回復／Raw重試、獨立Python事件／歷史狀態程序及真實UDP／
> DTLS／雙程序擁有者事件，保留省略未變更30KiB紀錄／已ACK基準淘汰／Full Request／恢復／Abandon／舊ACK／
> 應用世代拒絕／Epoch／舊片段／反壓／丟包／MTU。各組均通過八組14來源／Core-only／裁剪／無反向相依Graph。
> 十份產物與302筆標準來源雜湊（100筆擁有者輸入）、五筆控制雜湊及實際OpenSSL身分已獨立核對。
> Focused Windows／macOS範圍分列；既有線格式／相依／SDK需求不變。World提交／實機／正式環境／完整複製、
> 反射政策／多Client排程／無Renderer Runtime託管仍開放。

> **✅ 明確OwnerOnly／ACK基準InitialOnly欄位政策 — 四組Linux參考已驗收：**
> 無狀態完整已知欄位政策／所有權建構器只向確切Viewer傳送可選OwnerOnly，固定已確認成員／世代的
> InitialOnly值或缺席，新取得私有權時重建、失去權限時移除。基準須符合實際ACK／Viewer／Schema政策／
> Epoch，拒絕未確認候選；Host負責認證與有界快取，快取中繼資料不傳送、指紋不是認證。完整來源／基準／合併
> 輸出配額與完整別名／配置失敗回復已通過。[驗證](../../Tests/Network/entity-view-policy-validation.md)於
> `cd538520` 手動 [Action 47584434458](https://github.com/jimlee1972/Nexora/actions/runs/47584434458) 通過1000次必要執行（746一般＋254Focused），必要案例零跳過／失敗／錯誤。
> 四組Linux均通過獨立Python欄位／缺席／權限／指紋及真實UDP／DTLS／雙程序實際ACK快取視圖，保留省略
> 未變更30KiB紀錄／基準淘汰／Full恢復／Abandon／舊ACK／應用拒絕／Epoch／舊片段／反壓／丟包／MTU。
> 各組通過八組14來源／裁剪／無反向相依Graph；十份產物與308筆標準來源雜湊（106筆政策輸入）、五筆控制
> 與OpenSSL身分已獨立核對。Focused Windows／macOS範圍分列；線格式／相依不變。
> 反射／產生器／可靠事件／多Client排程／World提交／實機／正式環境／完整複製／無Renderer託管仍開放。

> **✅ 明確整數量化複製欄位執行 — 四組Linux參考已驗收：**
> 明確啟用的Signed／Unsigned純量Codec執行int64範圍／1..63位元資料，嚴格範圍／LE／Padding／常數正規性，
> 最近值捨入平手取較大值。可攜精確整數縮放涵蓋完整有號區間；編碼配置失敗回復與無配置解碼保護輸出。
> [驗證](../../Tests/Network/quantized-fields-validation.md)於 `49b516c1` 手動 [Action 47586846212](https://github.com/jimlee1972/Nexora/actions/runs/47586846212) 通過1028次必要執行
> （774一般＋254Focused），必要案例零跳過／失敗／錯誤。四組Linux通過Golden／端點／平手／完整int64／
> 全63位寬／8193筆單調性／格式與配置失敗、8192筆獨立Python大整數程序位元組／還原／錯誤參考，以及實際
> 政策／ACK擁有式串流／UDP／DTLS／雙程序代碼與還原比對；保留未變更30KiB省略／基準淘汰／Full恢復／
> Abandon／舊ACK／應用拒絕／Epoch／舊片段／反壓／丟包／MTU。各組八組14來源／裁剪／無反向相依Graph、
> 十份產物、314筆標準來源雜湊（112筆Codec輸入）、五筆控制及OpenSSL身分已獨立核對。
> Focused Windows／macOS範圍分列；線格式／Hash／未知欄位轉送／相依不變。浮點／向量／產生器／World轉接／
> 多Client排程／實機／正式環境／完整複製仍開放。

> **✅ 擁有式個別接收者欄位政策／ACK視圖串流 — 四組Linux參考已驗收：**
> 正式程式擁有者將固定Viewer／複製Schema政策接到內部實際ACK候選快取與擁有式視圖串流，先完成篩選／
> 計費，後端Accepted後才以預留無例外移動發布快取。2..8名額／獨立邏輯位元組、ACK淘汰／Abandon／舊ACK／
> Full恢復／嚴格Reset保持快取與Fences一致，應用事件／World提交分離。
> [驗證](../../Tests/Network/peer-view-stream-validation.md)於 `df458c07` 手動 [Action 47590233754](https://github.com/jimlee1972/Nexora/actions/runs/47590233754) 通過1056次必要執行
> （802一般＋254Focused），必要案例零跳過／失敗／錯誤。四組Linux通過實際快取／ACK／批次／名額／位元組／
> 計費／釋放／Abandon／舊ACK／Reset／事件生命週期／應用反壓／輸入複製／建構／預設拒絕／Epoch／MAX及
> 完整Submit配置失敗／後端Channel回復；獨立Python快取／計費／初始值程序與真實量化個別接收者UDP／DTLS／
> 雙程序正式擁有者保留30KiB省略／基準淘汰／Full恢復／Abandon／舊ACK／應用拒絕／Epoch／舊片段／反壓／
> 丟包／MTU與有界快取不變量。各組八組14來源／裁剪／無反向相依Graph、十份產物、320筆標準來源雜湊
> （118筆擁有者輸入）、五筆控制與OpenSSL身分已獨立核對。Focused Windows／macOS範圍分列，線格式／相依
> 不變；Host負責認證／IO／時鐘／遷移。多Client／產生器／可靠事件／World託管／實機／正式環境／完整複製仍開放。

> **✅ 有界公平多接收者實體視圖排程 — 四組Linux參考已驗收：**
> 呼叫端驅動排程器先完成1..64個不同Peer的有界已篩選來源／所有權複製，再每次Pump只嘗試一個目標。
> 反壓輪替／有限重試／擁有式事件反壓／取消／不回繞Cycle明確；Peer Submit後只剩無例外計費／事件／移除，
> 先前成功准入不回復。[驗證](../../Tests/Network/entity-view-fanout-validation.md)於 `80e73579` 手動
> [Action 47594857465](https://github.com/jimlee1972/Nexora/actions/runs/47594857465) 通過1084次必要執行（830一般＋254Focused），必要案例零跳過／失敗／錯誤。
> 四組Linux通過雙Peer公平／固定來源／實際ACK釋放／事件反壓／取消／初始政策、64目標／位元組／結構／
> 語意／Epoch／MAX／選項及完整Begin／Pump配置失敗，包含部分准入與後端Channel回復；獨立Python排程／
> 計費／有限重試／固定Frame／取消／Epoch／MAX程序紀錄一致。真實UDP／DTLS Server／雙借用Channel／
> 雙Client／三OS程序證明暫停解碼ACK時其他Peer仍先完成，釋放實際ACK後再重試固定來源；完整私有／初始／
> 量化代碼／還原、30KiB省略／佇列反壓／丟包／MTU及獨立每Link標準輸入PSK均通過。
> 各組八組14來源／裁剪／無反向相依Graph、十份產物、326筆標準來源雜湊（124筆Fanout輸入）、五筆控制與
> OpenSSL身分已獨立核對。Focused Windows／macOS範圍分列，線格式／相依不變；Host負責Interest／認證／
> IO／時鐘／World提交。全域Tick／位元組排程／大世界擷取／單Port託管／產生器／可靠事件／World託管／
> 實機／正式環境／完整複製仍開放。

> **✅ 單埠公平實體視圖排程 — 四組Linux已驗收：**
> 正式DatagramRouter與兩組獨立UDP／DTLS／Connection／RMC／逐接收者政策擁有者，明確接線共用一個
> 實體服務端埠並驅動公平排程；無新增主機API／wire／相依。四項新增原生／三程序案例保留暫停解碼
> ACK時其他接收者先完成、凍結來源依實際ACK重試、完整獨立私有／Initial／量化／30KiB稀疏參考及
> 逐路佇列壓力／遺失／MTU／新鮮stdin PSK。關閉child0僅釋放一路；child1完成新的實際請求／回覆後，
> 父層關閉使剩餘child失效並回收精確存活佇列計數。
> [驗證](../../Tests/Network/routed-fanout-validation.md)於 `1ea966e2` 手動
> [Action 47597817720](https://github.com/jimlee1972/Nexora/actions/runs/47597817720) 通過1100次必要執行（846一般＋254Focused），必要案例零跳過／失敗／錯誤。
> 確定性實際loopback／RMC解除暫停順序回歸先排空舊來源0，再處理新來源1，保留完整獨立內容比對。
> 保留原先非共埠案例及每組八項14來源／Core-only／剝除／無反向相依圖；十份ZIP／JUnit／SDK／所有
> 既有proof及328個標準來源雜湊（126個此範圍輸入）／五項控制已獨立核對於[收據](../../Tests/Hardening/routed-fanout-native-acceptance-2026-12-06.json)。
> Windows／macOS Focused範圍分開；主機負責端點／工作階段／認證／IO／時鐘／來源與World發布。
> 自動listener／cookie／金鑰／PKI／NAT／探索／遷移、大世界擷取／全域排程／codegen／可靠事件／
> World主機／實機／正式交付／完整複製仍開放。初始診斷Action47596927105有一項原先UDP接收順序
> 案例失敗，不納入驗收證據。

> **✅ 可靠實體事件與明確應用提交 — 四組Linux已驗收：**
> ReliableEntityEventStream借用專屬RMC並擁有有界受檢Schema／預留TX中繼資料／單一RX事件身分。
> 精確Schema的NRE1資料先暫存再無例外發布中繼資料；僅精確NRC1應用提交ACK逐ID回收來源與費用，
> 不累積回收。無配置Take轉移自有事件但不ACK或釋放責任；主機只套用一次，ACK壓力／例外後重試
> Commit(epoch,id)，舊事件不能提交新工作階段相同ID。嚴格channel-first Epoch Reset明確失效責任，
> 已轉移的自有值仍有效。[驗證](../../Tests/Network/reliable-entity-events-validation.md)於 `5a2b1ab8` 手動
> [Action 47600491905](https://github.com/jimlee1972/Nexora/actions/runs/47600491905) 通過1128次必要執行（874一般＋254Focused），必要案例零跳過／失敗／錯誤。
> 四組Linux涵蓋完整內容／Opaque／必要欄位／型別／位元組與數量／精確Schema-Version-Hash／目標／
> 長度／Epoch／MAX／生命週期／逐ACK與完整constructor-Submit-Consume-Commit配置失敗回滾／無配置Take。
> 獨立原生程序符合768筆Python FNV／NRE1／PRSN／NRC1位元組與提交參考及畸形身分／Schema／狀態Oracle。
> 實際UDP／DTLS雙向50KiB與空Body／兩OS程序通過提交與重設就緒屏障／舊完整事件與提交Epoch拒絕／
> Epoch2／遺失／佇列壓力／MTU／新鮮stdin PSK；每組八項14來源／Core-only／剝除／無反向相依圖維持。
> 十份ZIP／JUnit／SDK／所有既有與新增proof及334個標準雜湊（132項事件輸入）／五項控制已獨立核對
> 於[收據](../../Tests/Hardening/reliable-entity-events-native-acceptance-2026-12-06.json)。Windows／macOS Focused範圍分開；既有狀態wire／C ABI／相依不變。
> 主機負責目標授權／世代／效果與提交順序／來源保留與恢復／IO／時鐘／工作階段；RMC與Transport保留
> 有界過期／失敗契約，無自動重送或跨崩潰持久Exactly-once宣稱。Codegen／ReliableEvent授權／World
> 主機／持久恢復／實機／正式環境／完整複製仍開放。

> **✅ 產生式型別複製編解碼器 — 四組Linux已驗收：**
> 實際Clang標準中繼資料與明確固定ID綁定，產生並編譯C++20 Schema／Policies／FieldIDs／Kind／
> ContractHash及公開aggregate直接成員state／event編解碼器；使用不可變數字Schema表，無執行期
> 反射成員走訪。有界精確keys／型別／有效與退役ID／Token／include路徑／政策／量化驗證後，才排序
> 並單檔原子發布；版本化契約不受絕對路徑／順序／時間影響，編譯器確認非static可定址成員與精確型別／
> 無例外aggregate移動。自有未知值／逐ID optional缺席／signed與unsigned64／量化／必要欄位可往返，
> 實際ACK政策保留隱私與Initial缺席；精確wire Schema／配額／別名／四入口完整配置回滾保護輸出。
> ContractHash屬主機中繼資料，無wire／認證／自動協商；版本遷移與契約一致仍明確處理。
> [驗證](../../Tests/Network/generated-replication-validation.md)於 `65a7bf0d` 手動
> [Action 47605135823](https://github.com/jimlee1972/Nexora/actions/runs/47605135823) 通過1156次必要執行（902一般＋254Focused），必要案例零跳過／失敗／錯誤。
> 原生程序符合768筆獨立Python FNV／PRSN／缺席／未知欄位參考；實際搬移來源與重排規格一致、
> 危險／畸形／退役綁定與JSON拒絕、真實原子替換失敗保留舊輸出。實際產生式UDP／DTLS可靠事件／
> 兩OS程序通過完整獨立來源與型別重建／提交與重設屏障／舊Epoch／遺失／佇列／MTU／新鮮stdin PSK。
> 十份ZIP／JUnit／SDK／所有既有與新增proof及344個標準雜湊（142項輸入）／五項控制已獨立核對
> 於[收據](../../Tests/Hardening/generated-replication-native-acceptance-2026-12-06.json)，並將實際Clang驅動／標頭／反射雜湊對上來源／JUnit／產物；不宣稱完整toolchain鎖定。
> 每組八項14來源／Core-only／剝除／無反向相依圖不變；參考測試僅原生Linux，Windows／macOS Focused分開。
> 初始診斷47604654415在既有-Werror下有產生guard縮排錯誤，以明確大括號修正且該次不納入驗收。
> 無新增相依／C ABI／既有wire變更；完整型別／屬性／PredictionState／RPC／遷移／World主機／實機／
> 正式環境／完整複製仍開放。

> **✅ 有限浮點複製編解碼器 — 四組Linux已驗收：**
> 實際Clang／直接成員產生器支援float32／float64／float32x3，對應float／double／array3。固定Bytes4／
> 8／12保留IEEE754有限值精確位元／正負零／次正規數／端點；整數指數驗證於輸入轉換與整組向量發布前
> 拒絕NaN／Infinity，無浮點運算／量化／新增WireType。沿用自有未知欄位／缺席／政策／配額／四入口輸出
> 與配置失敗回滾／別名契約；主機明確遷移Schema並確認ContractHash，Bytes Schema雜湊不足以識別型別語意。
> [驗證](../../Tests/Network/floating-replication-validation.md)於 `1856810b` 手動
> [Action 47608458579](https://github.com/jimlee1972/Nexora/actions/runs/47608458579) 通過1184次必要執行（930一般＋254Focused），必要案例零跳過／失敗／錯誤。
> 四組Linux編譯實際產生標頭、768筆獨立Python整數位元wire參考、實際搬移來源與重排規格一致、危險／
> 浮點量化／型別／原子發布失敗、NaN／Infinity／所有向量分量／精確長度及四入口配置回滾皆通過。
> 實際UDP／DTLS可靠事件／兩OS程序通過完整獨立位元組與產生式精確型別位元、雙向50,000位元組與空內容／
> 提交與重設屏障／舊Epoch／遺失／佇列／MTU／新鮮stdin PSK。十份ZIP／JUnit／SDK／所有既有與新增proof
> 及351個標準雜湊（149項輸入）／五項控制已獨立核對於[收據](../../Tests/Hardening/floating-replication-native-acceptance-2026-12-06.json)；實際Clang驅動／標頭／反射身分
> 符合來源／JUnit／產物，不宣稱完整toolchain鎖定。八項14來源／Core-only／剝除／無反向相依圖不變。
> 參考測試僅原生Linux，Windows／macOS Focused分開；無新增相依／C ABI／World效果。其他型別／
> PredictionState／RPC／實機／正式環境／完整複製仍開放。

> **✅ 精確有限浮點量化 — 四組Linux已驗收：**
> 明確Network float／double／vector3 Bytes編解碼器採二進位32／64可精確表示整數端點與1..24／1..53
> 位元代碼。固定整數有理數避免浮點運算／模式／編譯器寬整數，正規化編碼半值向較大代碼，IEEE
> nearest-even重建，支援次正規輸入／量化正零／常數僅code0。精確LE分量位元組／padding與有限值／範圍／
> Schema／選項錯誤保留輸出，編碼單次配置與解碼無配置整組發布。主機確認選項／型別／順序並遷移
> Schema ID／Version，Bytes雜湊不包含選項。[驗證](../../Tests/Network/floating-quantization-validation.md)
> 於 `b44a27b8` 手動[Action 47611456744](https://github.com/jimlee1972/Nexora/actions/runs/47611456744) 通過1212次必要執行（958一般＋254Focused），必要案例零跳過／失敗／錯誤。
> 全部24／53精度／端點／半值／8193筆單調參考／常數／次正規數／零／輸出回滾與768筆獨立Python
> Fraction／IEEE位元／FNV／PRSN純量向量參考皆通過。實際UDP／DTLS可靠事件／兩OS程序通過完整獨立
> 位元組及實際精確型別解碼、雙向50,000位元組與空內容／提交重設屏障／舊Epoch／遺失壓力MTU／新鮮stdin PSK。
> 十份ZIP／JUnit／SDK／既有與新增proof及357個標準雜湊（155項輸入）／五項控制已獨立核對於
> [收據](../../Tests/Hardening/floating-quantization-native-acceptance-2026-12-06.json)。八項14來源／Core-only／剝除／無反向相依圖不變；新參考測試僅原生Linux，Windows／
> macOS Focused分開。無新增相依／C ABI／wire變更；任意實數端點／物理／實機／正式環境／
> 完整複製仍開放。

> **✅ 產生式浮點量化綁定 — 四組Linux已驗收：**
> 標準反射明確以floating_quantization綁定float32／float64／float32x3，精確整數端點／1..24或53
> 位元／常數沿用已驗收有理數編解碼器。危險key／型別／範圍／精度於原子發布前拒絕，舊quantization
> 維持整數用途，未選用時標準契約／標頭位元組不變。實際產生式成員共用無配置noexcept來源預檢，於
> payload配置前拒絕錯誤，沿用精確計費／編解碼／自有未知欄位／缺席／實際ACK政策／四入口輸出別名配置
> 回滾。有損量化沿用精確有理數捨入，選項改變ContractHash而非Bytes Schema；主機明確確認綁定並遷移ID／版本。
> [驗證](../../Tests/Network/generated-quantized-validation.md)於 `ead37793` 手動
> [Action 47614411888](https://github.com/jimlee1972/Nexora/actions/runs/47614411888) 通過1240次必要執行（986一般＋254Focused），必要案例零跳過／失敗／錯誤。
> 四組Linux實際Clang／編譯標頭／身分、768筆獨立Python Fraction／IEEE位元／FNV／PRSN、真實反射後
> 符合既有整數與raw浮點已驗收標頭雜湊、搬移重排／畸形規格／原子失敗／契約區別／不隱含選用、三種
> 無配置預檢與範圍拒絕／四入口配置回滾／別名皆通過。實際產生式UDP／DTLS可靠事件／兩OS程序通過完整
> 獨立代碼位元組與型別還原／雙向50,000位元組與空內容／提交重設屏障／舊Epoch／實際ACK／遺失壓力MTU／
> 新鮮stdin PSK。十份ZIP／JUnit／SDK／既有新增proof與364個標準雜湊（162項輸入）／五項控制已獨立核對
> 於[收據](../../Tests/Hardening/generated-quantized-native-acceptance-2026-12-06.json)；Clang驅動／標頭／反射身分符合來源／JUnit／產物，不宣稱完整toolchain鎖定。
> 八項14來源／Core-only／剝除／無反向相依圖不變，參考測試僅原生Linux、Windows／macOS Focused分開。
> 無新增相依／C ABI／wire／World效果；完整型別屬性／政策探索／PredictionState／物理／任意實數端點／
> 實機／正式環境／完整複製仍開放。

> **✅ 可靠角色複製Session — Linux Client已驗收：**
> 可選、呼叫執行緒、不可移動CharacterReplicationSession擁有單一預測器／權威並獨占借用RMC，
> 角色／步長／1..1024容量不可變，分別保留一個待處理工作與自有事件。預測／權威／心跳先暫存，
> Queue接受後無例外發布；失敗完整保留狀態／歷史／識別／工作／通道供重試。明確接收套用／目前世界
> 重播、保留容量複製／無配置解碼取事件、初始同ACK心跳、嚴格新於自身與通道Bind／內外Epoch沿用
> NPC1／NPR1。主機負責已認證路由／速率／Tick設定／目前快照版本就緒／IO時鐘／World效果。
> [驗證](../../Tests/Runtime/character-session-validation.md)於 `3132673e` 手動
> [Action 47619427044](https://github.com/jimlee1972/Nexora/actions/runs/47619427044) 通過1254次必要執行（1000一般＋254Focused），必要案例零跳過／失敗／錯誤。
> 兩組Linux Client通過2048步延遲實際通道／原始馬達地板牆面跳躍蹲姿串流就緒重播、五項配置發布
> 掃描／完整回滾與原樣重試／無配置解碼取事件／保留容量複製、768筆獨立整數位元完整NPC1／NPR1／
> 負零與次正規／完整識別與狀態／六種地面／八種旗標／心跳保留工作。實際UDP／DTLS／兩OS程序通過
> 128輸入／雙世代、完整獨立權威與重播、初始心跳／保留訊息／重設就緒屏障／內外舊Epoch／自有狀態／
> 遺失壓力MTU／新鮮私有stdin PSK。Headless僅圖形證據，原生旗標為假。十份ZIP／來源配方／Jobs／
> JUnit／Logs／SDK／既有新增proof與370標準雜湊（175輸入）／五項控制已獨立核對於[收據](../../Tests/Hardening/character-session-native-acceptance-2026-12-06.json)。
> Network14來源Core-only／Bridge2來源／無反向相依／八項剝除圖不變，參考測試僅原生Linux，
> Windows／macOS Focused分開。無新增模組相依／C ABI／wire／World效果；無Renderer專用物理／Jolt／
> 歷史Rollback／Root外力權威／非Linux／實機／正式環境／完整M6仍開放。

> **✅ 產生式Boolean／UTF-8成員 — 四組Linux已驗收：**
> 標準反射明確以boolean／utf8綁定bool／std::string至既有Bytes Schema，Boolean恰為0或1單位元組，
> UTF8需maximum_bytes0..65536／整體wire計費；存在空字串、false、缺席、必填、自有未知欄位及政策沿用。
> 無配置Scalar驗證拒絕過長編碼／孤立截斷續接／Surrogate／超出10FFFF；合法NUL／BOM／非字元／組合
> 位元組不變，不正規化或繪製。所有存在字串於payload配置前預檢，字串與四入口完整型別輸出先暫存再
> 發布；既有產生式契約／標頭位元組不變，主機確認綁定型別選項並遷移Schema ID／版本。
> [驗證](../../Tests/Network/generated-text-validation.md)於 `58303f64` 手動
> [Action 47622632039](https://github.com/jimlee1972/Nexora/actions/runs/47622632039) 通過1282次必要執行（1028一般＋254Focused），必要案例零跳過／失敗／錯誤。
> 四組Linux實際Clang／編譯標頭／身分、1,112,064個Scalar／畸形Boolean與UTF8／額度／無配置預檢／字串
> 配置與四入口完整輸出回滾／別名／實際遠端ACK隱私與初始缺席、768筆獨立Python UTF8／FNV／PRSN完整
> 型別、三種既有已驗收編譯標頭雜湊／搬移重排／契約區別／畸形規格／原子發布皆通過。實際產生式UDP／
> DTLS可靠事件／兩OS程序通過完整獨立payload與型別位元組／雙向50,000位元組與空事件／提交重設屏障／
> 舊Epoch／自有狀態／實際ACK／遺失壓力MTU／新鮮私有stdin PSK。十份ZIP／來源配方／Jobs／JUnit／Logs／
> SDK／既有新增proof與377標準雜湊（182輸入）／五項控制已獨立核對於[收據](../../Tests/Hardening/generated-text-native-acceptance-2026-12-06.json)；Clang驅動／
> 標頭／反射身分符合來源／JUnit／產物，不宣稱完整toolchain鎖定。Network14來源Core-only／八項剝除／
> 無反向相依不變，參考測試僅原生Linux，Windows／macOS Focused分開。無新增相依／C ABI／PRSN／World
> 效果，主機負責認證效果IO；完整型別屬性／PredictionState／RPC／非Linux／實機／正式環境／完整複製仍開放。

> **✅ 可靠RPC方法派送 — 四組Linux已驗收：**
> RpcDispatchStream擁有有界不可變排序方法／方向／擁有權／型別契約與Schema Registry及本機角色，
> 標準FNV一致性戳記與自有呼叫沿用NRE1／PRSN／NRC1。來源與接收先暫存再可靠接受，無例外發布；
> 無配置結構角色擁有權Registry參數預檢，明確由主機取出、型別解碼、重查目前世代擁有權、效果處理、
> Commit及精確遠端ACK；失敗原樣重試而不重做效果。未取呼叫時ACK仍可前進，自有參數戳記跨重設存活。
> 重連／更換Dispatcher或Registry須協調新Epoch，非自動認證協商，無回呼／IO／工作者／World寫入。
> [驗證](../../Tests/Network/rpc-dispatch-validation.md)於 `4e29cfef` 手動
> [Action 47627490586](https://github.com/jimlee1972/Nexora/actions/runs/47627490586) 通過1310次必要執行（1056一般＋254Focused），必要案例零跳過／失敗／錯誤。
> 四組Linux實際Clang Boolean與UTF8參數／獨立Registry與Schema參考／512次雙向型別處理／多方法方向／
> 預設擁有權拒絕原樣重試／契約不符／64方法1024欄位／額度／無配置／四項配置回滾／完整狀態／精確ACK
> 佇列重試／未取呼叫時ACK／終值識別、768筆獨立Python巢狀RPC／FNV／PRSN／NRE1／NRC1完整參數ACK，
> 及實際UDP／DTLS／兩OS程序通過完整Registry方法目標參數／擁有權拒絕重試／型別解碼／雙向50,000
> 位元組與空內容／提交重設就緒屏障／舊Epoch／自有狀態／遺失壓力MTU／新鮮私有stdin PSK。一般Schema
> 結構檢查不取代主機效果前的型別語意拒絕。十份ZIP／來源配方／Jobs／JUnit／Logs／SDK／既有新增proof
> 與383標準雜湊（188輸入）／五項控制已獨立核對於[收據](../../Tests/Hardening/rpc-dispatch-native-acceptance-2026-12-06.json)，保留共用實際Clang／標頭／反射身分。
> Network14來源Core-only／八項剝除／無反向相依不變，無新增相依／C ABI／舊格式／World效果，參考僅
> 原生Linux，Windows／macOS Focused分開。主機負責綁定協議Schema遷移、認證速率、目前世代擁有權、
> 效果IO；完整方法函式Codegen／請求回覆／不可靠逾時／速率Hosting／非Linux／實機／正式環境／完整RPC
> 複製仍開放。

> **✅ RPC型別綁定產生 — 四組Linux已驗收：**
> 明確可選rpc_registry從實際Clang事件Codec產生有界排序不可變方法表與直接型別Prepare／Decode；
> 完整正規化Codec／相對標頭／明確版本經SHA-256取前8位元組小端序型別一致性契約，涵蓋Bytes Schema
> 雜湊以外語意選項。完整描述及目前Epoch Registry ID方法目標檢查／擁有暫存強輸出，無隱含佇列認證
> 效果回呼ACK；主機仍須明確處理目前世代擁有權／效果Commit／協調新Epoch。未啟用模型及四份舊實際
> 編譯產生標頭位元組不變。[驗證](../../Tests/Network/generated-rpc-validation.md)於 `b882d014` 手動
> [Action 47630951650](https://github.com/jimlee1972/Nexora/actions/runs/47630951650) 通過1338次必要執行（1084一般＋254Focused），必要案例零跳過／失敗／錯誤。
> 四組Linux實際編譯方法表型別消費者（含RpcCall與std名稱遮蔽）／獨立型別契約Schema Registry參考／
> 512次雙向明確處理／真實
> 巢狀封包精確ACK／擁有權拒絕原樣重試／無配置Take／兩事件Codec空UTF8／自有舊呼叫拒絕／識別描述
> 檢查／標準Boolean與UTF8容量／兩項配置路徑不同舊輸出／完整Stream Channel回滾重試／無隱含佇列
> 方向門檻；實際Codegen64方法1024欄位／嚴格設定突變／同Bytes Schema以外版本選項契約變更／決定性
> 改名來源／四份舊標頭／原子輸出、768筆獨立Python型別契約FNV Schema Registry巢狀PRSN NRE1 NRC1
> 完整參數ACK，及實際UDP DTLS兩OS程序通過完整Registry方法目標參數型別值／擁有權拒絕重試／雙向
> 50,000位元組與空內容／提交重設就緒屏障／舊Epoch自有狀態精確ACK／遺失壓力MTU／新鮮私有stdin PSK。
> 十份ZIP來源配方Jobs JUnit Logs SDK既有新增proof／實際Clang身分與389標準雜湊（194輸入）五控制
> 已獨立核對於[收據](../../Tests/Hardening/generated-rpc-native-acceptance-2026-12-06.json)；共用編譯器反射來源身分與GeneratedText一致。原生案例僅Linux，
> Windows macOS Focused分開。Network14來源Core-only八剝除無反向相依／模組依賴C ABI舊格式不變，
> 無本機Configure／編譯／Codegen／原生執行。完整函式AST標記探索／自動效果綁定／請求回覆／不可靠
> 逾時／速率Hosting／非Linux／實機／正式環境／完整RPC複製仍開放。

> **✅ 可靠RPC公平扇出 — 四組Linux已驗收：**
> RpcFanout完整無配置預檢再暫存複製各Peer固定呼叫，每次明確Pump最多輪替Submit一次，只對壅塞
> 有界重試／其餘終止；唯一借用Peer與不具認證意義標籤、遞增Cycle、自有純量事件／無配置Take、
> Begin及Submit例外完整狀態、Cancel保留已發布事件Cycle與已接受Peer工作。遠端ACK仍各Peer獨立，
> 無隱含回呼IO認證型別／目前世代擁有權／效果Commit，主機負責生命週期。
> [驗證](../../Tests/Network/rpc-fanout-validation.md)於 `226ccb4b` 手動
> [Action 47634685559](https://github.com/jimlee1972/Nexora/actions/runs/47634685559) 通過1366次必要執行（1112一般＋254Focused），必要案例零跳過／失敗／錯誤。
> 四組Linux實際型別壅塞Peer公平性／其他Peer先完成／固定原始資料待精確ACK重試／修改輸入不影響／
> 256輪另512次完整型別處理／已持事件無配置Take／Epoch、64Offer與4MiB精確額度／有界次數／取消／
> 終止拒絕／兩項配置路徑完整狀態與精確重試／終值識別通過。獨立編譯程序吻合768組Python批次排程
> 額度次數取消事件帳本／完整u64識別／FNV Registry Schema／接受的完整巢狀PRSN NRE1 NRC1封包ACK。
> 實際單伺服器埠UDP DTLS兩客戶端三OS程序通過明確接納及Router Pump／完整Registry方法Epoch ID
> 目標參數／實際產生型別解碼／暫停第一Peer解碼ACK／另一Peer先完成／固定資料待精確ACK重試／
> 明確效果Commit。四筆對外呼叫處理並實際ACK後關閉子0，剩餘子1仍完成新C2S RPC／預設擁有權拒絕
> 原樣信任重試／型別效果Commit精確ACK，再關閉父並回收子及佇列；真實遺失壓力MTU／每連線新鮮
> 私有stdin PSK／較早完成暫存訊息先於新就緒訊息的決定性檢查已通過。十ZIP來源配方Jobs JUnit Logs
> SDK既有新增proof／共用實際Clang身分與395標準雜湊（200輸入）五控制已獨立核對於[收據](../../Tests/Hardening/rpc-fanout-native-acceptance-2026-12-06.json)。
> Network14來源Core-only八剝除無反向相依／模組依賴C ABI舊格式不變，無本機Configure編譯Codegen原生
> 執行；案例僅Linux，Windows macOS Focused分開。完整全域Hosting／函式AST標記／請求回覆／非Linux
> ／實機／正式環境／完整RPC複製與父任務仍開放。

> **✅ 呼叫端時鐘RPC接收額度 — 四組Linux已驗收：**
> 複製不可變總量／各方法呼叫位元組額度最多65範圍，舊建構子無限制／登錄線路舊列舉不變；完整預檢
> 後無配置RateLimited，僅可靠接收成功扣一次，拒絕例外ACK舊呼叫不扣。呼叫端遞增毫秒時鐘／整數
> 小數／MAX防溢位／自有狀態／新Epoch重設；主機保留完整輸入依序重試且持續處理ACK，型別拒絕仍扣。
> 無隱含IO執行緒認證效果Commit。[驗證](../../Tests/Network/rpc-admission-validation.md)於
> `02294af7` [手動Action 47639369254](https://github.com/jimlee1972/Nexora/actions/runs/47639369254)通過1394次必要執行（1140一般＋254Focused），零必要
> 跳過失敗錯誤。512次真實產生型別呼叫／完整封包精確範圍扣款／擁有權原樣重試／舊呼叫ACK不扣／
> 明確Commit／MAX與Epoch、65範圍上下界／333-334ms小數／位元組邊界／未列方法／額度耗盡且持有
> 呼叫時雙向ACK／型別拒絕仍扣／預檢優先／兩項配置失敗完整狀態重試通過。768組獨立Python有理數
> 額度模型2304筆精確狀態時鐘整數小數計數待確認義務／FNV Registry及PRSN-NRE1-NRC1封包實際ACK，
> 實際編譯Channel型別處理吻合，含倒退相同MAX與永久超額。實際UDP DTLS兩OS程序／雙向50000空
> 參數／主機Commit釋放障壁／Epoch2／預設擁有權拒絕可信原樣重試／呼叫端時鐘／遺失壓力MTU私有
> PSK／有界完整Data暫存且ACK獨立前進通過。十ZIP來源Recipe工作JUnit日誌SDK共享實際Clang全部
> 新舊證據與401標準雜湊（206輸入）五控制於[收據](../../Tests/Hardening/rpc-admission-native-acceptance-2026-12-06.json)獨立核實；Network14個Core-only來源
> 八剝除無反向相依C ABI Codegen身分不變。無本機Configure編譯Codegen原生執行；原生案例限Linux，
> Windows macOS Focused另列。完整全域Hosting函式AST請求回覆非Linux實機正式環境完整RPC與父任務仍開放。

> **✅ 根旋轉軌跡 — Linux Client已驗收：**
> RootRotationTrack擁有2至4096正規化規範四元數Keys，或實際壓縮姿態Joint0端點／單幀靜止曲線；
> 暫存Build與複製配置失敗完整回滾、自有複製、Move清空來源。不可變無配置最短弧區間Delta消除Q0，
> 依序組合不可交換循環旋轉，最多百萬循環／兩搜尋20冪次步驟／規範FNV無新格式。主機負責時鐘
> 座標目前朝向一次套用與可見根旋轉移除，無隱含Actor Motor SE3 Warp GPU。
> [驗證](../../Tests/Animation/root-rotation-validation.md)於 `a36b573d`
> [手動Action 47641863751](https://github.com/jimlee1972/Nexora/actions/runs/47641863751)通過1400次（1146一般＋254Focused），必要案例零跳過失敗錯誤。
> 兩組Linux Client通過2048解析旋轉及不可交換切分／量化NPS1參考區間／百萬循環／實際Joint0
> 來源不變／自有複製Move指紋單幀、4096Keys與1,048,576壓縮樣本上限／最短最長duration／上下界
> 無配置取樣／規範巨大四元數／三項完整配置失敗回滾。1024組編譯程序吻合獨立Python三階矩陣
> Rodrigues插值整數矩陣冪次絕對朝向區間／完整四元數與拒絕／NPS1識別幀Joint長度與有號根係數
> ／規範自訂Keys FNV，含不可交換循環百萬循環與相同負數反向超界時鐘。保留Animation9來源
> Foundation-only／Bridge3／八實際剝除相依圖；Headless僅相依圖。十ZIP來源Recipe工作JUnit日誌
> SDK全部新舊精確證據共享編譯器身分與404標準雜湊（23輸入）五控制於[收據](../../Tests/Hardening/root-rotation-native-acceptance-2026-12-06.json)核實。
> 無本機Configure編譯Codegen原生執行、無新SDK模組相依C ABI NPS1。Runtime朝向可見根整合／SE3
> 目標Rotation Warp／GPU反向圈數／非Linux實機正式環境完整V2-M8與父任務仍開放。

> **✅ 固定根旋轉目標視窗 — Linux Client已驗收：**
> RootRotationWarp擁有固定軌跡視窗／正規化世界端點，最短規範左修正Smoothstep路徑於截止對齊目標，
> 消去視窗外修正並保留精確原始局部前後增量／不重播目標修正／邊界新增角速度零。不可變無配置有界
> 取樣、暫存Bind與複製配置失敗完整回滾、自有複製Move清空來源／來源雜湊不含目標視窗；主機掌管
> 世界朝向Anchor時鐘一次套用可見根移除SE3碰撞速度。[驗證](../../Tests/Animation/rotation-warp-validation.md)
> 於 `72651d85` [手動Action 47644806452](https://github.com/jimlee1972/Nexora/actions/runs/47644806452)通過1406次（1152一般＋254Focused），零必要跳過失敗錯誤。
> 兩組Linux Client通過2048不可交換切分目標／精確視窗外增量／邊界角速度／固定自有來源複製Move／
> 零修正半圈／實際壓縮根；界限無配置Bind複製兩配置路徑完整回滾4096Keys百萬循環巨大四元數極小
> 視窗。1024組編譯程序吻合獨立三階矩陣Rodrigues插值整數矩陣冪次左路徑世界目標完整四元數拒絕／
> 精確視窗外值中繼資料FNV原始NPS1參考。保留Animation9來源Foundation-only／Bridge3／八實際剝除
> 無反向相依圖；Headless僅相依圖。十ZIP來源Recipe工作JUnit日誌SDK全部新舊精確證據共享編譯器
> 身分與407標準雜湊（26輸入）五控制於[收據](../../Tests/Hardening/rotation-warp-native-acceptance-2026-12-06.json)核實。無本機Configure編譯Codegen原生執行，
> 無新SDK模組相依C ABI NPS1；無隱含Actor世界Motor變更／動態Retarget事件IO工作GPU。Runtime
> 朝向可見根整合／SE3動態Retarget GPU非Linux實機正式環境完整V2-M8與父任務仍開放。

> **✅ 角色朝向Runtime整合 — Linux Client已驗收：**
> OrientedCharacterRuntime整合既有角色Motor／姿態歷史與固定根旋轉Warp，世界朝向一次套用並鎖定
> 可見局部根旋轉。所有可能失敗工作於既有Tick前暫存，成功後僅無例外Frame／朝向發佈；配置失敗
> 或拒絕保留Actor朝向歷史時鐘Tick並可同Tick重試，不額外整份複製Owner。Hold消耗Tick但凍結姿態
> 時鐘朝向清除速度不追補，零時間精確保留朝向；轉場中斷根移除Seek重綁Fence平移專用Retarget。
> 主機另外明確發佈World變換並保留Scale，此為獨立交易；Y-up膠囊維持原樣，碰撞限制平移時旋轉
> 仍依時鐘前進。[驗證](../../Tests/Runtime/oriented-character-validation.md)於 `ad96a66a`
> [手動Action 47649358340](https://github.com/jimlee1972/Nexora/actions/runs/47649358340)通過1412次（1158一般＋254Focused），零必要跳過失敗錯誤。兩組Linux
> Client通過2048實際壓縮姿態Warp Motor地板World回放／可見根鎖定自有Palette複製Move／Hold零時
> 轉場中斷Fence碰撞；512關節界限原始根與Unit檢查矩陣Motor溢位完整Bind Tick轉場複製配置失敗
> 全狀態回滾同Tick重試。1024編譯程序4096觀測吻合獨立矩陣Rodrigues整數冪次原始NPS1根係數／
> 子TRS完整Palette實際Motor Hold時鐘截止目標完整含Scale World矩陣參考。保留Animation9來源
> Foundation-only／Bridge3／八剝除無反向相依圖；Headless僅相依圖。十ZIP來源Recipe工作JUnit日誌
> SDK全部新舊精確證據共享編譯器身分與412標準雜湊（37輸入）五來源控制於[收據](../../Tests/Hardening/oriented-character-native-acceptance-2026-12-06.json)核實。
> 無本機Configure編譯Codegen原生執行，無新SDK模組相依C ABI NPS1；旋轉Retarget／SE3角向物理／
> 正式Graph Cook GPU非Linux實機正式環境完整V2-M8與父任務仍開放。


> **✅ 旋轉目標播放中更新 — Linux Client已驗收：**
> 明確RootRotationWarp Retarget從實際世界朝向重設剩餘視窗，保留來源與原截止時間；最短左修正不立即
> 跳轉同時鐘最新目標無配置Noexcept完整綁定回滾較早時域退役Bind恢復來源。Runtime驗證目前Unit朝向
> 而不變更Actor平移歷史Tick時鐘World；Hold零時精確朝向不追補Seek重綁Fence保留。僅C0連續，新修正
> 角速度從零開始；主機掌管Anchor頻率速度，平移旋轉更新與World發佈為獨立交易。
> [驗證](../../Tests/Runtime/rotation-retarget-validation.md)於 `08a39758` [手動Action 47652071617](https://github.com/jimlee1972/Nexora/actions/runs/47652071617)
> 通過1418次（1164一般＋254Focused），零必要跳過失敗錯誤；兩組Linux Client通過2048實際壓縮Motor
> World回放不可交換目標無跳轉原截止精確視窗後增量根鎖定Hold最新目標零時；無效界限完整綁定無配置
> 4096Keys百萬循環巨大四元數極小視窗Unit檢查Tick完整配置失敗回滾同Tick重試退役Seek重綁Bootstrap。
> 1024編譯程序7168觀測吻合獨立矩陣Rodrigues整數冪次重設路徑原始NPS1根子TRS完整CPU Palette／
> 實際Motor完整含Scale World參考。保留Animation9來源Foundation-only／Bridge3／八剝除圖全部舊證據；
> Headless僅相依圖。十ZIP來源Recipe工作JUnit日誌SDK新舊精確證據共享編譯器身分與414標準39領域
> 雜湊五來源控制於[收據](../../Tests/Hardening/rotation-retarget-native-acceptance-2026-12-06.json)核實。無本機Configure編譯Codegen原生執行，無新SDK模組相依C ABI
> NPS1；C++消費端須重編擴充Warp佈局。角速度連續SE3角向物理Graph Cook GPU非Linux實機正式環境
> 完整V2-M8與父任務仍開放。


> **✅ 旋轉目標更新角速度連續 — Linux Client已驗收：**
> 明確RetargetContinuous／Runtime接線使用Lie-Hermite、SO3右Jacobian與小角級數繼承修正Body角速度，
> 先算時間比率避免Subnormal視窗中間速度溢位；保留原截止來源MinimumTime自有資料，無配置Noexcept
> 完整綁定回滾，Bind／原Retarget重設零切線C0。Actor朝向平移歷史Tick時鐘World維持不變，Hold保留
> Clip導數而無牆鐘追補。[驗證](../../Tests/Runtime/continuous-rotation-validation.md)於 `0f286770`
> [手動Action 47655681968](https://github.com/jimlee1972/Nexora/actions/runs/47655681968)通過1424次（1170一般＋254Focused），零必要跳過失敗錯誤；兩組Linux
> Client通過2048實際壓縮角色Motor World回放／不可交換軸單側角速率C0反例極小角半圈；無配置4096Keys
> 百萬循環Subnormal比率同時鐘4096次C0-Bind重設／中途取樣完整回滾Tick全狀態切線配置重試。1024
> 編譯程序7168觀測吻合獨立矩陣四階Body數值導數Rodrigues原始NPS1根子TRS完整Palette Motor含Scale
> World參考，無Production Jacobian四元數乘法匯入。保留全部舊證據Animation9來源Foundation-only／
> Bridge3／八剝除圖；Headless僅相依圖。十ZIP來源Recipe工作JUnit日誌SDK新舊精確證據共享編譯器身分
> 與416標準41領域雜湊五來源控制於[收據](../../Tests/Hardening/continuous-rotation-native-acceptance-2026-12-06.json)核實。無本機Configure編譯Codegen原生執行，無新
> SDK模組相依穩定C ABI NPS1變更；C++消費端須重編佈局。連續保證限修正Clip時間及來源平滑Anchor
> 連續時的請求根角速率；Key速度跳變暫停傳送超越目標速度加速度Jerk圈數政策SE3角向物理Graph Cook
> GPU非Linux實機正式環境完整V2-M8與父任務仍開放。


> **✅ 平移與旋轉目標整合更新 — Linux Client已驗收：**
> RetargetTransform於呼叫端序列化執行緒整組發布平移與連續旋轉目標。先配置有界旋轉來源暫存，
> 既有平移更新為最後可失敗關卡，之後僅No-throw旋轉Move；配置失敗、平移溢位或到期保留兩組
> 舊綁定切線歷史時鐘Tick。早期純量單位朝向旋轉時鐘檢查無配置，整體Setter可配置；各自原截止
> 與請求修正速度不變，共同截止由Host保證。無立即移動Actor朝向或發布World。
> [驗證](../../Tests/Runtime/transform-retarget-validation.md)於 `af189155` 的
> [手動Action 47659387307](https://github.com/jimlee1972/Nexora/actions/runs/47659387307)通過1430次（1176一般＋254Focused），零必要跳過失敗錯誤。兩組
> Client通過2048實際壓縮角色Motor World回放、Hold最新整組零時間無追補退休Seek碰撞根剝除Scale；
> 雙來源與Tick完整配置掃描全狀態重試各自原截止。1024編譯程序7168觀測吻合獨立向量Hermite、
> 矩陣Body數值導數Lie-Hermite、原始NPS1完整Palette消耗位移含Scale實際World參考。保留全部
> 舊證據Animation9來源Foundation-only／Bridge3／八剝除圖；Headless僅相依圖。十ZIP來源Recipe
> 工作JUnit日誌SDK精確證據共享編譯器身分418標準43領域雜湊五來源控制於[收據](../../Tests/Hardening/transform-retarget-native-acceptance-2026-12-06.json)核實。
> 無本機Configure編譯Codegen原生執行，無SDK模組相依穩定C ABI NPS1佈局變更；須外部序列化，
> 不保證並行原子記憶體。SE3角向物理Graph Cook GPU非Linux實機正式環境完整V2-M8與父任務仍開放。

> **✅ 編排動畫旋轉根運動 — Linux Client已驗收：**
> 明確TickOriented把自有None獨立曲線壓縮根旋轉接入新選片實際區間、重播Marker進場事件中斷與
> Additive；視覺歷史前根旋轉固定Identity，平移Yaw與Motor碰撞仍獨立。零Bootstrap固定入口風格，
> Seek Reset Bind保留Tick Fence後須新零樣本。Hold零時間朝向位元舊選片時鐘不變無追補，非循環
> 端點只消耗一次。可配置暫存Owner Actor朝向事件Palette Layer，拒絕失敗全狀態重試。
> [驗證](../../Tests/Runtime/authored-rotation-validation.md)於 `9e526538` 的
> [手動Action 47662719009](https://github.com/jimlee1972/Nexora/actions/runs/47662719009)通過1436次（1182一般＋254Focused），零必要跳過失敗錯誤；2048實際
> 壓縮獨立來源Motor World循環端點中斷Clone Hold零時間Marker Additive碰撞Scale回放，4096Frame
> 單位風格配額Motor檢查完整Bind Tick配置掃描。1024編譯情境9216觀測吻合獨立矩陣內插整數冪非單位
> 來源起點原始NPS1事件枚舉明確Yaw平移完整Palette含Scale實際World。十ZIP來源Recipe工作JUnit
> 日誌SDK精確證據共享編譯器身分420標準45領域雜湊五控制於[收據](../../Tests/Hardening/authored-rotation-native-acceptance-2026-12-06.json)核實。保留全部舊證據
> Animation9來源Foundation-only Bridge3八剝除圖；Headless僅相依圖。無本機Configure編譯Codegen
> 原生執行；C++ Clip Frame消費端須重編，穩定C ABI NPS1 Animation數學模組圖不變。非Linux此入口
> 實機正式環境自動Graph Cook GPU完整V2-M8與父任務仍開放。

> **✅ 狀態機旋轉根運動 — Linux Client已驗收：**
> 明確狀態機TickOriented先檢查單位Host朝向並暫存，完整圖Player成功後才一起發布狀態停留循環
> 參與Trigger Actor朝向。單位朝向前檢查無配置；配額Motor風格配置拒絕保留全狀態歷史同Tick重試。
> 優先序ID精確Int64最低停留正規化退出Marker AnyState前次完成Hold零時間明確Yaw碰撞根剝除不變。
> [驗證](../../Tests/Runtime/state-rotation-validation.md)於 `7ac65e5b` 的
> [手動Action 47665898177](https://github.com/jimlee1972/Nexora/actions/runs/47665898177)通過1442次（1188一般＋254Focused），零必要跳過失敗錯誤；2048圖對
> 明確Player壓縮獨立來源Motor World回放、落選Trigger自重入中斷Clone Additive碰撞Scale與完整圖
> Player Marker過場配置掃描單位配額Motor風格Reset Rebind Fence。1024編譯情境10240觀測吻合獨立
> 純量圖決策停留Trigger鎖存矩陣循環原始NPS1事件明確Yaw Motor完整Palette含Scale實際World；
> 程序測零視覺混合，原生對照驗證活動中斷Additive歷史。十ZIP來源Recipe工作JUnit日誌SDK精確證據
> 共享編譯器身分422標準47領域雜湊五控制於[收據](../../Tests/Hardening/state-rotation-native-acceptance-2026-12-06.json)核實；全部舊證據Animation9來源
> Foundation-only Bridge3八剝除圖保留，Headless僅相依圖。無本機Configure編譯Codegen原生執行。
> 原入口公開佈局型別決策循環Trigger邏輯Animation數學Runtime既有Player模組圖C ABI不變；非Linux
> 此狀態入口實機正式環境一般Graph Cook GPU完整V2-M8與父任務仍開放。

> **✅ 角色與 World 整組發布 — Linux Client已驗收：**
> TickWorld暫存朝向圖Player Actor四元數，既有強World::SetTransforms單根寫入為最後可失敗關卡，
> 成功後才No-throw提交；保留Scale子Local兄弟資料，發布實際碰撞位移，零時間Hold可同步過期視覺。
> 拒絕晚期Unloading配置失敗保留全Scene圖鎖存歷史Actor朝向Tick，同Tick重試。無額外Graph Clone
> World複製存借用；限根且Host對應序列化。[驗證](../../Tests/Runtime/state-world-validation.md)
> 於 `9a646464` 的[手動Action 47670622378](https://github.com/jimlee1972/Nexora/actions/runs/47670622378)通過1448次（1194一般＋254Focused），零必要跳過
> 失敗錯誤；2048Motor Play World對照根子Affine Sentinel Scale全Scene Marker Layer Clone Hold
> 零時間真牆外力速度回放，完整配置掃描由對照配置計數證實至少3次最終World關卡失敗後全回滾同Tick
> 重試，晚期生命週期單位ID父TRS配額Motor風格Fence。1024編譯情境10240觀測吻合獨立圖NPS1矩陣
> 循環事件Trigger停留完整Palette根子含Shear Affine World兄弟TRS元件活動生命週期；程序只調用
> TickWorld無另行發布，零視覺混合由原生活動歷史對照補足。十ZIP來源Recipe工作JUnit日誌SDK精確
> 證據共享編譯器身分424標準49領域雜湊五控制於[收據](../../Tests/Hardening/state-world-native-acceptance-2026-12-06.json)核實。全部舊證據Animation9來源
> Foundation-only Bridge3八剝除圖保留，Headless僅相依圖；無本機Configure編譯Codegen原生執行。
> 原入口佈局型別核心Runtime寫入Player Animation數學模組C ABI不變；非根非Linux接線實機正式
> 環境一般Graph Cook GPU完整V2-M8與父任務仍開放。


> **✅ 雲端 CPU 動畫 Runtime — Linux／Windows／macOS 模型已驗收：**
> 六組Focused Modular／Monolithic各通過18個既有CPU模型／獨立程序案例，九個根旋轉／Warp／
> 朝向角色／重定向／Authored狀態／World產生器，新增108次；`e309b5ed` 的
> [手動驗收](https://github.com/jimlee1972/Nexora/actions/runs/47676011714)通過1556次（1194一般＋362Focused），零必要跳過失敗錯誤。
> 原52原生／23離線Metal證據、一般Linux配置掃描／整Scene圖回滾／同Tick重試與八剝除圖保留。
> 十ZIP來源Recipe工作JUnit原始日誌SDK新舊精確證據、原生註冊表、實際編譯器中繼資料探測與
> 產生器身分、432標準71領域雜湊五控制於[收據](../../Tests/Hardening/cpu-platform-native-acceptance-2026-12-06.json)核實；量測身分不代表完整釘選工具鏈。
> 三輪診斷失敗保留，最終修正完整來源通過；最後Actor／World關卡前備妥owning optional，
> 成功後僅靜態NoThrow搬移賦值，公開API佈局不變。整合註明既有PR988音訊宣告修補，原認領不變。
> 兩個純雜湊原樣移至常駐Runtime，Windows DLL保持Asset Pipeline關閉，不啟用資源IO或新相依。
> 無本機編譯執行；非Linux配置失敗／非根World／實機／正式內容／一般Graph Cook GPU／完整
> V2-M8與父任務仍開放。


> **✅ Monolithic CPU 配置失敗 — Linux／Windows／macOS 已驗收：**
> 三平台Monolithic各通過9項既有界限／配置／完整狀態回滾與同Tick重試案例，新增27次；
> `810bde0f` 的[手動Action 47678759290](https://github.com/jimlee1972/Nexora/actions/runs/47678759290)通過1583次（1194一般＋362Focused＋27Faults），
> 零必要跳過失敗錯誤，原1556次全部保留。StateWorld要求正數核心配置及圖準備後至少3個最後
> World配置失敗，保留完整Scene圖Actor朝向歷史Tick並同Tick復原。精確9證據圖／13ZIP來源
> Recipe工作JUnit原始日誌SDK新舊證據／編譯器中繼資料／435標準75領域雜湊五控制於
> [收據](../../Tests/Hardening/cpu-fault-native-acceptance-2026-12-06.json)核實。引擎Fixture Oracle警告API佈局模組圖不變，無本機原生執行；
> 僅一般global-new途徑，非Linux Modular／DLL／dylib／全部配置途徑／實機／正式內容／一般
> Graph Cook GPU／完整V2-M8及父任務仍開放。

> **✅ Motion Matching 選定根旋轉——雲端參考驗收通過（2026-12-06）：**
> 預設關閉的壓縮根旋轉擷取只回傳選定 incoming 區間 local-right 差量，並在中斷混合歷史／palette
> 前清除視覺根旋轉。實際角色／motor 暫存 actor／q／時鐘後共同發佈，保留零時間／hold／終點
> 朝向位元與失敗同 tick 重試。[驗收說明](../../Tests/MotionMatching/matched-rotation-validation.md)於
> `0cb5e90c` 的[手動 Action 47683816580](https://github.com/jimlee1972/Nexora/actions/runs/47683816580)通過1,604次必要執行（一般1,200＋聚焦374＋
> Monolithic 配置失敗30），13個選定工作無略過／失敗／錯誤。13份 ZIP／來源／recipe／JUnit／
> registry／log／SDK／編譯器身分、所有新舊精確證明與437份 canonical 雜湊（選定旋轉91份輸入）
> 均獨立核對。raw-NPS1／純量搜尋／矩陣循環／完整 palette／實際 motor／手動 World 程序核對
> 11,264筆觀察；原生控制回放涵蓋2,048情境及啟用中的中斷混合。舊預設、穩定 C ABI、NPS1／NXMF1／
> 來源戳記、搜尋政策與模組相依保留；C++ config／frame／巢狀 owner 佈局改變，使用端須一起重建。
> 見[來源收據](../../Tests/Hardening/matched-rotation-native-acceptance-2026-12-06.json)。DLL／dylib 配置攔截、
> 朝向觀察回饋、Motion Matching 交易式 World 發佈、GPU matching、實機／品質／效能及完整 M8／GFX／
> 父任務維持開放；整體進度不變。

> **✅ Motion Matching 交易式 World 發佈——雲端參考驗收通過（2026-12-06）：**
> 限根節點 TickWorld 暫存實際碰撞解算後 actor 位置、朝向、播放／歷史與輸出，再於 ready／hold
> 路徑將既有 World.SetTransforms 放在最後可能失敗的步驟。完整配置失敗掃描要求正的實際非 World
> 核心配置計數，且兩路徑各至少三次更晚的 World 失敗；場景／owner／actor／q／歷史／時鐘／tick
> 回復與同 tick 重試通過。保留縮放、子節點局部姿態／階層／sibling／生命週期與含 shear 的完整
> 後代 affine。[驗收說明](../../Tests/MotionMatching/matched-world-validation.md)於 `666e602a` 的
> [手動 Action 47687285152](https://github.com/jimlee1972/Nexora/actions/runs/47687285152)通過1,625次必要執行（一般1,206＋聚焦386＋Monolithic 配置失敗33），
> 13個選定工作無略過／失敗／錯誤。13份 ZIP／來源／recipe／JUnit／registry／log／SDK／編譯器
> 身分、所有新舊精確證明與439份 canonical 雜湊（World 發佈93份輸入）均獨立核對。原生控制
> 涵蓋2,048情境；只呼叫實際 TickWorld 的 raw-NPS1／純量搜尋／矩陣循環／root-child affine
> 獨立程序核對1,024組輸入／11,264筆觀察。公開佈局、純搜尋／數學／Runtime writer、C ABI／封包／
> 來源戳記及模組圖保留；C++ bridge 須連結對應重建版本。見[來源收據](../../Tests/Hardening/matched-world-native-acceptance-2026-12-06.json)。
> 朝向觀察回饋、非根節點、DLL／dylib 配置攔截、GPU／實機／品質／效能／完整 M8／GFX 與父任務
> 維持開放；整體進度不變。

> **✅ 根旋轉中立特徵與朝向觀察——雲端參考驗收通過（2026-12-06）：**
> 明確的根旋轉中立烘焙與先驗證原始根四元數的階層觀察，接到實際朝向觀察式角色及根節點
> World 交易。保留前次可見間隔、unit／style／mode 防護、hold 查詢略過、雙重 tick fence 與
> 完整狀態重試；所有外層可見姿態／擁有式輸出準備先於最後 World 寫入。保留舊 NXMF v1／flags0
> 精確位元組；明確 v2／flags1 記錄新模式，未知／錯誤組合／CRC／數量／來源拒絕維持交易性。
> C++ layout 使用端須重建；數值表 FNV 不代表模式或認證。純搜尋／Animation 數學／Runtime writer／
> C ABI／NPS1／來源戳記／模組不變。[驗收說明](../../Tests/MotionMatching/oriented-observation-validation.md)
> 於 `fd75c391` 的[手動 Action 47693449727](https://github.com/jimlee1972/Nexora/actions/runs/47693449727)通過1,646次必要執行（一般1,212＋聚焦398＋
> Monolithic 配置失敗36），13個選定工作無略過／失敗／錯誤。13份 ZIP／來源／recipe／JUnit／
> registry／log／SDK／編譯器身分、所有新舊精確證明與441份 canonical 雜湊（特徵／owner95份輸入）
> 均獨立核對。原生控制涵蓋2,048個啟用混合情境；實際 observed-TickWorld 獨立程序核對1,024組
> 輸入／11,264筆觀察，含 raw-NPS1／v1-v2 封包 CRC-FNV／階層特徵／有限差分／精確純量搜尋／
> 根矩陣／完整 palette／World。ready／hold 完整配置掃描各要求正核心計數與至少三次更晚
> World 失敗。見[來源收據](../../Tests/Hardening/oriented-observation-native-acceptance-2026-12-06.json)。
> 非根節點／一般正式整合／GPU／品質／效能／實機／DLL-dylib 配置攔截／完整 M8／GFX／父任務
> 維持開放；整體進度不變。

> **✅ NavMesh 跟隨角色／World 交易——Linux 雲端參考已驗收（2026-12-06）：**
> 選用 TickWorld 先準備既有曲面跟隨決策、實際碰撞落點角色／motor／cursor、擁有式 frame 與
> tick，最後才經 strong World.SetTransforms 寫入。父節點為空且有效 TRS 的目的節點檢查先於配置；
> 保留旋轉／縮放／完整子節點 affine／無關場景資料，ready／hold 拒絕可完整相同 tick 重試。
> 舊 Tick／coordinator、AI／Runtime 邊界、owner／frame layout、C ABI／NXNM 與移動權威不變。
> [驗收說明](../../Tests/Runtime/navmesh-world-validation.md)於 `353b8241` 的
> [手動 Action 47698296235](https://github.com/jimlee1972/Nexora/actions/runs/47698296235)通過1,652次必要執行（一般1,218＋保留聚焦398＋保留 Monolithic
> 配置失敗36），13個選定工作無略過／失敗／錯誤。13份 ZIP／來源／recipe／JUnit／registry／log／
> SDK／編譯器身分、新舊精確證明與443份 canonical 雜湊（導航 owner36份輸入）均獨立核對。
> 兩組 Linux client 涵蓋2,048個實際檔案／Core／碰撞明確發布控制、L形轉角／到達／需求／過期
> 暫停；ready／hold 計數配置掃描各至少三次更晚 World 失敗。獨立程序1,024組輸入／10,240筆
> 觀察核對獨立純量地板／牆碰撞與根／子 affine 矩陣、鏡像縮放／local／sentinel／階層／元件／
> 生命週期。見[來源收據](../../Tests/Hardening/navmesh-world-native-acceptance-2026-12-06.json)。保留 Windows／macOS CPU-animation／GPU／離線
> Metal／失敗回復回歸不代表其導航 owner 已驗收。coordinator 批次交易、action／root-motion
> 協調、實機／非 Linux 導航 owner／正式品質／完整 V2-M7／GFX／父任務維持開放。

> **✅ 導航目標接到 World 根節點——Linux 雲端參考已驗收（2026-12-06）：**
> 選用 UpdateWorld 先檢查完整逐次對應：互異 agent／角色／父節點為空且有效 TRS 的根節點，
> 先於配置批次儲存／收集／變更。保留既有非同步目標、deny-all-action 曲面、預算／合併／取消／
> 缺席／失敗閂鎖／dispatch 順序，逐角色呼叫已驗收 TickWorld。後段 Rejected 保留該 actor／root／
> follower 移動狀態，共享工作、其他角色與 coordinator tick 可前進；明列較晚 tick 重試與一般
> 部分批次例外。準備完成且無新舊請求的單角色配置測試僅屬限定證據。舊 input／frame／owner
> layout、AI／Runtime／Core／follower 演算法、C ABI／NXNM／模組不變。
> [驗收說明](../../Tests/Runtime/navigation-goals-world-validation.md)於 `f6fd85be` 的
> [手動 Action 47704062129](https://github.com/jimlee1972/Nexora/actions/runs/47704062129)通過1,658次必要執行（一般1,224＋保留聚焦398＋保留 Monolithic
> 配置失敗36），13個選定工作無略過／失敗／錯誤。13份 ZIP／來源／recipe／JUnit／registry／log／
> SDK／編譯器身分、新舊精確證明及445份 canonical 雜湊（goal／World38份輸入）均獨立核對。
> 兩組 Linux client 通過256組雙角色16-frame 舊 Update／明確 World 控制、實際檔案／Core／碰撞／
> 閘控取消、64角色 noalloc 輸入，以及準備完成 ready／hold 各至少三次更晚 World 失敗與雙場景
> 部分拒絕／較晚 tick 回復。獨立實際 producer256組輸入／6144筆觀察核對排程／計數／純量地板牆／
> hold／雙根與子 affine／local／sentinel／生命週期。見[來源收據](../../Tests/Hardening/navigation-goals-world-native-acceptance-2026-12-06.json)。
> 保留其他主機／GPU／離線 Metal／失敗回復回歸不代表其導航 owner 已驗收；實機／非 Linux owner／
> 正式品質／action-rootmotion／整批原子性／完整 V2-M7／GFX／父任務維持開放，整體進度不變。


## ✅ Self-play 環境背景工作 — 所選 Linux 已驗收

新增只依賴 Core 的 `SelfPlayEnvironmentJobs`，獨占單一環境與一個 reset／step 結果名額。
Worker 擁有輸入與結果並保留來源 epoch／tick；取消會抑制遲到輸出，環境已變動、失敗或取消後
須以較新的 epoch 重設。已登錄四組 Linux 一般 profile 的獨立同步對照、跨程序純量 oracle，
以及真實 ONNX 策略工作 → 環境工作迴圈且已通過；未宣稱本機原生執行或實機驗收。
詳見[範圍與已驗收證據](../../Tests/AI/self-play-jobs-validation.md)。
分散式訓練、正式部署與完整 V2-M7 仍開放。

✅ 來源 `c5797d9baf11098a9c606f0f526436abfcac3749` 通過手動 run `47710262206`：13個所選工作共1,674案例，含此 API 的四組 Linux 一般 profile。[收據](../../Tests/Hardening/self-play-jobs-native-acceptance-2026-12-06.json) 保留460個標準來源 hash／24項領域輸入／五項控制，以及13份獨立核對的產物。其他主機、正式部署、實機與分散式訓練仍為獨立 gate。


## ✅ 非同步 Self-play 多世界協調 — 所選 Linux 已驗收

只依賴 Core 的協調器逐世界擁有獨立策略／環境工作接口，限制註冊世界、實際尚未回收工作與
每個 host tick 的輪替服務數；策略輸入時間固定保留到推論完成，再以較晚時間提交環境步進。
取消立即抑制資料，但直到真正回收才釋放工作名額；終止／截斷／失敗狀態不會自動重設或重放。
新增非阻塞策略回收觀察接口，不變更既有 epoch／推論演算法／layout。一般 Tick 配置例外會
消耗 host tick 並可能保留先前已提交工作，明列較晚 tick 接續規則。已登錄四組 Linux 一般
profile 的同步控制、獨立程序純量／phase／預算 oracle 與真實 CPU ONNX 多世界迴圈且已通過。
詳見[範圍與已驗收證據](../../Tests/AI/self-play-orchestration-validation.md)。
實機／非 Linux 新 API、分散式訓練、正式部署與完整 V2-M7 仍開放。

✅ 來源 `b815ea8a57e7b9cd37bc390b775b31b3084d667f` 通過手動 run `47715332710`：13個所選工作共1,690案例。[收據](../../Tests/Hardening/self-play-orchestration-native-acceptance-2026-12-06.json) 保留464個標準來源 hash／28項領域輸入／五項控制、13份獨立核對產物與前一環境工作收據。新協調器僅驗收四組 Linux 一般 profile；其他主機既有範圍、實機、分散式訓練、正式部署與完整 V2-M7 仍為獨立 gate。


## ✅ Self-play 逐步資料交接 — 所選 Linux 已驗收

可選紀錄逐世界保留一份獨占 reset／step 資料，包含先前觀測、實際套用動作、真實結果與獎勵、
快取策略識別及三種邏輯來源時間；未取走資料會暫停該世界與終止回收。原生收集後的配置失敗
保留結果／動作與舊 snapshot，較晚 tick 僅重試資料交付，不重放 callback；超額為明確失敗。
預設 OFF 流程保留，新增 C++ 設定須重編消費端。NXSP v1 提供有界 LE／IEEE 格式、整包 CRC
與完整免配置解碼預檢，再建立獨占輸出；不提供傳輸／認證／session 排序／獎勵重映射或 trainer。
已登錄四組 Linux 一般 profile 的同步／預設控制、慢速消費者／計數配置失敗、獨立3414封包的
phase／純量／CRC oracle、解碼正反例與真實 CPU ONNX 資料迴圈且已通過。
詳見[範圍](../../Tests/AI/self-play-experience-validation.md)。
實機／非 Linux 新 API、正式／分散式訓練與完整 V2-M7 仍開放。

✅ 來源 `0416c3d1460ce92f1fc380285b6d6fe7faf55ede` 通過手動 run `47721889445`：13個所選工作共1,706案例。[收據](../../Tests/Hardening/self-play-experience-native-acceptance-2026-12-07.json) 保留468個標準來源 hash／32項領域輸入／五項控制、13份獨立核對產物與前一協調器收據。新增 C++ 設定須重編。新資料交接／codec 僅驗收四組 Linux 一般 profile；其他主機、實機、正式／分散式訓練、Shipping trainer 裁除與完整 V2-M7 仍為獨立 gate。


## ✅ Self-play 明確多回合重用 — 所選 Linux 已驗收

BeginEpisode 僅允許已終結、實際工作全數退場且持有資料已取走的 world 開始下一回合。
保留 world／環境／CPU Session，以呼叫端指定 seed 與嚴格較新且非保留的 epoch 清除舊快取，
持續沿用 host／提交時鐘。接納階段無配置、callback 或模型重綁；後續 Tick 在既有公平與實際
工作上限內重設環境。預設仍單回合，公開資料／NXSP／enum／模組相依不變。重複回合原生控制、
獨立6,912封包程序 oracle、取消／失敗／時鐘邊界，以及48個實際 CPU Session 各重用四回合
均已通過所選 Linux 手動驗收。詳見[範圍](../../Tests/AI/self-play-episodes-validation.md)。
實機／非Linux新介面／production／分散式訓練與完整 V2-M7 持續開放。

✅ 來源 `f1f43601eb71d59c5941d6cc59f4d8baca00d8b2` 通過手動 run `47725709668`：13個所選工作共1,722案例。[收據](../../Tests/Hardening/self-play-episodes-native-acceptance-2026-12-07.json) 保留470個標準來源 hash／34項領域輸入／五項控制、13份獨立核對產物與前一資料交接收據。明確多回合重用保留現有公開資料布局／預設行為／NXSP；新介面僅驗收四組 Linux 一般 profile。其他主機、實機、正式／分散式訓練、Shipping trainer 裁除與完整 V2-M7 仍為獨立 gate。


## ✅ Self-play 回合交界策略替換 — 所選 Linux 已驗收

四參數 BeginEpisode 僅在 world 已終結、實際工作退場且持有資料已取走後，接納呼叫端準備的
新策略；任何結果均消耗候選所有權。綁定配置與驗證先於 seed／epoch／PendingReset 發布，
失敗保留原策略與完整世界狀態。同 ID／版本但權重不同仍須採用新動作與 epoch，後續新身分／
版本也會精確寫入紀錄。既有保留策略 API、預設／布局／NXSP／相依不變。原生控制、綁定配置
失敗注入、獨立6,912封包程序 oracle 與兩份實際 CPU ONNX 權重模型均已通過所選 Linux 手動驗收；詳見
[範圍](../../Tests/AI/self-play-policy-validation.md)。實機／非Linux新介面／正式模型部署／
分散式訓練與完整 V2-M7 持續開放。

✅ 來源 `c0daaf0fd9c9b4b55b611409c08d9f0ff24bdf64` 通過手動 run `47729426990`：13個所選工作共1,738案例。[收據](../../Tests/Hardening/self-play-policy-native-acceptance-2026-12-07.json) 保留472個標準來源 hash／36項領域輸入／五項控制、13份獨立核對產物與前一回合重用收據。新策略替換僅驗收四組 Linux 一般 profile；既有保留策略 API／預設／布局／NXSP 不變。實機／其他主機新介面／正式模型部署／分散式訓練／Shipping trainer 裁除與完整 V2-M7 仍為獨立 gate。


## ✅ 原始 NavMesh 多 tile 原子批次 — 所選 Linux 已驗收

ApplyTiles 將最多32項更新／32項已駐留卸載組成有界最終集合，僅發布一次拓撲與 generation。
結構前檢不配置；幾何／複製／重建失敗保留舊駐留、portal 與 catalog。Streamer 成功後才取消
受影響的舊／較新讀取，維持實際工作占用與其他讀取／時鐘／歷史。接縫搬移、滿容量／配置失敗／
排程快照／檔案／生命週期控制及獨立2,048筆拓撲快照 oracle 均已通過所選 Linux 手動驗收；詳見
[範圍](../../Tests/AI/navmesh-batch-validation.md)。既有 Runtime cell owner 批次採納／內容與碰撞
版本協調、正式／非Linux新介面、實機與完整 V2-M7 持續開放。

✅ 來源 `4bb379c979ef55ff2bd435c91ef715812e93209a` 通過手動 run `47736183538`：13個所選工作共1,754案例。[收據](../../Tests/Hardening/navmesh-batch-native-acceptance-2026-12-07.json) 保留482個標準來源 hash／27項領域輸入／五項控制、13份獨立核對產物與前一策略替換收據。原始批次僅驗收四組 Linux 一般 profile；舊 API／布局／NXNM／Runtime owner 不變。Runtime cell 批次與內容／碰撞 rollout、正式／其他主機新介面、實機及完整 V2-M7 仍為獨立 gate。


## Runtime prepared NavMesh 批次採納 — 已撰寫實作，待驗收

選配 cell owner 新增 ApplyPreparedTiles，接受1–32個已映射、已選取且完全符合 desired key
的 prepared tiles。保留其他 pending 的容量預留，一次發布拓撲／generation；失敗保留舊幾何、
採納條件、失敗／取消及 frame 狀態。成功後才取消受影響讀取，原 pending 身分與配額仍待一般
收集流程回收。host 須先同步真實 Runtime residency／occupied pins，並保留碰撞權限；
未加入自動內容／碰撞版本交易。詳見[約定與已撰寫案例](../../Tests/Runtime/navmesh-prepared-batch-validation.md)。
新增原生測試／完整驗證為 NOT RUN，等待明確手動執行
要求；歷史 raw-batch 證據不驗收此 Runtime API。內容／碰撞一致 rollout、正式／其他主機新
介面、實機／目標 GPU 及完整 V2-M7／父任務仍開放；整體里程碑進度不變。
