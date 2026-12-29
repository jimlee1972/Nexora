# 跨平台 3D Engine — V2 AI 施工技術與系統規劃

**文件版本：AI Technical Draft v1.2**  
**對應來源：跨平台3D_Engine_V2_完整規劃書_v1_4.md**  
**用途：AI 施工、Engine Programmer 實作、系統拆分、Code Review、CI Gate。**

> **進度：46%**（✅ V2-M0 至 ✅ V2-M2 與 ✅ V2-M4 至 ✅ V2-M6 已驗收；V2-M3、V2-M7 至 V2-M12 仍待完成。V2-M7 與 V2-M8 已有 portable foundation，但仍屬進行中且尚未驗收。）



> **V2 圖形施工擴充（2026-10-16）：** 依規範性 [V2 進階圖形能力計畫](V2_Advanced_Graphics_Capability_Plan.md)，按 V2-GFX-1 → V2-GFX-2 → V2-GFX-3／V2-GFX-4 → V2-GFX-5 施工，提供能力查詢、固定 Shader 工具鏈、fence 生命週期、native execution 與 fallback 證據。五個 gate 全部待完成，另納入 V2 最終驗收／V2-M12；既有 V2-M3 native parity 仍須完成。既有 46% 僅涵蓋原始 13 個里程碑。本次規劃更新不代表新增能力已驗收。
> **有界圖形路徑驗收（2026-10-17）：** ✅ 原生 Tessellation、Enhanced Barriers、MeshTriangle 與 Per-draw VRS 已合併，具 Hosted 原生／後備證據，詳見聚焦圖形計畫。Node／Ray Program 驗證中；五個完整 Gate 與實機效能驗收維持開放。

---

# 開發環境與 IDE 基線（Normative）

本專案正式採用：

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

Visual Studio IDE：

```text
Optional
```

不作為專案結構或 Build 設定的權威來源。

Apple 平台的 Xcode：

```text
Platform Toolchain / Signing / Deployment / Device Debug
```

可以使用，但日常 Engine / Gameplay 程式開發仍以 VS Code 為主要工作環境。

## IDE 與 Build System 分離

正式原則：

```text
VS Code
≠ Build System
```

VS Code 只負責：

```text
Editing
Navigation
Debug Launch
Tasks
Terminal
AI Agent Workflow
```

真正 Build Contract 由：

```text
CMake
+
CMake Presets
+
Toolchain Files
+
Ninja / Platform Generator
```

決定。

禁止把關鍵 Build 設定只放在：

```text
.vscode/settings.json
.vscode/c_cpp_properties.json
Visual Studio .sln/.vcxproj
Xcode project manual settings
Developer local environment
```

Repository clone 後，CI 與新開發機必須能不依賴個人 IDE 設定重建。

## Repository VS Code Workspace

Repository root 建議：

```text
Engine.code-workspace

.vscode/
├─ extensions.json
├─ settings.json
├─ tasks.json
└─ launch.json
```

`c_cpp_properties.json`：

```text
Avoid when clangd + compile_commands.json is sufficient
```

如特定工具需要才加入。

## 建議 VS Code Extensions

Repository 的：

```text
.vscode/extensions.json
```

建議列出：

```text
clangd
CMake Tools
Zig language support
C/C++ debugger support as needed
Shader / Slang syntax support if available
Git tooling optional
```

Extension 只是建議依賴，不應成為 Build correctness 的必要條件。

## C++ Code Intelligence

優先：

```text
clangd
```

資料來源：

```text
compile_commands.json
```

CMake 必須支援：

```cmake
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
```

Windows 若使用 MSVC / clang-cl，仍應產生可供 clangd 使用的 compilation database。

禁止大量手動維護 include path。

## CMake Presets

Repository 必須提供：

```text
CMakePresets.json
```

建議：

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

再依 V2 / V3 增加：

```text
server
training-headless
build-worker
benchmark
```

使用：

```text
CMakeUserPresets.json
```

保存開發者本機私人路徑與 SDK override。

`CMakeUserPresets.json`：

```text
.gitignore
```

不可作為 CI 所需設定來源。

## Windows Toolchain

主要：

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

可以只安裝：

```text
Visual Studio Build Tools
```

不要求使用 Visual Studio IDE。

DX12：

