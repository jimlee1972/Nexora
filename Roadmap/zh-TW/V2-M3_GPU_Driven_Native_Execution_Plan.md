# V2-M3 GPU-Driven Rendering — Native Backend 執行計畫

> 版本：v1.0｜狀態：施工中；Linux Vulkan Phase 2 與 Windows/DX12 Phase 3 已在 target host 驗收，Metal 與完整 parity 仍待完成｜更新：2026-10-17｜對應：
> `跨平台3D_Engine_V2_完整規劃書_v1_4.md` §V2-M3

## 1. 目的

V2-M3 的 gate 有四項已勾選（portable command batching、no-readback contract diagnostics、
RenderGraph queue/barrier ownership、CPU-reference correctness comparison），還有一項未勾選：
**native DX12/Vulkan/Metal target-tier parity on target hosts**。這份文件規劃要補上那一項所需的
工作。Phase 1a 與 1b 已完成，Phase 2 已通過啟用 Slang 的 Linux Vulkan CPU/GPU 比對；milestone 仍未完成。其餘階段全部落地並通過各自的 gate 之前，roadmap 進度百分比不會變動。

## 2. 現況基線（對照原始碼逐一確認過，不是只憑 roadmap 文字）

`Engine/Renderer/src/GPUDrivenPipeline.cpp` 的 `RecordGPUDrivenExecution()` 是唯一會驅動真實
（非測試）GPU-driven 路徑的呼叫點：它呼叫 `compute_commands.Dispatch(...)` 做 culling/compaction，
呼叫 `graphics_commands.DrawIndirect(...)` 做壓縮後的 draw。兩者都是 `rhi::CommandList`
（`Engine/RHI/include/Nexora/RHI/Device.h`）的 virtual method，*base* 實作在沒有被 backend
override 的情況下會直接丟例外（`"compute dispatch is unsupported"` /
`"indirect drawing is unsupported"`）。逐 backend 確認結果：

| Backend | `Dispatch` | `DrawIndirect` | 證據 |
| --- | --- | --- | --- |
| `ValidationDevice`（portable CPU reference） | ✅ 已 override | ✅ 已 override | `renderer.v2_gpu_driven` 會完整跑過 culling/Hi-Z/compaction/indirect-generation 整條 pipeline，且是 deterministic 的。 |
| `VulkanDevice` | ✅ 已 override（`vkCmdDispatch`） | ✅ 已 override（`vkCmdDrawIndirect`） | 啟用 Slang 的 Linux `renderer.v2_gpu_driven` 會完整執行 compute／indirect path，並將 bounded output 與 CPU reference 比對。 |
| `D3D12Device` | ✅ 已 override（`ID3D12GraphicsCommandList::Dispatch`） | ✅ 已 override（`ExecuteIndirect`） | ✅ 2026-10-02 已在本機 Windows target host 通過 `renderer.v2_gpu_driven`：default-heap storage buffer、`t0`／`u1`～`u3` binding、state transition、readback 與精確 `CompareGPUDrivenResults()` 比對均通過；主機為 NVIDIA GTX 960，artifact 由 SDK `dxc` 以 `sm_6_0` 產生。 |
| `MetalDevice` | Source 已實作 | Source 已實作 | Compute pipeline／storage binding／dispatch 與 canonical-stride indirect draw 已存在；macOS execution evidence 仍待完成。 |

Production 記錄 contract 已由 CPU validation device 驗證；Linux Vulkan 驗收現在於
RenderGraph 不同 pass 呼叫共用的 compute／indirect 階段記錄函式，並將 native 輸出交給
`CompareGPUDrivenResults()` 比對。D3D12 的本機 Windows target-host 比對已記錄於 §5；Metal 仍須在目標主機取得比對證據。這跟 `Engine/Renderer/README.md` 自己區分「已實作的接線」與「已驗證的
target-host parity」的敘述一致：以上都不能從 validation-backend 的覆蓋率去推論。這份計畫按 phase
追蹤證據；每個 phase 最新、最權威的狀態見 §5。