```text
Windows SDK
```

Vulkan 依 repository / CI 定義的 SDK 或 headers / loader package。

## macOS / iOS Toolchain

主要編輯：

```text
VS Code
```

Toolchain：

```text
Apple Clang
Xcode SDK
CMake
Ninja where applicable
```

iOS：

```text
Xcode
→ signing
→ provisioning
→ device deployment
→ platform debugging when needed
```

但 Engine Source / CMake / Zig / Slang 仍以 repository 為權威。

禁止手動在 Xcode project 中建立只有 Xcode 才知道的核心 build rule。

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

Android build 的 ABI / API Level / STL / Vulkan capability 由 CMake Preset / Toolchain 設定。

禁止讓 Android Studio 成為唯一可建置路徑。

Android Studio 可作：

```text
Optional platform debugging / packaging inspection
```

## Zig Gameplay Toolchain

Gameplay：

```text
Zig
```

工作流程：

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

Zig module 不依賴：

```text
Visual Studio project
Xcode manually configured target
Android Studio-only Gradle source layout
```

Mobile Shipping：

```text
Build-time native code only
```

不得提供 remote native code download / replace path。

## Slang Shader Toolchain

Shader authoring：

```text
VS Code
```

Canonical source：

```text
Slang
```

Compile：

```text
Command-line compiler / Engine shader tool
```

不得依賴 IDE-specific shader compiler。

Output：

```text
DXIL
SPIR-V
MSL
```

Shader build、reflection、variant cook 必須能由：

```text
CLI
CI
Headless Tool
```

執行。

## VS Code Tasks

`.vscode/tasks.json` 建議只作 command wrapper。

標準 task：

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

V2+ 可增加：

```text
Build Dedicated Server
Run Network Test
Build HLOD
Run Distributed Worker
```

V3 可增加：

```text
Run Determinism Test
Run Training Headless
Run Simulation Worker
Run Distributed Region
```

Task 不應重新定義 build logic，只呼叫：

```text
cmake
ctest
engine commandlet
zig
python tooling
```

等 repository-owned command。

## VS Code Launch Profiles

`.vscode/launch.json` 建議：

```text
Engine Editor
Game Client
Unit Test
Tool / Commandlet
```

V2：

```text
Dedicated Server
Client + Server compound
```

V3：

```text
Region Server
Gateway
Training Worker
Simulation Worker
```

Debug launch args 必須與正式 CLI 一致。

## Command-line First

任何功能如果：

```text
只能從 VS Code 按按鈕執行
```

就不算完成。

必須有 CLI：

```text
configure
build
test
cook
validate
package
```

VS Code 只是 UI shortcut。

這是 AI Agent、CI、Build Farm、Headless Tool 共用的必要條件。

## AI Agent 在 VS Code 專案中的修改規則

AI Agent 優先修改：

```text
Source
CMake
Tests
Schemas
Tool scripts
Repository-owned configuration
```

避免：

```text
Generated IDE project
Build output
Cache
Local user settings
CMakeUserPresets.json
.vscode local-only override
```

除非任務本身就是 VS Code workspace 設定。

AI 新增 Module 時必須同步檢查：

```text
CMake target
Public / Private dependency
Feature resolver
Plugin manifest if applicable
Tests
Compile commands
Shipping strip
```

AI 新增 executable 時必須補：

```text
CLI
CMake target
Preset / profile integration if needed
Launch task only as convenience
CI coverage
```

## Repository 不提交內容

`.gitignore` 至少涵蓋：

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

但以下要提交：

```text
.vscode/extensions.json
.vscode/settings.json
.vscode/tasks.json
.vscode/launch.json
CMakePresets.json
CMake toolchain files
Engine.code-workspace
```

前提是內容不得含個人絕對路徑、憑證或秘密。

## Tool Version Pinning

Repository 應能記錄或檢查：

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

CI 應報：

```text
Toolchain fingerprint
```

方便 AI / 開發者重現問題。

## Secret / Signing Separation

以下不得寫入：

```text
.vscode
CMakePresets.json
source tree
```

包含：

```text
Signing certificate private data
API secret
Store password
Cloud credential
DRM secret
```

透過：

```text
OS keychain
CI Secret
Environment injection
Provider-specific secure store
```

傳入。