## 3. 範圍與不做的事

範圍內：在三個 native backend 上補齊（缺的部分）`Dispatch`/`DrawIndirect`、把
culling/Hi-Z/compaction/indirect-generation 各階段實際需要的 compute shader 寫出來、讓
`RecordGPUDrivenExecution` 在不改動的情況下可以對每個 native device 執行、以及 target-host
驗證。

範圍外（屬於之後另外的工作，這份計畫不動）：V2-M3「then add」那批後續項目（temporal upscaler
interface、compute skinning、meshlet metadata）——這些要等 target-tier parity 之後才做，不是之前；
超出 `RenderGraph` 既有 ownership-barrier tracking 涵蓋範圍的 async compute queue 排程；任何
V2-M4 以後的 milestone。

## 4. 依賴與限制

這份計畫**不會**引入新的第三方依賴——用的都是 `Engine/RHI` 現在已經連結的
Vulkan/D3D12/Metal API，加上已經被 `NEXORA_ENABLE_SLANG` 擋住的 Slang shader 工具鏈（見
`build.shader_contract`、`Tools/Build/ValidateShaderContract.cmake`）。新的 compute shader 原始碼
會放在 `Shaders/` 底下，跟現有的 `Triangle.slang` 放一起，一樣要通過 shader-contract 驗證。這代表
這份計畫落在 CLAUDE.md 要求「先講清楚再做」的「新依賴/改 CI」範疇*之外*——不會踩到那條線。

這個 Linux 雲端 session 沒辦法產出 macOS/Metal 的 target-host 驗收證據；本機 Windows/DX12 Phase 3
證據已記錄於 §5，Metal 仍需要原生主機。Vulkan 的部分可以在這裡實作跟本機驗證，而各平台對應的
驗收需要在原生主機上跑過、留下證據，跟 `Window_Presentation_Roadmap.md` 的 WP-M1/WP-M2 在視窗那條線上
已經確立的模式一樣。

## 5. 分階段計畫

### ✅ Phase 1a — Vulkan compute dispatch，形狀層級（已完成，且已修正）

- ✅ 實作了 `VulkanCommandList::Dispatch`（`vkCmdDispatch`），比照現有
  `VulkanCommandList::DrawIndirect` 的做法；在 `VulkanDevice::Submit` 接上
  `DeviceDiagnostics::compute_dispatches` 的彙總，跟 `DrawCalls()`/`IndirectDraws()` 現有的彙總
  方式一致。
- ✅ 在確認真正驗證有沒有跑起來的過程中，順手抓到並修了一個原本就潛伏在那的真 bug：
  `VulkanDevice::CreateCommandList` 一律拒絕 `QueueType::Compute`（丟出
  `"Vulkan triangle backend only supports graphics queue"`），但底層的 command pool 不管拿到什麼
  queue type 都是建在同一個支援 graphics 的 queue family 上，而這個 family 在這個 backend 鎖定的
  每一種主機上都同時支援 compute。把檢查放寬成接受 `Graphics`/`Compute`，只擋 `Copy`（這個是真的
  不支援——沒有另外選一個 transfer queue family）。
- **修正這份計畫自己先前講錯的一件事**：這個 Phase 早先的版本加了一個測試
  （`TestNormalPathOnVulkan`），完整跑一次 `RecordGPUDrivenExecution` 對真實 Vulkan，並且在引入它
  的 PR 裡宣稱「已經確認它會走真的 Vulkan 路徑……不是被靜默跳過」。那句話是錯的。當時用來檢查的
  本機 build 是 `NEXORA_ENABLE_SLANG` 關掉的狀態（這個 repo 的預設值），在這個狀態下
  `VulkanDevice` 的建構子——它無條件要求 `NEXORA_SLANG_SPIRV_PATH` 這個環境變數，沒設就丟例外——
  永遠會失敗，所以 `IsBackendAvailable(Vulkan)` 永遠回傳 `false`，測試永遠靜默跳過。跳過跟真的
  跑過，exit code 看起來一模一樣，這正是一開始沒發現的原因。已經徹底 root-cause 並修正：把這個
  repo CI 用的、釘住版本的 Slang 工具鏈（`shader-slang/slang` v2026.18）裝進這個 session、用
  `-DNEXORA_ENABLE_SLANG=ON` 重新 configure（對應 `build.yml` desktop job 實際的呼叫方式，這個
  session 單純的 `cmake --preset linux-development` 預設不會這樣），並且把
  `renderer.contracts` 早就有的 `NEXORA_SLANG_SPIRV_PATH`/`NEXORA_REQUIRE_NATIVE_BACKENDS` CTest
  環境屬性也加到 `renderer.v2_gpu_driven` 上（原本只有前者有）。`renderer.contracts` 的耗時從
  接近 0.00 秒變成大約 0.1 秒，一旦真的在跑 Vulkan——這是往後任何「native backend 已驗證」的宣稱
  都值得順手檢查的訊號。
- **真的讓 Vulkan 跑起來之後，`TestNormalPathOnVulkan` 馬上就 segfault 了**——不是優雅地失敗，是
  真的當掉，用 `gdb` 確認是在 Mesa 的 `libvulkan_lvp.so`（這個 sandbox 用的軟體 Vulkan driver）
  裡面，在一個 driver worker thread 上，執行 queue 的時候炸的。根本原因：
  `RecordGPUDrivenExecution` 的 `Dispatch` 呼叫沒有綁任何 compute pipeline——這在它的「只管形狀」
  設計下是對的（見 §2），對 `ValidationDevice` 也無害（它本來就不模擬 pipeline-binding 狀態），
  但 `vkCmdDispatch` 在沒有綁 compute pipeline 的情況下是 Vulkan spec 定義的 undefined
  behavior，而這個 sandbox 沒裝 validation layer，沒辦法把它變成乾淨的錯誤而不是 driver crash。
  因為現在完全沒有辦法建立*任何* compute pipeline（Phase 1b 的範圍），現在沒有辦法安全地做這個
  呼叫。**移除了 `TestNormalPathOnVulkan`**，換成 `TestDispatchPreconditionsOnVulkan`，只測試
  `Dispatch` 自己的 precondition 檢查（例如拒絕 group count 為零）——這些檢查會在記錄任何東西
  之前就丟例外，永遠碰不到 driver。真正的 end-to-end native dispatch 測試要等 Phase 1b 提供可以
  綁的東西才能做。
- 已驗證（這次是真的開了 Slang）：`linux-development`（36/36 ctest，含只有
  `NEXORA_ENABLE_SLANG` 開啟時才存在的 `build.shader_crosscompile`）。也重新驗證了沒開 Slang 的
  一般 `linux-development` preset（這個 repo 的預設值）依然乾淨地降級（35/35，少了那個多出來的
  shader-crosscompile 測試，符合預期）。
- Slang 開著的 `linux-sanitizers` 是 35/36：`renderer.contracts` 在 ASan 下失敗了，一個
  112-byte／2-allocation 的 leak，call stack 整個都在 `libNexoraCore.so` 裡面、在一個
  `core::JobSystem` 的 worker thread 上（`asan_thread_start` → `start_thread`，整條 trace 沒有
  任何 Vulkan/RHI 的 symbol）。已經確認這是既有問題，跟這個 Phase 的改動無關，不是這次工作引入
  的：用 `git stash` 退回前一個 commit、重新 build、重跑，Phase 1a 的 `Dispatch`/
  `CreateCommandList` 改動一個都不在的情況下一樣重現。之前沒被抓到，純粹是因為這是這個 session
  裡第一次 `renderer.contracts` 同時在 ASan 底下跑、又真的有在跑真實 Vulkan（這個 session 之前每
  一次 sanitizer run 都是 Slang 關著的）。這裡先不修——是 `core::JobSystem` 的 thread-lifecycle
  問題，跟 V2-M3 的 RHI/Renderer 範圍是不同的子系統——但先在這裡記下來，不悶著不講，因為這是一個
  真的、可重現的 ASan 發現，之後應該有人接手處理。
  **已修正（2026-09-25）**：`Stop` 現在會 drain 並 join worker，接著在 lifecycle boundary
  釋放 thread closure 及 queue 保留的 storage，不再延後到 wrapper destruction；Core contract
  suite 也涵蓋 capture 釋放及 stop/start 重複使用。這會關閉已記錄的 lifecycle leak，但不改變
  V2-M3 milestone 完成度，也不宣稱新增任何 native-backend parity。