## Development Environment Definition of Done

```text
✓ 新 clone repository 可由文件化 command 完成 configure/build
✓ VS Code 不是必要 Build dependency
✓ Windows 不要求 Visual Studio IDE
✓ macOS/iOS 不依賴手改 Xcode project
✓ Android 不依賴 Android Studio-only build
✓ compile_commands.json 可供 clangd
✓ CMakePresets.json 可描述正式 build profile
✓ VS Code task 只包裝正式 CLI
✓ CI 使用與本機相同的 CMake / toolchain contract
✓ AI Agent 不需操作 GUI 才能 build / test / cook
```



## V2 開發環境擴充

V2 增加 Preset：

```text
linux-server-dev
linux-server-shipping
network-test
world-build
distributed-worker
benchmark
```

VS Code compound launch 可：

```text
Dedicated Server
+
Client A
+
Client B
```

只作 Local Development Convenience。

Network CI 不依賴 VS Code compound launch。

V2 Distributed Build / Import Worker / Shader Worker 全部必須是：

```text
CLI executable
```

不能是 Editor-only in-process tool。

Remote Device Inspector 的 VS Code workflow 可有 helper task：

```text
Deploy
Attach
Start Remote Inspector
```

但底層仍使用正式 command-line / protocol。


---

# 文件用途

本文件不是產品介紹，也不是高階概念摘要。

它是給：

```text
Codex / AI Coding Agent
Engine Programmer
Tool Programmer
Technical Lead
Reviewer
CI / Build Engineer
```

使用的「施工級技術規格 + 系統規劃文件」。

## 權威順序

當資訊衝突時：

```text
1. 本版本 Master Plan 的 Architecture Contract
2. 本 AI 技術施工文件
3. ADR / Module Manifest / Schema
4. 已通過測試與 CI 的程式碼
5. 註解 / TODO
```

任何 AI Agent 不得自行推翻上層 Contract。

## AI Agent 基本施工規則

每個任務開始前：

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

禁止：

```text
✕ 為了快速完成而跨越 Module Private Boundary
✕ 把 backend native type 暴露到 public API
✕ 用 raw pointer 取代既有 Handle / ID Contract
✕ 在 hot path 新增無界 heap allocation
✕ 加入未經規劃的全域 singleton
✕ 偷用 wall-clock 當 deterministic / fixed tick state
✕ 繞過 RenderGraph 直接提交正式 GPU workload
✕ 讓 Plugin include Engine private header
✕ 為方便而把 Optional Feature 改成 Core Dependency
✕ 修改與任務無關的大量檔案
```

每個 AI 任務輸出至少包含：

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

# 共通命名與目錄原則

建議 repository：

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

每個 Runtime Module：

```text
<Module>/
├─ Public/
├─ Private/
├─ Tests/
└─ CMakeLists.txt
```

規則：

```text
Public/
→ 只能放穩定 public contract

Private/
→ backend / implementation / third-party wrapper

Tests/
→ module contract tests
```

---

# 基本 C++ / ABI Contract

C++：

```text
C++20
```

Smart pointer 規則：

```cpp
template<typename T>
using SharedPtr = std::shared_ptr<T>;
```

只允許這個 ownership alias。

禁止：

```text
UniquePtr alias
WeakPtr alias
```

Non-owning：

```text
T*
T&
Span/View
Handle
ID
```

Engine / GPU / Entity：

```text
Handle / ResourceID / EntityID / UUID
```

優先於 shared ownership。

跨 Stable ABI：

```text
Opaque Handle
POD Struct
Span = pointer + count
Versioned Function Table
Explicit Allocator Ownership
Explicit String Encoding = UTF-8
```

禁止跨 ABI：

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

# 錯誤處理

Runtime API 原則：

```text
Expected / Result
ErrorCode
Diagnostic Context
```

不可把：

```text
assert
```

當成可恢復輸入錯誤的唯一處理。

Assert 用於：

```text
Programmer Error
Invariant Violation
Impossible Internal State
```

使用者 / Asset / Network / Plugin 輸入錯誤：

```text
Return Error
Log Structured Diagnostic
Keep Previous Known-good State when applicable
```

---

# Threading 基本規則

正式 thread/service：