- **這次講精確一點，Phase 1a 真正確立的東西**：`Dispatch` 已經實作，它的 precondition 檢查已經
  用真實 Vulkan 驗證過；`CreateCommandList(Compute)` 現在能動了；`renderer.contracts` 那個
  triangle-frame 測試，只要 Slang 開著，本來就真的有在真實 Vulkan 上驗證 `DrawIndirect`（roadmap
  原本這部分的宣稱站得住腳）。`RecordGPUDrivenExecution` 真正的 culling/compute 輸出，完全還沒
  在真實硬體上驗證過——那完全是 Phase 1b + Phase 2 的工作。

### ✅ Phase 1b — RHI buffer 資源與 compute-pipeline 建立（已完成）

> **更新（2026-09-25）**：下面這幾段描述的是開始 Phase 1a 時找到的缺口。在那之後，另一條並行的
> 工作（`Editor_ImGui_Integration_Plan.md`，由另一個 agent session 推進）已經把真正的
> `Device::CreateBuffer`/`WriteBuffer`/`DestroyBuffer`、
> `CommandList::BindVertexBuffer`/`BindIndexBuffer`/`BindTexture`、`DrawIndexed`、
> `SetScissor`，跟一套正常的 submission timeline（`Submit` 回傳一個 completion value；
> `CompletedSubmissionValue`/`WaitForSubmission`）加進了
> `Engine/RHI/include/Nexora/RHI/Device.h`——已經在這次更新時對照 `main` 確認過真的在那裡。這關掉
> 了這個缺口「完全沒辦法建立/上傳/銷毀 buffer」的那一半。但**沒有**關掉 compute 專屬的那一半：
> `PipelineDescriptor` 沒變（依然沒有 compute 路徑，`VulkanDevice::CreatePipeline` 依然寫死
> `vkCreateGraphicsPipelines`），也依然沒有辦法把一個 buffer 綁成 compute shader 的 storage
> 資源（現在只有 vertex/index/texture binding，全部都是 graphics 導向——不意外，畢竟那份工作的
> 目的是 ImGui 渲染，不是 compute culling）。所以 Phase 1b 現在剩下的範圍變窄了、也變得比較實際：
> compute pipeline 建立跟 compute 資源（descriptor-set）綁定，重用新加的 buffer
> 建立/上傳/銷毀原語，不用重新發明一套。這一節剩下的內容維持原樣，留作當時實際驗證過的紀錄，不
> 事後改寫成看起來像是猜對了的樣子。

在開始 Phase 1a 的過程中對照原始碼確認：RHI **完全沒有辦法建立、上傳、綁定或讀回 GPU
buffer**，而 `Device::CreatePipeline` **無條件只會建出 graphics pipeline**（寫死的
vertex+fragment stage、`vkCreateGraphicsPipelines`），沒有 compute 路徑。具體來說：

- `Types.h` 已經宣告了 `BufferHandle`/`BufferTag`/`BufferDescriptor`/
  `BindingType::StorageBuffer`——但 `Device` 或 `CommandList` 裡完全沒有任何東西會建立、銷毀、
  綁定或 map 它。這些是沒人用的骨架，很可能就是為了這件事先埋下去、卻從來沒做完。
- `VulkanDevice.cpp` 已經載入了需要的原始 Vulkan function pointer（`vkCreateBuffer`、
  `vkGetBufferMemoryRequirements`、`vkBindBufferMemory`、`vkMapMemory`/`vkUnmapMemory`、
  `vkCreateDescriptorSetLayout`、`vkCreateDescriptorPool`、`vkAllocateDescriptorSets`、
  `vkUpdateDescriptorSets`），但只拿來內部用在一個固定用途的東西上：一個綁在 descriptor set
  0/binding 0、給那個寫死的 triangle pipeline 用的 64-byte uniform buffer。這些都沒有公開暴露，
  也不夠通用到可以給 compute shader 的 scene/view/output 資料綁一個任意的 storage buffer。
- 一個真正的 culling compute shader 至少需要：一個唯讀的 scene object 資料 structured/storage
  buffer、一個裝壓縮後 instance 輸出的 storage buffer、一個裝 indirect command 輸出的 storage
  buffer，加上一個小的 view/frustum 參數 uniform buffer——好幾個不同型別、不同大小的 buffer，
  不是現在這個寫死的單一 uniform binding。

要補上這個缺口，代表要擴充共用的 `rhi::Device`/`rhi::CommandList` 抽象介面
（`Engine/RHI/include/Nexora/RHI/Device.h`），加上 buffer 的建立/銷毀/上傳跟一套
compute-resource-binding 機制，並且在現有的 graphics pipeline 建立路徑旁邊加一條 compute
pipeline 建立路徑。因為這些是加在共用介面上的 pure-virtual 新方法，**每一個** backend
（`ValidationDevice`、`VulkanDevice`、`D3D12Device`、`MetalDevice`）都至少要有個最小實作，build
才能繼續過關，即使現在真正需要能動的只有 Validation 跟 Vulkan。這是真正獨立、基礎性的一塊工作
——不是「寫一個 shader」——正好就是這個 repo 一貫規則要求動手前先討論的那種
RHI-wide 介面變更，即使它沒有引入新的第三方依賴或 CI 變更。**已用 backend-neutral compute pipeline kind、四個固定 storage-buffer slot、host-visible upload 與明確標為 test-only 的 bounded readback seam 完成。固定 slot 讓本階段保持狹窄；通用 descriptor builder 仍是後續工作。**

### ✅ Phase 2 — Vulkan 完整 compute 階段（Linux 驗收）

> **更新（2026-09-30）：Linux Vulkan 驗收通過。** 使用 Slang 2026.18 於 Mesa lavapipe 執行 `renderer.v2_gpu_driven`，並設定 `NEXORA_REQUIRE_NATIVE_BACKENDS=1`。RenderGraph 的 compute 與 indirect callback 呼叫 `RecordGPUDrivenExecution()` 共用的階段記錄函式；有限的測試讀回通過 `CompareGPUDrivenResults()`，包含統計數據。GitHub Actions run `36609837931` 的 Linux Development configure/build/完整 CTest，以及 Linux shipping、package/evidence、sanitizer 與 TSan build-contract job 全數通過。本 Work Mode 容器的本地 CTest 因缺少 `clang++` 為 50/51；此環境限制不推翻 CI 成功證據。實體 GPU 效能與 DX12／Metal 目標主機 gate 仍待完成。
>
> 歷史紀錄（2026-09-25）：實作完成，native 驗收待完成。 Shader 與 native test 已涵蓋每個 Phase 2 stage，但在 Slang-enabled Linux Vulkan test 實際執行並通過 `CompareGPUDrivenResults()` 前，不標記 Phase 2 為 ✅。Shader 編譯、Dispatch 未拋例外與 diagnostics counter 都不算驗收證據。

- `GPUDriven.slang` 現在會執行 frustum rejection、distance rejection 與 LOD selection、
  conservative max-depth Hi-Z 測試（包含 relaxed 與 invalidated policy）、visible-instance
  compaction、deterministic material／mesh／LOD classification，以及 indirect-command generation。
- Linux native 驗收會封裝與 `BuildGPUDrivenCommands()` 相同的 scene、view、LOD threshold 與
  Hi-Z pyramid；completion 後才透過 test-only readback 重建 backend result，並要求
  `CompareGPUDrivenResults()` 的每個 instance、command 與 statistic 都一致。