```text
Main / Gameplay
Render
Worker Pool
IO Service
Audio Thread
Platform-specific Media / Network services
```

避免：

```text
One permanent OS thread per subsystem
```

AI / Nav / Streaming / Asset work 優先：

```text
TaskGraph / JobSystem
```

Cross-thread payload 優先：

```text
POD
Handle
Batch
Command Buffer
```

不要跨 thread 傳 mutable object graph。

---

# 記憶體基本規則

分類：

```text
Persistent Heap
Pool / Slab
Frame Arena
Job Scratch
Streaming
GPU Upload / Readback
Module Boundary
```

每個大型 subsystem 必須有：

```text
Memory Tag
Current
Peak
Allocation Count
Budget
```

Frame memory：

```text
不得跨 Frame
不得被 async job 長期 retention
不得被 Plugin 保存
```

---

# 測試階層

每個 System 至少考慮：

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

CI Gate 是 Architecture Contract，不是最後才補的驗收。


---


# V2 技術定位

V2 = **Scale-Up / Production**。

V2 所有技術都建立在 V1 Contract 上。

不可為了做 V2：

```text
重寫 World/Scene identity
破壞 Stable C ABI
繞過 RenderGraph
把 Optional Feature 變 Mandatory
```

---

# V2 Delta Module Graph

新增 / 強化：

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

輸入：

```text
C++ Public Reflection Headers
Attributes / Macros
```

輸出 canonical：

```text
TypeDescriptor
PropertyDescriptor
Migration Alias
Replication Metadata
Editor Metadata
```

Producer 可換，但 Consumer Contract 不變。

Generator 必須：

```text
Deterministic
Incremental
Versioned
CI-validatable
```

Output 不依 source file absolute path 產不穩定 ID。

---

# V2 Content-addressable DDC

Key：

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

L1：

```text
Local DDC
```

L2：

```text
Shared Remote DDC
```

Lookup：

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

Remote outage 不得阻止 Local Build。

---

# V2 Import Worker

Importer 可 out-of-process。

IPC：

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

Coordinator 驗證：

```text
Hash
Schema
Output type
```

才 publish。

---

# V2 GPUScene

> **V2-M2 實作狀態：** 已驗收。Renderer contract 現已提供穩定的 generational slots、分類且
> deterministic 的 dirty uploads、current/previous transform history、world bounds、mesh/material
> indices、visibility 與 LOD metadata、fence-safe retirement，以及 deterministic CPU reference
> snapshot。完整 GPU-driven culling 仍屬於 V2-M3 範圍。

> **V2-M3 實作狀態：** 進行中。Deterministic CPU reference 現已涵蓋
> frustum／distance／LOD culling、conservative Hi-Z 與 invalidation、compaction、classification
> 及 indirect-command generation。Portable compute／indirect recording、RenderGraph queue
> ownership、CPU／GPU comparison 與 no-readback diagnostics 現已有 contract test 覆蓋；native
> Vulkan 已有完整 compute 實作，以及在 indirect draw 前強制通過 `CompareGPUDrivenResults()` 的 native gate。
> Slang-enabled Linux Vulkan 專項測試現已於 Mesa lavapipe 通過，並將輸出與 CPU reference 比對。GitHub Actions run `36609837931` 已通過完整 Linux Development、shipping/package evidence、sanitizer 與 TSan gate，因此 Linux Vulkan Phase 2 已驗收；DX12／Metal execution 與完整 target-tier parity 仍待完成.

Repository 證據清單：

- ✅ Deterministic CPU culling、compaction、classification 與 indirect-command reference。
- ✅ Portable compute dispatch 與 indirect draw recording。
- ✅ RenderGraph compute／graphics ownership transition。
- ✅ CPU／backend comparison 與 normal-path no-readback diagnostics。
- ✅ Linux offscreen gate 的 native Vulkan indirect execution。
- ✅ Native Vulkan compute-pipeline dispatch 與 storage-buffer binding/readback 驗收。
- ✅ Vulkan native compute 實作與透過 RenderGraph 的強制 CPU／GPU 比對（Mesa lavapipe；`CompareGPUDrivenResults()` 與完整 CI gate 通過）。
- [ ] DX12／Metal execution 與完整 target-tier parity.

核心資料：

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

實際 layout 依 GPU packing 調整，但 semantic 固定。

Slot：

```text
index + generation
```

destroy：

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

禁止 CPU 每 object submit。

Debug 必須保留：

```text
CPU Reference Culling
```

可做 correctness diff。

---

# V2 Hi-Z

來源：

```text
Depth
↓
Mip Pyramid
```

Conservative：

```text
Camera teleport
Fast camera rotation
New occluder
Large moving object
```

要有 invalidation / relaxed policy。

不要因 aggressive occlusion 造成物件 flicker 消失。

---

# V2 Async Compute

RenderGraph queue：

```text
Graphics
Compute
Copy
```

Compiler 負責：

```text
Queue Assignment
Cross Queue Fence
Ownership
Overlap
```

Device profile 可：

```text
Collapse Compute → Graphics
```

---

# V2 Temporal Upscaler

Interface：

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

Backend：

```text
Engine TAAU
FSR Plugin
DLSS Plugin
XeSS Plugin
```

Gameplay 不知道 vendor。

---

# V2 Virtual Texturing

Terrain first：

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

Manager：

```text
Tile Budget
Priority
Residency
Eviction
Upload
```

General material VT optional。

---

# V2 Adaptive World Partition

**已交付（V2-M4）：✅** Adaptive quadtree cell、hierarchical CellGroup、3D volume policy、origin-rebase identity、ready-gated HLOD／impostor、persistent delta reload、occupied-footprint pin 與 changed-region commandlet 均有 Linux test 覆蓋。

V1 stable grid → V2 adaptive authoring/cook partition。

仍維持：

```text
Cell Identity
≠ Quadtree Node identity
```

CellKey 來源：

```text
Scene UUID
Partition Domain
Stable Spatial Key
```

重建不應無必要全部換 ID。

Character Occupied Cell（見 V1 Character streaming boundary）延伸適用：Physics Collision Pinned 判定以「Character Footprint 覆蓋的最小 Adaptive Cell」為準，partition 形狀改變不影響判定邏輯。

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

所有 subsystem 經：

```text
WorldCoordinateService
```

禁止自行 cache 假設永久不變的 float world origin。

---

# V2 Persistent Cell State

```text
Scene Defaults
+
Persistent Delta
↓
Materialized Runtime Cell
```

Delta 只保存 persistent gameplay state。

禁止：

```text
dump entire runtime memory
```

Delta 擷取與 Collision Unload 為兩件事：Cell 仍在任一 Character 的 Occupied Cell Set 內時，Persistent Delta 可正常擷取，但 Physics Collision 需保持 Pinned，Runtime Unload 需等待 Character 離開。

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

Game Rule 不寫死到 Net Core。

---

# V2 Transport

Built-in：

```text
UDP-oriented
```

Channel：

```text
Unreliable
UnreliableSequenced
ReliableOrdered
ReliableUnordered
```

Packet：

```text
Protocol
ConnectionID
Sequence
Ack
AckBits
Channel
Payload
```

需要：

```text
MTU
Fragmentation
Reassembly
Rate Control
Timeout
```

Crypto 用成熟 library/provider，不自創 primitive。

---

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

Client / Server local ID 可完全不同。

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

Hot path 禁止慢 reflection traversal。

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

不允許 global replicate all。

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

不假設 Jolt cross-platform bitwise deterministic。

---

# V2 Dedicated Server

**已交付（V2-M5）：✅** Renderer-free `NexoraDedicatedServer` target、含版本與 build identity 的 handshake、明確 channel semantics、deterministic packet simulation，以及 connect／disconnect rejection gate 均由 Linux 測試覆蓋。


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

保留：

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

用途：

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

長距離：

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

可跨 frame。

不要所有 NPC 同 frame synchronous A*。

---

# V2 Crowd

Data-oriented：

```text
CrowdAgentPool
```

輸出：

```text
Desired Motion
```

再進：

```text
CharacterIntent
```

不直接 set transform。

---

# V2 Utility AI

```text
Action
├─ Consideration[]
├─ Weight
├─ Curve
└─ Score
```

batch evaluate。

不要每 consideration heap virtual object。

---

# V2 Perception LOD

```text
Near → full
Mid → reduced frequency
Far → coarse/event
Dormant → none
```

Physics query 用 batch。

---

# V2 AI Policy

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