- 驗收 workload 透過 RenderGraph compute 與 graphics pass 執行，驗證兩次 ownership transfer
  後才送出 native indirect draw。正常執行仍然沒有 readback；bounded readback 只存在 correctness gate。
- Deterministic single-invocation kernel 刻意定位為驗收實作：它避免 subgroup／atomic ordering 差異並
  用來證明完整 native semantic。Parallel scan、radix classification 與 production-scale 效能調校仍屬最佳化，
  不會改變result contract。
- ✅ Indirect buffer 現已固定為單一公開 RHI ABI：四個 word 的 non-indexed native draw prefix
  後接五個 classification word（36-byte stride）。C++ 與 Slang 讀取同一份 word-offset include，
  Vulkan 也綁定此 canonical stride；D3D12 與 Metal 必須直接消費同一 record，不得另訂或轉譯
  backend-private command layout。

### ✅ Phase 3 — D3D12 backend

> **更新（2026-10-02）：Windows target-host 驗收已通過。** Backend 現會把四個固定
> storage-buffer slot（`t0`、`u1`、`u2`、`u3`）綁到可 UAV 寫入的 default-heap resource，記錄
> upload copy 與 resource-state transition，執行 Slang-compatible compute kernel，並透過
> `ExecuteIndirect` 消費 canonical-stride buffer。Test-only readback 會在比對前恢復 buffer 的
> recorded state。
>
> 本機 Windows NVIDIA GTX 960 以 `NEXORA_REQUIRE_NATIVE_BACKENDS=1` 執行
> `renderer.v2_gpu_driven`，使用 Windows SDK `dxc` 從 `Shaders/GPUDriven.slang` 產生的
> `sm_6_0` artifact；所有 bounded instance、indirect command 與 culling statistic 都通過
> `CompareGPUDrivenResults()`。CMake 的 Slang compute-DXIL profile 已改為 `sm_6_0`，讓產物可在
> feature-level 11_0-class adapter 使用。這是 D3D12 Phase 3 的 target-host record；Metal
> execution、native queue/timeline separation 與完整 parity 仍是 V2-M3 的 open gate。

- ✅ 已在 `D3D12Device` command list 實作 `Dispatch` 與 `DrawIndirect`，使用
  `ID3D12GraphicsCommandList::Dispatch`、canonical command signature 與 `ExecuteIndirect`。
- ✅ 已把 Phase 1/2 compute shader path 搬到 Windows DXIL，並核對 resource register 與
  D3D12 root signature。
- ✅ 已加入 Windows target-host comparison gate；只有編譯、dispatch counter 或不丟例外的
  command record 不算 acceptance evidence。

### Phase 4 — Metal backend

**2026-10-17 後續實作：** 真正的 `GPUDriven.metal` Artifact、四個清單私有 Binding
重播、Shared-buffer 測試讀回及有界 Worker 所有權，現已取代僅 Smoke 的驗收路徑。
啟用 Slang 的 macOS 測試要求完整階段 CPU 比對、320 組隔離及 48 組 Graph 輸出比對、
強制重疊及失敗批次重用。Linux 可產生 Artifact，但不認證 Metal 執行；Hosted macOS
檢查必須通過。完整 Target-tier Parity 與原生 Queue／Timeline 分離仍待完成。證據保留於
雙語 [V2 圖形計畫](V2_Advanced_Graphics_Capability_Plan.md)。以下舊版 Source-only 實作
說明僅保留為歷史紀錄。