Trainer 仍在 tool/headless。

---

# V2 Animation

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

適合多 pass reuse。

GPU Pose：

```text
Clip Data
↓
GPU sample
↓
Pose / Matrix
```

RootMotion / Event 仍 CPU authority。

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

Builder deterministic。

Motion Matching 是 Optional framework。

---

# V2 Timeline

> **✅ CPU 影片解碼 Linux 參考實作已驗收（2026-12-04）：** 選配 MediaDecoder 以實際 FFmpeg
> 軟體後端，從純記憶體獨立 fMP4／H264 解碼自有 RGBA／PTS，並提供有上限的 Core 工作、
> 取消／重設／晚到 ticket 保護與既有 HTTP／VideoPlayer 接線。Runtime／MediaStreaming
> 未新增反向依賴；36 模組圖保留預設 OFF／Shipping／headless 移除。實際 B-frame／像素／
> PTS／quota／worker／HLS＋DASH 已於 `c9fb3875` 的手動 Cloud Action `47274392323` 通過兩種 client
> 連結模式；十組選配圖通過全部四組，每種連結模式 client48／headless23，共142次、零跳過／失敗／錯誤。
> 實際連結 FFmpeg 版本符合保留的 SDK 紀錄。
> 詳見[契約與驗證](../../Tests/MediaDecoder/media-decoder-validation.md)。裝置 texture／顯示／音訊、
> GPU／行動平台、正式 live／DRM／品質與完整 V2-M9 仍待完成。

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

不用 raw pointer。

Runtime：

```text
Evaluate(Time)
↓
Track Commands
```

Editor Scrub 不必完整 gameplay sim。

---

# V2 UI Advanced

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

要有：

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

禁止：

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

Worker 不直接 mutate Asset DB。

---

# V2 Remote Inspector

Transport：

```text
Development-only secure channel
```

可觀察：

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

Shipping 預設關閉。

---

# V2 AI 施工規則

任何 V2 AI 任務先回答：

```text
Does this change V1 Contract?
```

若是：

```text
必須 ADR + explicit migration
```

若不是：

```text
must implement as extension / optional module
```

GPU 工作：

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

AI 可平行：

```text
Clang Generator
DDC
Import Worker
Commandlet
Scene Externalization
```

但 Canonical Metadata schema 必須單一 owner。

## M2-M3 Renderer

拆：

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

每一層先有 CPU reference / test vector。

## M5-M6 Network

> **✅ 角色物理 Prediction Linux 參考實作已驗收（2026-12-04）：** 選配 NetworkIntegration
> 將有界 session 輸入歷史接到真實 Runtime motor、controller 與碰撞狀態校正／重播。嚴格
> server tick／ack 與版本化 command／correction payload 保留交易式發佈。既有 motor 已移除
> 上幀平面解算速度回授，避免行走加速與放開滑行。Network 與 Runtime
> 維持獨立依賴，宣告 graph 增至33模組、無循環。原生 UDP／DTLS 與八組 profile graph／
> stripping 已於 `b02d442f` 的手動 Cloud Action `47255917761` 通過：
> 每種連結模式 client35／headless16，共102次、零跳過／失敗／錯誤；詳見
> [範圍與驗證](../../Tests/Runtime/character-prediction-validation.md)。完整 production 物理、
> 歷史／動態世界 rollback、Jolt、非 Linux／裝置與實機驗收仍未完成。

拆：

```text
Transport
Handshake
Codec
Snapshot
Interest
Prediction
Replay
```

不要同一 Agent 一次改全部。

## M10 Distributed Build

每個 worker task 必須：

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

必須證明：

```text
V1 不被破壞
V2 Feature 可單獨關閉
GPU-driven 有 fallback
Large World build deterministic
Networking 有 failure path
Server 無 presentation dependency
Toolchain 可 headless
Distributed Build 可重現
LiveOps 可 rollback
```


---

# V2-M7 Portable Foundation 狀態

V2-M7 **進行中，尚未驗收**。第一個 portable slice 已建立 renderer-free 的 `NexoraAI`
邊界，包含 hierarchical region/node routing、hard-budget navigation query scheduling、
generic influence/cost field、只輸出 `CharacterIntent` 的 crowd、deterministic Utility AI、
具 dormancy 的 perception／decision／navigation LOD、輸出共用 `AIAction` 的 batch
`IPolicyRuntime`，以及同步 self-play reset/step lifecycle。

`ai.v2_m7_navigation_crowd_policy` contract 會排入 5,000 個 navigation request 並限制
每 tick 最多 32 個 query，也會驗證 5,000 個 far agent 的 phase staggering。新增的 optional
`NexoraAIIntegration` module 可將有效 AI `CharacterIntent` locomotion 投影到 Runtime 的水平
motor input，不改變任一模組的依賴方向。Portable multi-world self-play coordinator 新增
deterministic world seed、每 tick 服務預算、round-robin 公平輪轉、world 間 deferred-policy
cache 隔離與失敗 containment。

✅ Core JobSystem adapter 已提供明確且有預算上限的非同步派送、持有的拓撲快照、
排隊／執行中取消、同 agent 請求合併、非阻塞結果發布、過期世代拒絕與 worker 失敗隔離。
`ai.navigation_jobs` 驗證併發／生命週期契約及四個 worker、32 筆查詢預算下的 5,000 筆請求；
驗證狀態見[驗收證據](../../Tests/AI/navigation-jobs-acceptance.md)。Production NavMesh streaming、
production 模型佈署／GPU 推論與大型／distributed training orchestration 仍待完成。

---

# V2-M8 Portable Pose Search 狀態

> **✅ warp／Motor Linux 參考實作已驗收（2026-12-04）：** 新增選配 AnimationIntegration consumer，
> 串接真實固定 root 視窗、CPU 姿態歷史與 Runtime motor／碰撞權威。暫停時凍結時鐘與可見
> 歷史，嚴格 tick 避免重複位移，Motor 明確拒絕可保留時鐘／角色狀態。32 模組 graph 維持
> Animation 僅依賴 Foundation、Runtime 獨立。原生與八組 profile 檢查已於 `88e80674` 的手動
> Cloud Action `47249388487` 通過：每種連結模式 client31／headless16，共94次、零跳過／
> 失敗／錯誤，包含平地與台階支撐回歸。詳見[驗證](../../Tests/Runtime/warped-character-runtime-validation.md)。
> 完整 V2-M8、自適應／root 旋轉／GPU 與 production graph／cook 仍未完成。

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

---

# V2-M9 至 V2-M12 Portable Foundation 狀態

V2-M9 至 V2-M12 現已有第一階段 portable／headless foundation，但不改變 milestone
驗收狀態。M9 加入 Timeline／Camera Rig、Flex／Grid、沿用 localization 的 RichText、
StyleSheet／Theme、accessibility semantics、Surface UI 投影、room／portal audio、
HLS／DASH segment contract，以及可完全 strip 的 DRM／capture boundary。M10 加入
deterministic content-addressed artifact／work identity、local-first Shared DDC、transactional
patch verification、generation pin／drain 與 data-only remote-content policy。M11 加入版本化
diagnostics wire schema、headless Trace ID aggregation 與 PluginID cost attribution。M12 加入
五個 reference project capability 定義，以及 growth、disconnect／reconnect drain、rollback、
corruption、thermal-policy evidence 與 disabled-feature footprint 的快速 hardening probe。

✅ M10 現另有具認證的持久化 Shared DDC 參考服務與租約式 raw cook worker 程序。
交易式完成、重啟／逾時、過期結果拒絕、有上限重試與取消競態已有
[雲端證據](../../Tools/Production/distributed-cook-acceptance.md)。✅ 固定 CPU merged-mesh 與可選 Slang
compute SPIR-V executor 另有[實際獨立 Worker 證據](../../Tools/Production/production-executors-acceptance.md)，
並使用 SDK／platform 指紋與 capability 篩選租約。完整 asset／shader profile、production hosting 與
fleet 部署仍待完成。

Signed LiveOps 程式碼與手動 Action 測試矩陣現已加入 Ed25519 context／action policy、
交易式持久化啟用、健康確認後的向前回滾與持久化 pin／drain。執行驗收待使用者明確要求的
Action；詳見[驗證狀態](../../Tools/Production/signed-liveops-validation.md)。此 gate 維持未標記。