> **Source implementation 已完成；macOS 驗收仍待完成。** Metal 現會建立 compute pipeline 與 shared storage buffer、綁定 storage slot、記錄 `dispatchThreadgroups`，並透過 indirect draw 消費 canonical 36-byte record。Linux portable source-contract test 會守住 entry point，但不宣稱已有 macOS execution 或 CPU／GPU comparison 證據。
>
> **Bug 修正（2026-09-27，僅原始碼審查，未在 macOS 上驗證）：** `LoadShaderLibrary()` 的 fallback
> compute shader 路徑在編譯內嵌 fallback source 後，從未檢查 `compute_function_` 是否為 nil——
> 這跟這個檔案裡其他每一個 Metal object 的建立方式都不一致。把 nil function 傳給
> `newComputePipelineStateWithFunction:error:` 會丟出無法攔截的 Objective-C exception
> （直接 `std::terminate()`，不是可以 catch 的 `std::runtime_error`），而不是優雅地失敗。已補上
> 缺少的 nil check 並丟出 `std::runtime_error`，跟這個檔案既有的模式一致。這個修正無法在這個
> Linux 雲端 session 裡編譯或執行；需要 macOS host 確認它能編譯、且 fallback 路徑行為仍然正確。


- 記錄完整 Kernel 的原生 macOS 執行與 CPU／GPU 比對證據。
- 獨立 Queue／Timeline 與完整 Target-tier 驗收，須等各自證據具備才完成。

### Phase 5 — Target-tier parity 收尾

- 三個 native backend 都能執行同一套 pipeline、在各自的 target host 上通過
  `CompareGPUDrivenResults()` 之後，才勾選 V2-M3 剩下的 gate 項目，並更新
  `跨平台3D_Engine_V2_完整規劃書_v1_4.md` 的 gate checklist 跟進度百分比——在那之前不動。

## 6. 驗證與完成定義

- 每一條新的 native code path 都要通過 `CompareGPUDrivenResults()` 驗證，不是只「編得過、跑不會
  丟例外」就算數。
- Vulkan 的部分（Phase 1-2）在這個 repo 現有的 Linux CI／雲端 gate 上就能完整驗證。
- D3D12 Phase 3 現已有 Windows target-host comparison record；Metal（Phase 4）仍需要 macOS
  target-host execution 與 `CompareGPUDrivenResults()` 證據。完整 parity gate 仍開放，符合這個 repo
  一貫「不虛報未跑過的平台覆蓋」的規則。
- CPU reference（`BuildGPUDrivenCommands()`、`CompareGPUDrivenResults()`）的語意不在這份計畫的改動
  範圍內——是 backend 去符合它，不是它為了遷就某個 backend 而改。

## 7. 風險

- Compute shader 的正確性 bug 很容易引入、也很難在沒有 `CompareGPUDrivenResults()` gate 立刻抓到
  的情況下發現；每個階段都應該跟它自己的比對測試一起落地，不要延後補。
- D3D12 的 `ExecuteIndirect` command-signature 設定是很常見的 layout 對不上的 bug 來源；
  indirect-buffer layout 應該在 Phase 1（Vulkan）就定下來一次，之後照搬，不要每個 backend 各自
  重新定義。
- Async/queue-ownership 行為是 portable contract 的「邏輯追蹤」跟真實硬體 queue 最可能出現落差的
  地方；Phase 2 的 RenderGraph 整合步驟就是為了在 D3D12/Metal 的工作疊上一個沒驗證過的假設之前，
  先把這個抓出來。
- **已修正（2026-10-02）：** 所有 backend（Validation、Vulkan、D3D12、Metal）現在都在
  `DrawIndirect`（`command_count` 已知之處）透過同一條共用規則 `rhi::IndirectDrawRangeFits`
  （`IndirectCommand.h`）驗證完整範圍：`(command_count - 1) * stride + offset +
  DrawIndirectArgumentSize <= size`，且不會溢位。`renderer.v2_gpu_driven` 在 Validation device
  上，以及啟用 Slang 時在真實 Vulkan 上驗證它（已做 mutation 檢查：拿掉任一處檢查測試就會失敗）。
  D3D12 與 Metal 的檢查在 Linux 上只做 source 層驗證，由 `renderer.indirect_range_source_contract`
  守住，仍需在 Windows 與 macOS 上實際執行。以下保留原始發現作為紀錄。