這些 foundation 不會取代 production media backend、hosted／distributed build infrastructure、
Android／iOS／Desktop／Server remote-tool host、完整 reference project、24h+ soak 或真實
mobile thermal evidence 的驗收。因此 V2-M9、M10、M11、M12 仍維持未標記。

M7 另已加入有界預烘焙三角面串流實作：真實目錄讀取／解碼 Job、共邊 Portal、交易式
拓樸世代與排程後的表面路徑。檔案／生命週期／接縫／上限／過期測試已撰寫，尚待明確要求
手動 Build 執行；詳見[驗證狀態](../../Tests/AI/navmesh-streaming-validation.md)，正式 gate 仍未驗收。

M11 另已加入強制 DTLS 參考傳輸、已驗證端點觀測、有界重組／保留及 Linux process sampler。
已撰寫獨立 producer／collector 程序測試；依手動 Action 規則，目前尚未編譯／執行。
詳見[驗證狀態](../../Tests/Network/remote-diagnostics-validation.md)，此 gate 仍未驗收。

M9 另已加入選配 HarfBuzz／FreeType 單一 run shaping、有界自有字集貼圖，以及本地化 Runtime
Label → Presentation 封包整合。真實字型／CPU 消費及剝除測試已有僅手動啟動的 Action，但尚未
執行；詳見[驗證狀態](../../Tests/RuntimeText/runtime-text-validation.md)。完整段落／排版與目標
GPU／裝置驗收仍未完成。

M9 另已加入選配真實 VOD HTTP 傳輸、限定 HLS／DASH catalog、實測 ABR 與有界 seek 世代
解碼交接。獨立 HTTP／FFmpeg 資料檢查及手動啟用／剝除 profile 已撰寫，但尚未執行；詳見
[驗證狀態](../../Tests/MediaStreaming/media-streaming-validation.md)。Codec／音訊／裝置、
live／DRM／一般格式與正式驗收仍未完成。

M12 已備妥 Linux Headless AI／DTLS 連續工作負載、真實程序量測與 source／程序／時鐘／
成長證據驗證。手動短測／24h／收集入口已撰寫，尚未執行；詳見
[驗證狀態](../../Tests/Hardening/headless-soak-validation.md)。Runner 可用性及完整參考專案／
裝置／跨功能驗收仍未完成。

固定來源的雲端候選版本現已整合 PR831–836，加入真實檔案 NavMesh 到驗證身分診斷的串接，
並備妥同一手動 client／headless、Modular／Monolithic 驗收矩陣。PR839 已由外部操作合併，
但明確要求的 Build 46892197675 因來源快照與 CI 路由問題，在編譯前失敗。入口修正待重新
手動執行；詳見[候選狀態](../../Tests/Hardening/cloud-integration-validation.md)。原生測試仍未
執行；合併不代表滿足原生／24h／正式 gate。

---


較早固定來源的 Linux 86-case 雲端矩陣與其完整合併前 Build 已通過；詳見
[來源綁定證據](../../Tests/Hardening/cloud-native-acceptance-2026-12-03.md)。
✅ 後續選配 AIIntegration cell owner 已於手動 Build 47156396622、來源 `fb26d3b8` 通過兩個
client link mode。實際 Runtime 核准 residency／footprint pin 與 Core 工作驅動 cooked
NavMesh，未改變兩個核心模組的依賴方向。需求感知路徑 gate、有界配額／卸載、停止中
pool 拒絕與明確重試均通過原生案例。每種 link mode 現為 client28／headless16，四組共
88 次執行，無跳過／失敗；詳見[新增原生證據](../../Tests/Runtime/navmesh-cell-streaming-validation.md)。
完整 M7 仍未結案。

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

# AI 最終提交格式

每個施工任務完成時，回報：

```md
# Result

## Summary
完成什麼。

## Files Changed
- path
- path

## Architecture Contract
遵守哪些既有 contract。

## API / ABI
是否有 public API / ABI / schema 變更。

## Threading
新增 job / queue / thread interaction。

## Memory
allocation / ownership / lifetime。

## Serialization
version / migration / compatibility。

## Tests
執行哪些測試、結果。

## Performance
有無新增 hot path / allocation / sync point。

## Risks
仍存在的風險。

## Next
下一個最小工作包。
```

不要只回：

```text
Done
```

必須提供可驗證證據。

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