- **已標記、尚未修正（2026-09-27 發現）：** 三個 native backend（`VulkanDevice.cpp`、
  `D3D12Device.cpp`、`MetalDevice.mm`）的 `BindIndirectBuffer` 都只驗證「第一個」indirect
  command 的 bytes 是否落在綁定的 buffer 內（`offset + DrawIndirectArgumentSize <= size`），
  沒有驗證之後 `DrawIndirect(command_count)` 實際會讀到的完整範圍
  （`offset + command_count * stride`）。呼叫端如果綁定了只夠放一個 command 的 buffer，卻畫了
  更多 command，會在三個 backend 上都一樣讀到 allocation 之外——這是參考實作（Vulkan）跟兩個
  較新 backend 共同、對稱存在的既有缺口，不是最近哪個 phase 造成的 regression，所以在這次補齊
  D3D12/Metal parity 的範圍裡不修。之後應該在 `DrawIndirect`（`command_count` 真正已知的地方）
  一次驗證完整範圍，三個 backend 一起修，只修一個會悄悄造成 backend 之間的 contract 不一致。

PR633 原生驗收：兩輪 Windows314/314 實際執行有界 Work Graph 及 Pipeline／Inline Ray，36檢查通過後 Squash 合併；Linux365/365、Metal304/304 Compute 後備通過。詳見[圖形規劃](V2_Advanced_Graphics_Capability_Plan.md)，完整圖形 Gate 維持開放。
有界 SER 後續加入真實 SM6.9 HitObject／Reorder／Invoke 與獨立 OPTIONS22 實際重排回報，Windows 原生證據待驗證。WARP 不證明執行緒重排。詳見[圖形規劃](V2_Advanced_Graphics_Capability_Plan.md)，完整 DXR／SER Gate 保持開放。

DXR1.2 後續加入獨立啟用的二狀態 Subdivision1 OMM Array／BLAS／TLAS 建置及明確允許 OMM 的 Traversal；全部16遮罩對照 CPU 與真實顯式微幾何 Compute，Windows 原生證據待驗證。詳見[圖形規劃](V2_Advanced_Graphics_Capability_Plan.md)，完整 Gate 持續開放。

VRS Tier2 後續加入有界不可變 Rate Image、Snapshot／Reset／Generation 准入與硬體 SV_ShadingRate Witness；Windows Preview 原生證據待驗證，保留明確 Full-rate 後備。詳見[圖形規劃](V2_Advanced_Graphics_Capability_Plan.md)，完整 Ultimate Gate 維持開放。

### Runtime 就緒條件修正與已驗收進階路徑整合

最終8b1c8995 系統 Windows preflight 仍將明確 mip2 解成 mip0，且裝置回報
`software_device=false`。先前僅限制軟體裝置的條件不足；該旗標不能證明 feedback 正確。
所有裝置的原生 feedback 現在均要求明確的隔離 preview runtime 與已測試 SM6.10 profile。
保留原始 support／tier，一般裝置執行既有真正 compute reference。必要 preview 測試仍要求
原生執行及完全相等的輸出／canary，不得選擇 fallback。實體裝置與其他 runtime 路徑仍須
同等原生證據方可驗收。

✅ PR636 已於 push／PR 兩套流程全部38項最終版本檢查通過後合併：Windows315/315、
Linux366/366、macOS305/305；兩個 preview 工作均通過5/5，涵蓋有界 SER／DXR1.2 OMM、
VRS2 witness 與現代配方。此 feedback 分支整合已驗收實作，保留功能 enum 與有界現代
variant 判斷。Preview 工作改為七項測試，包含兩種 feedback barrier 模式及
Node／Feedback／Node。最終整合本機與託管驗證仍須通過；實體效能與完整 V2-GFX gate 維持開放。

整合後最終本機 gate 通過 Development223/223，零失敗／跳過（130.05s）、Shipping Minimal／Monolithic／LTO，以及 Khronos 物件／同步19/19（10.18s），確認41次 layer 插入，零 Validation Error／VUID／SYNC-HAZARD。真正 feedback SDK helper 與 Windows 條件 preview 測試語法以警告即錯誤通過；文件／workflow16/16、清理安全測試27/27 通過。當時仍須通過託管 Windows runtime 就緒狀態及全部最終版本 CI 才能驗收。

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
