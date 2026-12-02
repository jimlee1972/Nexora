# Editor ED-M0 Dear ImGui 整合計畫

> 版本：v1.8｜狀態：施工中；target-host 證據待完成｜
> 更新：2026-10-22｜對應：`Editor_Roadmap.md`（ED-M0）、
> `ADR-0001-Editor-UI-Framework.md`、`Window_Presentation_Roadmap.md`

> **Repository 稽核（2026-10-05）：**施工狀態為**進行中**。下方打勾的 foundation 已存在於
> source 與 contract test，且 **✅ WP0 已通過 baseline exit gate；WP1～WP8 仍待驗收**。Retained GPU resource、
> 直接渲染至 borrowed presentation target、project-owned layout persistence、DPI font-atlas rebuild
> 與 recovery failure contract 已實作。自動化 X11 coverage 現已涵蓋 startup、resize、close、
> corrupt-layout replacement、legacy-layout migration，以及 recover／destructive discard 兩條
> crash/relaunch recovery 路徑。Portable coverage 也會測 stale texture generation、deferred
> font-atlas retirement、所有 DPI bucket，與有界的 512-frame docking/layout soak。Physical-display Linux
> 與 Windows DPI／IME target-host evidence 仍待完成，因此 foundation 打勾不得解讀成 ED-M0 已驗收。

✅ 限定重啟／建置修復（2026-11-12）：四個 DPI 層級的 portable fresh-context 回歸保留保存的
停靠分頁、浮動 Content 位置／大小與完整版面資料；真實 X11 程序重開 gate 也核對已選取的
停靠分頁。明確焦點操作維持可用。測試觀察函式補齊條件保護，桌面矩陣另建置
`BUILD_TESTING=OFF` 圖形版 Editor。[證據](../../Tools/Build/evidence/EditorLayoutBuild-Linux-2026-11-12.md)。
此修復不完成 WP4 實體停靠／輸入 gate 或 ED-M0 驗收。

✅ 相依維護（2026-12-02）：Dear ImGui `v1.93.1-docking` 保留預建字型圖集、有界 DPI 重建及
引擎負責的貼圖回收。字型、復原、Content 字面文字、Apply 與原生顯示的針對性測試均通過。
上游雜湊變更可能讓舊版不透明分頁 ID 的選取狀態在首次升級時回到預設；目前版本的保存／重開
仍有驗證。[驗證證據](../../Tools/Build/evidence/Toolchain-Upgrade-2026-12-02.md)記錄完整 gate 狀態。
整合前 Linux 驗證通過，接上更新主線後仍待手動 CI。實體顯示器及 Windows DPI／IME 驗收仍未完成。

## 1. 目標、驗收邊界與目前事實

ADR-0001 已選定支援 docking 的 Dear ImGui。本文件是 AI agent 完成 ED-M0 時必須遵守的施工規格，
不得另造第二套 window、presentation 或 editor data model。只有 Editor 經 public `RenderSurface` 開啟、
顯示可用的 GPU-backed docked shell、吃到真實 input、正確處理 DPI 與 Windows IME、在正常編輯前提供
recovery，且具備可重現的自動化與 target-host 證據，ED-M0 才算驗收。

Repo 已有 feature-gated `NexoraEditorImGui`、釘版 Dear ImGui docking dependency、context ownership、
input translation、stable-ID docking、live Hierarchy、recovery modal、DPI/theme policy、generation-checked
texture、completion-tracked resource ring，以及經 backend-neutral presentation contract 的 Vulkan／DX12／
Metal native draw recording。這些仍只是 foundation，因 real-display Linux 證據與 Windows DPI／IME
證據仍缺少，因此 ED-M0 保持未完成。

### 已確認實作 checklist

- ✅ 水平滾輪將 Window 向右為正的軸轉換成 ImGui 向左為正的慣例；scrollable-child regression
  與 Windows 10 家用版實機 Inspector 往返涵蓋兩軸。預設場景依儲存要求準備目錄，首次
  Save All／Save and Exit 可成功，批次儲存安全檢查不變。其他 DPI／螢幕、重新 dock 與按住
  輸入切換焦點仍待驗收（[證據](../../Tools/Build/evidence/EditorEDM0-WindowsWheelSaveAll-2026-10-23.md)）。
- ✅ Win32 system key 在轉送 input 後保留預設處理，Alt+F4 會進入應用程式可取消的關閉流程。
  可見視窗 regression 與 Windows 10 家用版實機觀察涵蓋關閉提示、取消及乾淨退出，另補上
  100% IME caret-follow 證據；其他 target-host gate 仍待完成
  （[證據](../../Tools/Build/evidence/EditorEDM0-WindowsAltF4-2026-10-23.md)）。
- ✅ Dear ImGui 與 direct consumer 共用 32-bit Unicode text storage。真正 Rename input 經
  UTF-8 metadata replay 與持久化保留 supplementary scalar value；default font 涵蓋與
  target-host DPI／IME 驗收仍待完成。
- ✅ Graphical shell 是 optional 且隔離於 `NexoraEditorImGui`；Editor Core 不相依 Dear ImGui。
- ✅ Dear ImGui 固定為 `v1.93.1-docking`、已啟用 docking，並停用 unmanaged `imgui.ini`
  persistence。
- ✅ `NexoraEditor --graphical` 建立一個 public `RenderSurface`，並消費其 `WindowEvent` stream
  與即時 `FrameInfo` extent／DPI state。
- ✅ Host 擁有一個 `ImGuiContext`、呈現 stable-ID Hierarchy／Console panel、建立 initial dock
  layout，且 Hierarchy selection 會經 `SceneDocument` round-trip。
- ✅ Portable RHI draw-contract overload 會上傳 vertex/index、套用 scaled scissor、保留 index/
  vertex offset，並由 validation device 測試。
- ✅ Key/modifier、pointer、wheel、focus、Unicode text、DPI 與 IME candidate callback 已有施工
  foundation。
- ✅ Recovery UI 只呼叫 `ProjectWorkspace` recover/discard operation、保留 failure，並提供
  exactly-once result consumption。
- ✅ Production surface overload 會送出 backend-neutral textured/indexed `UiDrawData`；Vulkan、
  DX12 與 Metal implementation 直接記錄 native GPU draw，不再呼叫 `CompositeRgba8`。
- ✅ Production surface 與 validation path 已實作 pipeline、sampler、generation-checked texture、
  bounded upload ring 與 completion-protected retirement。
- ✅ Project-owned layout persistence、DPI font-atlas rebuild，以及 recovery failure／exactly-once
  contract coverage 已存在。
- [ ] Physical-display Linux graphical validation 與 Windows DPI／IME target-host acceptance
  evidence 尚未全部完成。Automated X11 rendering 與 kill/relaunch recovery 已納入 feature-on
  Linux gate。**狀態備註（2026-10-01）：**首次在虛擬顯示器（Xvfb 搭配 Mesa lavapipe）上實際執行該
  gate，暴露出三個真實缺陷，現已修正：Editor 把空的首幀 ImGui 資料視為致命錯誤、X11 視窗忽略
  `DestroyNotify` 並對已被銷毀的視窗再次銷毀（`BadWindow`）、Editor 在可復原的 surface 遺失時以非零
  結束。驗收腳本本身也對已結束的程序呼叫 `kill()`。目前本機連跑 5 次皆通過。這只是虛擬顯示器、僅限本機的
  證據：專用的 CI job `editor-linux-display`（Xvfb、Mesa 軟體 Vulkan、`xdotool`、啟用
  `NexoraEditorImGui`）現在會建置並執行它，且在該測試未註冊時直接失敗，因此以它的最新結果為準；
  另有 Windows/DX12 開發機 smoke 實際開啟 Editor 視窗執行 240 frames，回報 acquired=240、presented=240、ui_draws=717、ui_uploads=1、ui_rejected=0、recovery=none；同一 configuration 的 CTest 為 59/59 通過。這些是 bounded 開發機檢查，尚未覆蓋實體顯示器 Linux 或 Windows per-monitor DPI／IME 驗收。此項維持未勾選。

**Recovery 證據更新（2026-10-02）：**Xvfb 驗收現會對 seeded workspace journal 與其
directory 執行 fsync，啟動真正的 graphical Editor，並在選擇 recovery 前發送 SIGKILL。
測試要求 journal 與已提交 workspace 保持不變，再以 writer 身分重啟，分別驗證 keyboard-only
Recover 與 Discard。即使有 graphical diagnostic，recovery process 非零退出也會讓驗收失敗。
這證明已有 journal 時的突然終止／重啟恢復；它未在 workspace write transaction 中注入 crash，
也不代表實體顯示器／Windows 驗收完成。ED-M0 仍保持 open。

**Persistence failure 更新（2026-10-07）：**workspace-owned 檔案現重用 scene／asset atomic
replacement helper。既有 sibling stage（包含 symlink）保留，replace 失敗不會刪除目的地重試。
Portable 測試保留 committed workspace／model 及新 recovery journal，解決 staging collision
後明確執行 recovery。此項強化 failure 行為，不代表真正寫入中 crash 或 target-host 已驗收。

**Recovery 輸入上限更新（2026-10-07）：**✅ Workspace／recovery read 現共用有界 record
parser，並與 save 共用 4096 個 document、每個 path 1024 UTF-8 bytes 的上限。Portable 測試
拒絕過大／損壞／aliased metadata，保留 committed file、journal 與 authoring state；最大尺寸
CRLF 及最後一行無 LF 仍相容。實體顯示器／Windows recovery 驗收保持 open。

### 「完成」的定義

同一個 commit 必須同時滿足：

1. `NEXORA_ENABLE_EDITOR_GRAPHICAL_SHELL=OFF` 保留 headless Editor，且不 fetch/link Dear ImGui。
2. Feature ON 時，`NexoraEditor --graphical --project=<path>` 只使用一個 `RenderSurface`；Editor Core
   看不到 native graphics API 或 OS window handle。
3. Native path 把 vertex/index data、projection constants、scissor rectangles、font/user textures、alpha
   blending 與 resource transitions submit 到 acquired backbuffer。Production 不再使用 CPU compositor
   （如有充分理由，可只留下明確命名的 test oracle）。
4. Resize、minimize、out-of-date/suboptimal surface status、DPI change、focus loss、shutdown 都遵守
   `RenderSurface` recovery state machine，不 leak 或使用 in-flight resource。
5. Hierarchy selection 經 `SceneDocument` round-trip；recovery failure 可處理；持久化的是 stable panel ID，
   不是 visible label 或 ImGui ID。
6. Linux automated gate 通過；Linux/X11 real-display 證據覆蓋 render/input/resize/recovery；Windows
   target-host 證據覆蓋 per-monitor DPI 與 IME composition/candidate position。未驗證平台必須明列，
   不得由「可編譯」推定通過。

## 2. 固定架構決策

以下決策在 ED-M0 期間視為已定案。若施工需要更改，必須先更新 ADR-0001（或新增 superseding ADR）、
本文件的雙語版本，以及受影響的 contract README，再合併程式碼。

| 主題 | 決策 | 理由／後果 |
| --- | --- | --- |
| UI framework | Dear ImGui docking，固定 `v1.93.1-docking`。 | Immediate-mode UI 適合 custom RHI；不可追 moving branch。記錄確切 tag 與 MIT license。 |
| 取得方式 | CMake `FetchContent`，只有 `NEXORA_ENABLE_EDITOR_GRAPHICAL_SHELL=ON` 才可觸及。 | Dependency 保持 optional；configure-off 在無網路/cache 時仍須成功。本 milestone 不加 submodule 或 system package requirement。 |
| Module 邊界 | `NexoraEditorImGui` 只依賴 public `Editor`、`Presentation`、`Window`、`RHI`；Editor Core 不依賴 ImGui。 | UI ownership 留在 portable document/transaction model 外；`Config/Modules/modules.json` 是權威來源。 |
| Window/presentation | Application 擁有唯一 `RenderSurface`；UI host 只在 frame 內借用。 | 禁止 GLFW/SDL、第二個 swapchain、private native handle 或 backend-specific window creation。 |
| Renderer | 只做一個基於 public RHI 的 backend，不分別複製 ImGui Vulkan/DX12/Metal renderer。Platform-specific code 留在 RHI/Presentation 下。 | 避免三份 renderer 漂移，也能使用 validation-device test。若 public RHI 不足，應擴充 generic RHI 並寫 contract，不可 downcast。 |
| Multi-viewport | 開 docking；OS-level ImGui multi-viewport 延後。 | 額外 platform window 需要 multi-surface ownership 設計。ED-M0 只需 docked main window，`ViewportsEnable` 保持關閉。 |
| Context | 一個 `EditorImGuiHost` 擁有一個 `ImGuiContext`；所有呼叫在 window-owner thread 串行執行。 | Draw data 只借用到下一次 `BeginFrame` 或 context 銷毀；background thread 不得呼叫 ImGui。 |
| ID/persistence | `ProductShell` panel/command ID 是 semantic identity；`###stable.id` 分離顯示名稱。 | 改名／在地化不可破壞 layout 或未來 accessibility semantics。Layout 由 Editor Core 以版本化 workspace 保存，不使用 unmanaged global `imgui.ini`。 |
| Input | `WindowEvent` 是唯一 input source。Key event 帶完整 modifier snapshot；text event 帶 Unicode scalar。 | 不可直接 poll Win32/X11/Cocoa；文字輸入與 shortcut key 分開。 |
| DPI/font | 座標是 logical UI unit；framebuffer scale 與 surface extent 決定 pixel。選定 DPI bucket 改變時重建 font resource。 | 只用 `FontGlobalScale` 是暫時 scaffold，無法保證清晰輸出。Style 必須由 immutable base 導出，避免累積縮放。 |
| IME | Text 由 `WindowEventType::Text` 進入；candidate positioning 經 `RenderSurface::SetImeCandidatePosition`。 | 不向 ImGui 暴露 native window handle；Windows target-host 證據必須存在。 |
| Texture | `ImTextureID` 對應 generation-checked Editor UI texture registry；font atlas 使用保留 entry。未知／過期 ID 使用 diagnostic fallback 並回報錯誤。 | 不可 reinterpret 任意 pointer/raw RHI handle；ED-M1 thumbnail 重用 backend 前必須具備。 |
| Recovery | Data layer 擁有 journal operation；UI 在正常編輯前提供 recover/discard，失敗時 modal 保持開啟。 | UI 不自行刪除或改寫 journal；每次 choice 只消費一次。 |
| Accessibility | Stable panel/command ID 是 semantic seed；native accessibility 留給 ED-M7。 | Dear ImGui 沒有 accessibility tree。ED-M0 記錄 handoff 並提供 keyboard-operable recovery/basic shell，不得宣稱 screen-reader 完成。 |
| Failure policy | 預期的 surface state 跳過／重建 frame；invalid contract 回 typed status/error；programmer invariant 在 Development assert。 | 禁止靜默 fallback 到 private renderer、exception 穿越 module boundary、minimized 時 busy loop。 |

## 3. Ownership、lifetime 與 frame contract

必要的 ownership graph：

```text
NexoraEditor process
  ProjectWorkspace / World / SceneDocument / ProductShell（application 擁有）
  RenderSurface（application 擁有並 drain）
  EditorImGuiHost（擁有 ImGuiContext 與 renderer cache）
    font atlas + UI texture registry + per-frame upload allocations
    借用的 WindowEvent span、models 與 acquired frame target
```

以下 frame 順序是強制 contract：

1. `RenderSurface::BeginFrame()` pump event，並 acquire 或描述 next target。
2. 用 `RecoveryAction` 解讀 `SurfaceStatus`。Abort 就退出；skip 不開始 ImGui render submission；
   recreate/resize 必須在記錄新 frame resource 前完成。
3. Borrowed event span 只 feed 一次，按 queue 順序處理 focus、pointer、button、wheel、key/modifier、
   text、close、resize、DPI。
4. 在 `BeginFrame` 後讀 `FrameInfo()`；把目前 logical extent、DPI、framebuffer scale 傳給 `SetDisplay`。
   Zero extent 代表 suspended/minimized：等待 event，不 allocate。
5. 依序且各一次呼叫 `BeginFrame(delta)`、建立 dockspace/panel/modal、`EndFrame()`。
6. 將 `ImDrawData` 轉成 RHI command：upload buffer、bind projection/pipeline/texture、套用 `DisplayPos` 與
   `FramebufferScale` 後 clamp scissor、依 callback policy 執行 callback，再以 `IdxOffset` 加
   `VtxOffset` draw。
7. Transition 到 presentation state、submit，最後只呼叫一次 `RenderSurface::EndFrame()`。
8. Upload/font/descriptor resource 只能在保護其最後使用的 completion value 完成後 retire。退出時先
   wait/drain，再 destroy host，最後 destroy surface。

Borrowed span、`ImDrawData`、acquired image handle 不可跨 frame cache。`ProjectWorkspace`、
`SceneDocument`、`ProductShell` 必須活過 `DrawProductShell` 呼叫。更改這些規則時，須同步更新
`Engine/EditorImGui/README.md` 與所屬 RHI/Presentation README。

## 4. 依序施工計畫

AI agent 必須依順序執行 work package。每個 package 都要以 focused test 與 `git diff` review 收尾；
不可把全部工作塞進一個無法 review 的變更。Checkbox／狀態只反映 repo 事實，不表示意圖。

### WP0 — Baseline 與 reproducibility audit

**狀態：✅ baseline exit gate 通過（2026-10-05）。**

[驗證紀錄](../../Tools/Build/evidence/EditorEDM0-Linux-2026-10-05.md)：feature OFF 71/71、
ON 加 Slang 115/115，皆無 skipped；Shipping engine build 通過。§6 驗收對照明列仍缺的
target-host 證據。此處僅完成 WP0，ED-M0 尚未完成。

1. 讀 `CLAUDE.md`、Editor、EditorImGui、RHI、Window、Presentation README、ADR-0001 與兩份相關
   roadmap；編輯前先記錄 contract 衝突。
2. Configure/build/test `linux-development`；若更動 RHI ABI、module dependency、exported header 或
   link boundary，另跑 `linux-shipping`。
3. Graphical feature OFF 與 ON 各 configure 一次；確認 OFF 不 populate `nexora_imgui`，ON resolve 到
   pinned tag；validation note 記錄 resolved revision。不可 commit `_deps`、build tree 或
   `CMakeUserPresets.json`。
4. 盤點現有 test（`editor.imgui_contract`、presentation contract、module graph），把後續每一個驗收條件
   對應到 test 或 target-host checklist。

**Exit gate：**乾淨的 baseline result 與明確 gap list。若 configure 需要網路但沒有 cache，回報環境限制；
不可靜默關閉 feature。

✅ Context move lifetime 已強化：`editor.imgui_context_lifetime` 驗證 destination context
釋放、source context 移轉、self-move、其他 current context 保留與 allocator 平衡；此修正
不取代 target-host 視覺驗收。

### WP1 — 讓 public RHI 足以表達 ImGui

**狀態：source 與 validation contract 已實作；native target-host validation 仍待完成。**

✅ Linux 自動化 Vulkan validation slice 已通過：修正 attachment load／blend 同步與
SPIR-V feature negotiation；display／native gate 現會拒絕 exit-zero validation error。
詳見[驗證紀錄](../../Tools/Build/evidence/EditorEDM0-VulkanValidation-2026-10-06.md)。
實體顯示器與其他 target-host 證據仍待完成；WP1 尚未驗收。

1. 對照 `ImDrawVert`/`ImDrawIdx` 與每個 `ImDrawCmd` field，稽核 public RHI capability。必須能表達
   dynamic vertex/index upload、orthographic constants、alpha blending、depth test/write off、cull-none、
   scissor、sampled RGBA texture、indexed base-vertex draw。
2. 只新增缺少的 generic primitive，不得加入以 ImGui 命名的 RHI type。定義 texture upload row pitch、
   sampler/filter/address mode、descriptor lifetime、shader visibility、completion/fence ownership；若 contract
   有變，同步更新 `Engine/RHI/README.md`。
3. Generic primitive 先在 validation device 實作及 contract-test，再做 Vulkan。DX12/Metal 必須在各自
   target host 可編譯後才可視為 portable；未實跑前 acceptance 不勾選。
4. 經既有 shader pipeline 加入 deterministic shader source/reflection；禁止在 `EditorImGui.cpp` 內嵌
   backend-only ad-hoc bytecode。

**Exit gate：**validation-device test 證明 state transition、binding、scissor、indexed offset 與 resource
retirement；Vulkan offscreen frame 沒有 validation error。

### WP2 — 實作 retained GPU renderer resource

**狀態：source 與 validation contract 已實作；native target-host validation 仍待完成。**

✅ Native surface 更換現以 process-local resource-domain token 使 atlas upload acknowledgement
失效；resize／move 保留 domain，teardown 使其失效。Native lifetime gate 涵蓋 DPI 往返與
穩定配置（[紀錄](../../Tools/Build/evidence/EditorEDM0-SurfaceLifetime-2026-10-06.md)）；實體 visual／lifetime 與不可用 target-host 證據仍待驗收。

✅ Public-RHI user texture ID 現在 renderer release 與 device replacement 後保留單調 generation。
回歸測試要求多次 cache reset 後 stale ID 仍無效且使用 diagnostic fallback；generation
耗盡不會 wrap 成舊 ID。

✅ Native user image 現有 owning RGBA8 登錄入口（64 個 live slot、16 MiB、每張上限 1024x1024）。
Backend binding 前的 generation 檢查拒絕 stale／foreign ID，domain 更換會重送 live image。
Native 測試涵蓋 pixel 複製、fallback、容量上限與超過 4096 次 upload；DX12 descriptor
回收等待 GPU completion，Vulkan resize 保留 texture。
✅ [Final-head hosted 證據](../../Tools/Build/evidence/EditorEDM0-NativeImages-2026-10-06.md)：
Linux／Vulkan 140/140、Windows／DX12 123/123、macOS／Metal 122/122，三個原生 backend
均完成 4290 次 upload。全部 18 個 selected CI job 通過，包括 sanitizer 與 Shipping package。
實體顯示器、已安裝 IME 及 visual-legibility／glyph coverage 驗收仍待完成。

✅ Renderer draw-command contract 現宣告 base-vertex 能力，支援超過 65,535 vertices 的
draw list。Reset-state callback 會還原 public-RHI binding；native packet 自行擁有 state。
不支援的 application callback 會在 submit 前拒絕整個 packet，不再靜默略過。
Portable 回歸使用真正分段的 draw list 與 callback rejection；實體顯示器／backend 視覺驗收仍保持 open。
[Linux 驗證紀錄](../../Tools/Build/evidence/EditorEDM0-DrawContracts-Linux-2026-10-22.md)
分別記錄完整套件的失敗與未改 source 的重跑結果。

1. 在 `EditorImGuiHost` 下建立 renderer-owned state：pipeline、sampler、font texture/view、descriptor
   binding、有限大小的 per-frame vertex/index upload buffer ring。知道 device/format 後才 lazy-create
   stable resource；禁止每 frame create/destroy pipeline 與 font texture。
2. Upload 真正 RGBA32 font atlas，把 registry ID 設進 `io.Fonts->TexID`，並在 context/font/DPI generation
   改變時重建。舊 generation 只能在 GPU completion 後 retire。
3. Flatten 或 stream 全部 draw list 且保留 per-list base offset；projection 由 `DisplayPos` 與
   `DisplaySize` 算出；支援 16/32-bit `ImDrawIdx`。
4. 每個 command 都要：處理 reset-render-state callback、明定 application callback policy、轉換/clamp
   clip rectangle、跳過空／越界 clip、bind generation-checked texture，並呼叫
   `DrawIndexed(ElemCount, ..., IdxOffset, VtxOffset)`。
5. Shader output 與 surface format 的 premultiplied/non-premultiplied blending 要一致；明確處理 sRGB 與
   UNORM。用 pixel-readback golden case 覆蓋 color、alpha、font UV、overlapping clip、non-zero display
   origin、non-zero vertex offset。
6. Allocation 必須有上限與可觀察性：需要時 geometric growth，completion 後重用；暴露 vertex、index、
   draw call、reallocation、rejected texture metrics。

**Exit gate：**重複 offscreen frame 產生穩定 pixel 與 allocation count；resize/font rebuild 不 leak；
sanitizer/validation 沒有 stale handle 或 out-of-bounds。

### WP3 — 把 renderer 接到 acquired presentation image

**狀態：Vulkan、DX12 與 Metal source 已實作；target-host validation 仍待完成。**

1. 為 renderer 增加最小的 public `RenderSurface` frame-target access，優先選 callback/encoder 或只在
   `BeginFrame` 到 `EndFrame` 間有效的 borrowed RHI target descriptor。禁止暴露 `VkImage`、
   `ID3D12Resource`、`MTLTexture` 或永久 image handle。
2. 定義 initial/final state、format、extent、generation，以及 resize/recreate 時的 invalidation。
   Presentation 繼續擁有 acquisition、synchronization、present。
3. 以 WP2 共用 command recording 取代 production `Render(RenderSurface&)` CPU loop；draw-list traversal
   最多只有一份實作。
4. 依 `RecoveryAction` 處理 `OutOfDate`、`Suboptimal`、`Occluded`、`Suspended`、device loss、close。
   Minimized 不可 spin；沒有 acquire 的 frame 不可呼叫 `EndFrame`。
5. 同一變更更新 `Engine/Presentation/README.md`、`Engine/EditorImGui/README.md`、module dependency、
   exported API test。

**Exit gate：**graphical executable 經 public surface present GPU-rendered ImGui；不再存在 per-frame
full-screen CPU RGBA buffer 或 readback/upload round trip。

### WP4 — 強化 input、docking、persistence 與 command routing

**狀態：portable core 與 versioned project-owned layout round-trip 已存在；target-host 證據未完成。**

1. 保留完整 key mapping（navigation/editing、punctuation、keypad、F1-F12、alphanumeric、左右 modifier），
   加入 press/release 與 modifier snapshot 的 table-driven test。
2. 測試 pointer leave/focus loss，確保 deactivation 後不殘留 stuck button/key。Wheel 固定
   horizontal=`value0`、vertical=`value1`，且只 normalize 一次。
3. Initial dock layout 固定為 Hierarchy 左、Inspector 右、Console 下、center reserved。只在新 workspace/layout schema
   建立；之後 restore Editor-owned versioned layout。未知／缺少 panel ID 只診斷並忽略，不 crash。
4. Shortcut 先經 `ProductShell` command ID routing，再進 panel behavior。依 ImGui capture flag 決定
   gameplay/scene tool 是否收到 pointer/keyboard；不得以 visible label 當 command identity。
5. `ViewportsEnable` 保持關閉，增加 assertion/test，避免 ImGui upgrade 偷偷建立 native platform window。

**Exit gate：**synthetic-event automated test 通過、layout round-trip；real X11 session 證明 typing、shortcut、
drag docking、wheel axis、focus loss、close。

本輪獨立 X11 held-key repair 已採每 client detectable repeat、legacy client 僅正規化
已在 Xlib queue 的相鄰 genuine release／press pair，並於 focus loss／destruction 清除 held-key
狀態。Split arrival 正常轉送而不等待；相同 server timestamp 只是 legacy heuristic，不是萬用
硬體分類器。相同 probe／shim 的公開舊 backend 負控制與修正後正控制，均保留 25 次文字
commit，實體轉換由 25 組 press／release 降為一組。獨立 focus-clear mutant 被 M-key oracle
判失敗，還原來源則通過。精修 matcher／native 測試 2/2 通過、耗時 1.92 秒；Shipping 實際
編譯變更的 X11 object，fresh GUI-off server build 亦通過。舊 X11-only 368-test attempt 在
282 項通過後主動中斷（test 283 期間 SIGINT），5,535 個 frozen hash 均未變；不是完整通過。
歷史 bc4 來源結果（早於 detectable-repeat 邊界修正）：
<!-- combined-font-input-plan:start -->
✅ 獨立 X11 長按鍵修正與字型／輸入整合 Linux 驗證 **368/368 通過、無失敗／跳過，1639.24 秒**，source hash 均未變。
歷史 366 與中斷的舊 368 紀錄分開保留；最終 head CI 另為合併 gate；目標主機 runtime／實體驗收仍 open（Editor 0/8）。
<!-- combined-font-input-plan:end -->

<!-- detectable-input-plan:start -->
✅ Detectable-repeat 邊界修正與最新來源整合 Linux gate **368/368 通過、無失敗／跳過，1646.65 秒**，
5,535 個 frozen hash 均未變。同一新 probe 對照區分舊 library 1/1 與修正後 20/20 實體按鍵，
保留全部 20 次文字 commit 及既有 legacy／focus／lifecycle oracle。歷史 bc4 結果分開保留；
最終 head CI、目標主機／實體驗收另列 gate，Editor milestone 維持 0/8。
<!-- detectable-input-plan:end -->

這是獨立工作，不代表已 review／完成無法取得的歷史 05a5 候選，也未將所有歷史 native stall
歸因。[X11 scoped 證據](../../Tools/Build/evidence/EditorEDM0-X11HeldKey-Linux-2026-10-22.md)
保留 injected legacy capability 限制；實體 target-host、Windows／已安裝 IME 與完整 WP4
驗收維持 open，Editor 整體 milestone 仍為 0/8。

### WP5 — DPI、font 與 theme

**狀態：live extent/DPI forwarding、bucketed font rebuild 與 production GPU atlas upload 已有；
Windows 證據仍待完成。**

✅ 非有限 display dimension 與 frame delta 現使用既有安全下限；多幀 portable 回歸
確認 NaN／infinity 不會污染 frame state，且保留有限輸入的行為。

✅ 有界宿主字型載入與 atlas coverage 已實作，並通過 Linux 完整 gate。
Physical-host 驗收分開追蹤。Host 現擁有有界 scalable-font plan，固定
profile 共 7182 個 scalar：5401 個繁中常用字、pinned SimplifiedCommon、注音／標點與
U+1F600／U+1F642，硬上限為 8192。來源使用 native Unicode path、有限 Linux／macOS 預設、
TC family／outline 選擇與明確 missing／fallback 診斷。Windows 可選 `seguiemj.ttf` 排在
Symbol 前，仍走同一 outline policy，不推論 Windows runtime 或彩色字型已驗收。TTC 的
10 個 face 與最多 4 個 admitted face 不同；每檔 32 MiB／source 64 MiB、4096²／RGBA atlas
64 MiB 是各自限制，不是總峰值記憶體保證。Trusted-source preflight 不是一般惡意字型 sanitizer；
bitmap-only emoji 不代表 scalable coverage。

已實作的 portable `editor.font_glyphs` 為 0.21 秒通過。真實 Linux 預設來源量測選到
Noto Sans CJK TC face 3 與 DejaVu Sans，7182 個 profile member 中有 54 個 missing；
A、中、U+1F600 有 ink，U+1F642 仍缺。這是已觀察到的限制，不是完整 profile／可讀性驗收。
初次明確配置官方 monochrome Noto Emoji 時，U+1F642 出現 ink，仍有 53 個 raw missing。
baseline 修正後來源重跑已確認相同 sample／missing 結果；Linux 完整 suite 為 366/366 通過，
無失敗或跳過，耗時 1570.09 秒；native preview 亦通過原有 45 秒期限。Windows CP950 條件對照
與 Windows／macOS runtime 仍未驗證。[Glyph 證據](../../Tools/Build/evidence/EditorEDM0-GlyphCoverage-Linux-2026-10-22.md)
將完整／針對性結果與 target-host 未完成項目分開保留。Shipping 排除 Editor；另跑的 Monolithic
Development font build/test 也已通過，驗證 static ownership，不變更 Shipping policy 或 CI。實體 Linux、Windows DPI／已安裝 IME
與 ED-M0 驗收維持 open，Editor 整體 milestone 仍為 0/8。

1. 定義小型 DPI bucket policy（例如 nearest supported scale 加 hysteresis）與 immutable base style；bucket
   改變時由 base 重算，禁止再縮放已縮放的 style。
2. 依 bucket pixel density 重建 atlas，同時維持 logical widget size；在 frame boundary 原子切換 font
   texture generation，延後銷毀舊 GPU resource。
3. Acquisition 後的 `FrameInfo` 是唯一真值。測 same-frame resize+DPI、monitor move、minimize/restore、
   fractional scale、rapid change。
4. 交付一套對比度足夠的 first-class dark theme；per-user theme editor 不屬於 ED-M0。

**Exit gate：**Windows 100%、125%、150%、200% screenshot/checklist 證明 text 清晰、hit target 正確、
無 cumulative scaling、無 stale extent frame。

歷史 PR699 的 Linux 366/366 證據與待完成 combined run 分開保留。舊 `7c294` revision
在 MSVC 遇到 C4459 shadowing 與 C4996 CRT environment 編譯失敗；已套用的修正重新命名
參數，並持有／釋放 secure CRT environment copy。Windows compilation CI 與 target-host
runtime／IME 證據仍是獨立必要關卡。

### WP6 — IME 與 Unicode

**狀態：event forwarding 與 candidate callback 已有；target-host 證據未完成。**

Unicode scalar 保存、真正 atlas glyph coverage 與已安裝 IME 行為是不同 oracle。已通過的 cloud
glyph pipeline 測試不觀察 native composition／candidate window；target-host 各列仍須獨立完成。

1. 驗證 Unicode scalar（含 supplementary-plane）；無效 scalar 不可送進 `AddInputCharacter`。Key event
   不得重複產生 text event。
2. 每個 active frame 更新 `Platform_SetImeDataFn` 借用的 surface；frame/surface 結束即清除，避免 callback
   dereference 已銷毀 surface。
3. 把 ImGui logical cursor coordinate 經 viewport origin 與 DPI 轉成
   `SetImeCandidatePosition` 所要求的 client-pixel coordinate。
4. Windows 使用 Microsoft Pinyin 或另一個已安裝 IME 測試 composition start/update/commit、cancel、移動
   input cursor、切換 DPI/monitor、candidate positioning。Unsupported X11 行為不得當作 Windows 證據。

**Exit gate：**Windows recording/screenshot 與 checklist 證明 committed text 恰好一次，且 candidate 在至少
兩種 DPI 下位置正確。

### WP7 — Recovery UX 與基本 keyboard accessibility

**狀態：modal/data-layer call 與 automated X11 kill/relaunch 的 recover／destructive discard
coverage 已有；physical-display 證據仍待完成。**

✅ Recovery UI 現保存 project UUID／root 的 owning scope。切換或卸載會取消舊 popup
操作、錯誤與 pending result；持續按住或排隊的 activation 必須釋放並經過 neutral frame，
新提示才接受操作。Journal 消失時關閉 stale prompt，保留成功的同 scope 結果供恰好消費一次。
Portable 真正 pointer／keyboard 測試涵蓋 1x／2x、root／UUID 切換、卸載、延遲輸入、
failure 與新操作；實機 keyboard／recovery 驗收仍保持 open。
[Linux 驗證紀錄](../../Tools/Build/evidence/EditorEDM0-RecoveryScope-Linux-2026-10-22.md)
分列新 contract 與原有 native fixture 的失敗／重跑結果。

1. 正常編輯可互動前偵測 journal。Recovery modal 取得 focus、限制 keyboard navigation，明確提供 Recover
   與 Discard；Discard 要有清楚破壞性文字，不能因 default button 取得 focus 就執行。
2. 只呼叫 `ProjectWorkspace::RecoverWorkspace`/`DiscardRecovery`。Operation 執行中防止 duplicate submit；
   失敗時保留 journal/modal、顯示可處理錯誤，允許 retry 或 safe exit。
3. Data-driven test 覆蓋 no journal、recover/discard success、recover/discard failure、恰好一次的
   `TakeRecoveryChoice`。Process-level test 在 journal durable 後 kill、relaunch 並驗證選擇。
4. 驗證 shell/modal keyboard traversal 與 visible focus。記錄 ED-M7 secondary accessibility tree 缺少的
   semantic data；plugin 不得 inspect ImGui widget tree。

**Exit gate：**自動化 failure path 通過；real-display kill/relaunch session 證明 recover/discard，且不損失
所選 policy 之外的資料。

### WP8 — Target-host matrix、證據、清理與 milestone 更新

**狀態：automated Linux X11 smoke/recovery 已實作；physical-display Linux 與 Windows 證據仍待
完成。**

✅ Desktop CI 現在 Linux、Windows/DX12、macOS/Metal 啟用 graphical feature，
要求 ImGui contract 與 Windows DPI/IME test 確實註冊，並保留完整 verbose log。
Windows native candidate contract 現重複 100/125/150/200% scale round trip，
確認隱藏 candidate 與 frame 結束後均不可更新位置。Target-host 執行結果與
實體顯示器／installed-IME 證據仍須驗收。

✅ Synthetic input fixture 明確採用 portable Ctrl 語意；Undo／Redo 另以 native macOS
Cmd／Super 行為驗證。Production 保留平台原生的 ImGui input policy。
Fixture cleanup 在 workspace／file owner 銷毀後執行，canonical scene fixture 採 binary
寫入，Linux shortcut gate 明確取得 Scene canvas 焦點。
Shipping package verification 將失敗 native subprocess 診斷同步至 CI stderr，每個 stream
上限 8192 characters；完整 log／artifact 與驗收檢查維持原樣。
Supporting Showcase Lab gate 等待已送出的 export 結果，不再假設 150 ms 內完成；
input 只送一次，全部 data／pixel 斷言仍需通過。
Close gate 另等待已變更且穩定的 resized native pixels，不再採固定 200 ms delay；
resize generation 與最終 lifecycle counter 仍需通過。
Editor display shortcut 採用與 selector 相同的 100 ms native key transition，
讓 ImGui trickling 與 GPU frame 觀測原始 press／release sequence。

✅ Native prefab workflow 現觀測實際 GUI focus／key／pointer phase 與複製的 history control
位置／admission，在完整 property revert 前檢查兩項 edit 均已提交，並確認單次 Undo／Redo
gesture 恰好呼叫 history 一次。失敗時保留 project、baseline／Undo asset、兩個 process
stream 與附時間的 input record。這補足診斷與輸入同步缺口；先前整體 Undo 失敗未保留
原始 asset，因此確切根因仍未證實。既有 data assertion 與 180 秒 whole-case deadline
維持必要。詳見 [prefab 調查證據](../../Tools/Build/evidence/EditorEDM0-PrefabInput-Linux-2026-10-22.md)。

✅ Game View option observer 亦排除 ImGui 隱藏的 popup sizing frame：暫時的 item rectangle
不代表輸入已可用。Portable regression 使用相同的開啟與選取 gesture，在舊 library
失敗、在只回報 visible／enabled item 的新版 observer 通過。Native 32-cycle 與完整 gate
結果記錄於上述調查證據；尚未釐清的 Scene Meshes shortcut 失敗仍由既有 native X11 調查追蹤。


✅ Scene comparison／publication 與 center／mesh native fixture 亦複製實際 GUI shortcut
phase／admission 與真正的 scene Undo 次數。共用 driver 確認每個 physical phase，保留原有
result／whole-case deadline、確切 serialized data、archive 與 pixel 檢查。送出 gesture 前
先記錄 output offset，避免輸入確認期間已讀到的結果被漏掉。失敗 project 與兩個 output
stream 均保留；缺少 processed input record 的歷史 request／Undo 原因仍未證實。
整合證據記錄於上述調查文件。

✅ Signed-package fixture 亦先觀測實際 source marker，再執行原有 pixel 檢查與單次選取，
保留 signature／lifecycle／read-only／source-integrity assertion，不再假設 marker 位於
固定的 startup pixel rectangle。

✅ 場景檔案 fixture 亦觀察實際可見的 Content 控制項與已輸入的改名文字，
搬移前先確認預期的 dirty 節點編輯，失敗時分別保留各項檔案狀態。
原生預覽測試觀察實際縮放軸命中與拖曳預覽階段，再驗證原有精確 transform、Undo 與像素條件。

✅ Game fixture 分別觀察保留的 F5／F6／F10 階段與實際 UI 請求次數，移動按鍵仍走 runtime 路徑。
每次重開共用單一 binary reader，失敗保留 project／input／output；Start 與 Game viewport
檢查共用原有十二秒期限。Runtime 執行及原有 pixel／source assertion 仍須獨立通過。

✅ 32 循環 Play soak 亦在 Start 前，於既有啟動期限內建立同次、精確且穩定的 Scene 取樣，
失敗保留 reference／actual 取樣及差異範圍；原有像素相等、生命週期／輸入／RSS 與輸出上限皆保留。

✅ 原生流程另觀察單次 Ctrl+O 請求與真正的 Path 對話框焦點／文字、Game canvas 擷取，
以及單次 Run 前的確切 Build argv。Soak 的擷取／seed／motion 共用原有三秒結果期限。
來源檢視使用真正的 Scene marker／控制項，要求恰好一筆 scoped report；滑鼠按鈕放開
先觀察 gameplay neutral 與已接受的 draw pose，再執行原有精確像素比對。
Queue admission 不代表實體畫面已完成顯示。既有期限、source／history／read-only 與
RSS／生命週期斷言皆保留；失敗保留 input／stream／RGB。
Marker 觀測排除 hidden／sizing frame，原生點擊前重新核對處理後的位置，只點一次。
Rebase 保留原本 consent、Escape、Ctrl+Y 與 history 路徑。
整合後 Linux 完整 gate 為 365/365 通過且無跳過；確切結果與先前失敗嘗試記錄於上述證據。Fresh-head CI 與 PR 合併仍是獨立必要關卡。

✅ Target-host 證據工具現透過 `Tools/Editor/EditorTargetEvidence.py` 提供完整 Linux／Windows
操作者 checklist（[使用方式](../../Tools/Editor/README.md)）。紀錄包含確切 argv、binary hash、
source／configuration／host／backend metadata 與附雜湊的 artifact 副本；validator 重新檢查所有
必要 row 與 bounded native smoke log。Windows 必須分別記錄 100／125／150／200% 與 installed-IME、
caret／candidate 操作。缺項或僅虛擬顯示器的紀錄維持 incomplete。`COMPLETE_OPERATOR_RECORD`
代表完整的操作者佐證，不是自動核准 ED-M0。舊 PowerShell 訪談僅屬初步紀錄，不滿足此完整矩陣。
Artifact（包含 smoke log）的循環 symlink 也會回報 incomplete；對以 `RuntimeError`
回報循環的 Python 版本，不再出現 traceback，亦不改寫送交的 evidence。
Portable `build.editor_target_evidence` 只驗證證據收件規則；physical Linux 與 Windows DPI／IME
gate 在收集並審閱實機 artifact 前仍維持 open。
詳見 [Linux 工具驗證](../../Tools/Build/evidence/EditorEDM0-EvidenceAdmission-Linux-2026-10-20.md)。

1. Clean tree 執行 §6 完整 Linux gate。WP1/WP3 更動 linkage/API boundary，因此也跑 `linux-shipping`。
2. Real X11 display 執行 launch、font/text 可見、Hierarchy selection、docking、各類 input、resize/
   minimize/restore、recovery checklist；記錄 command、commit、backend/device、result、artifact location。
3. Windows 以 graphical feature build Development，再執行 DPI/IME checklist。Shipping 另驗證 engine
   build：目前產品政策在 Shipping 強制 `NEXORA_ENABLE_EDITOR=OFF`，因此 Shipping 加 graphical
   shell 會在 configure 被拒絕。Shipping Editor 必須另有產品／build-policy 決策；不可繞過 guard，
   也不可把 Shipping engine build 當成圖形驗收。只有 surface 真正選擇 DX12 時才能宣稱 DX12，
   Vulkan result 不可代替。
4. 只有宣告 macOS Editor support 時 macOS/Metal 才成為必需 supported-backend parity；macOS target host
   實跑前只能列 unverified，不可列 passed。
5. 移除 production CPU compositor/dead scaffold、更新 contract README、同步雙語 roadmap、review final
   diff，最後才更新 ED-M0 狀態。只有 panel 存在不構成驗收。

Windows 初步觀察曾用 `Tools/Editor/RecordEditorWindowsEvidence.ps1` 記錄（smoke 自動執行；DPI/IME 項目由操作者回報，預設為 `blocked`）。**狀態備註（2026-10-10）：** 腳本已在單螢幕 100% 的 Windows 主機上執行一次。操作者回報英文輸入正常，
但中文／注音的組字與送出的中文都看不到。之後修正了兩個原因：`WM_IME_COMPOSITION` 被攔截而沒有交給
`DefWindowProc`，系統的組字／候選窗因此從未顯示；Editor 的字型貼圖只含預設的拉丁字型，送出的中文沒有字形
（Windows 上現在會合併系統中文字型）。該次執行記錄的 IME 項目早於此修正；組字本身不顯示時，
`ime.composition_cancel` 的通過沒有意義。IME 證據必須重新記錄，而跨螢幕 DPI 項目仍是 blocked，
因為只有一個縮放比例的螢幕。

**Exit gate：**每個必要 evidence row 都有 link/result，沒有任何 required row 寫「assumed」。

## 5. 技術問題與解法登錄表

| 問題 | 必要解法 | 禁止捷徑 | 驗證 |
| --- | --- | --- | --- |
| RHI 缺 renderer operation | 新增 backend-neutral RHI contract、validation implementation，再做 native implementation。 | EditorImGui include Vulkan/DX12/Metal header 或 downcast device。 | Validation trace 加 native validation。 |
| Swapchain image 由 Presentation 擁有 | 借用帶 generation/state contract 的 frame-scoped RHI target/encoder。 | 另建 swapchain 或暴露永久 native image handle。 | Resize/recreate stress 與 stale-generation rejection。 |
| GPU/CPU lifetime 不同步 | Completion-tracked ring buffer 與 deferred destruction。 | 除非 contract 保證完成，否則不可在 `Submit` 後立刻 destroy upload/font resource。 | Multi-frame validation/sanitizer stress。 |
| Font atlas 目前只是 placeholder | Upload 真 atlas pixel，每 generation 保留穩定 texture registration。 | Bind 1x1 texture 或每 draw 重建。 | Font pixel golden 與穩定 allocation metric。 |
| 任意 `ImTextureID` | Generation-checked registry 加 fallback/error。 | Cast pointer/raw handle。 | Valid、stale、unknown、destroyed texture test。 |
| Clip/offset bug | 套用 display origin/framebuffer scale、clamp、保留兩種 offset 與 index width。 | 假設 origin zero 或只有 16-bit index。 | Synthetic multi-list draw golden。 |
| DPI 模糊／累積放大 | Bucketed atlas rebuild；style 從 immutable base 產生。 | 只靠 `FontGlobalScale` 或重複 `ScaleAllSizes`。 | Multi-DPI screenshot 與 numeric style test。 |
| Shortcut/text 重複 | Key route command；只有 text event 加 character；遵守 capture/focus。 | 由 virtual key 推導文字。 | Unicode 與 shortcut collision test。 |
| IME use-after-free／位置錯 | Frame-scoped surface binding，加 logical-to-client-pixel conversion。 | 永久 cache native handle/raw surface。 | Destroy/recreate 與 multi-DPI IME test。 |
| Corrupt recovery journal | 保留 journal、顯示 error，依 data-layer policy 提供 retry/discard。 | Auto-delete、auto-recover、隱藏錯誤。 | Injected I/O/corruption test。 |
| Configure 時無網路 | OFF build 獨立；ON build 清楚失敗或使用核准的 pre-populated cache。 | Fetch unpinned branch 或靜默 build stub。 | Clean configure OFF/ON。 |
| Scope creep | 限制在 shell/Hierarchy/Console/recovery；延後 Content Browser、viewport gizmo、PIE、profiler。 | 因有 dock window 就把後續 Editor milestone 標完成。 | Roadmap review。 |
| 預設 1.0 DPI bucket 下 font atlas 永遠沒建立（`dpi_bucket` 預設值 `1.0F` 剛好等於 `DpiBucket(1.0F)`，導致第一次 `SetDisplay()` 是 no-op，之後 `NewFrame()` 撞上 ImGui 的 `IsBuilt()` assertion） | 把 `dpi_bucket` 初始值改成所有真實 bucket 都不會等於的 sentinel（`0.0F`），讓第一次 `SetDisplay()` 一定會建 atlas。 | 對第一次呼叫特殊處理，或在建構子裡用假的 DPI scale 建 atlas。 | `editor.imgui_contract`（2026-09-25 修正）；先前被舊測試的前兩次 `SetDisplay()` 剛好跨過 bucket 邊界所掩蓋，未曾暴露。 |
| `~EditorImGuiHost()` 在 `DestroyContext` 前從未清掉 `io.BackendPlatformUserData`，觸發 ImGui `Shutdown()` 的「忘記關閉 platform backend」assertion | 在 `DestroyContext` 前（`Activate` 之後）清掉 `BackendPlatformUserData`。 | 用 build define 壓掉 assertion，而不清 backend state。 | `editor.imgui_contract`；在下面兩項修正之前測試會提早中止，從未執行到這一步。 |
| `ImGui::Shortcut(..., ImGuiInputFlags_RouteGlobal)` 在第一次註冊的那一幀永遠不會觸發（Dear ImGui 的 routing 仲裁延遲一幀：`SetShortcutRouting()` 寫入 `RoutingNext`，`RoutingCurr` 要到下一幀 `NewFrame()` 才會採用），且單一 `ProcessEvents()` 裡混合 pointer/text/key 事件的 batch，在 `ConfigInputTrickleEventQueue`（Dear ImGui 設計上每幀最多套用一種 input type 轉換）下需要好幾幀才能完全套用 | 先畫一個不含任何 key event 的暖身幀，預先註冊 shortcut routing，再模擬按鍵；測試若把合成事件 batch 當成單一確定性單位重播（而非即時逐 tick 輸入），就關掉 `ConfigInputTrickleEventQueue`。 | 把 shortcut 改成 `ImGuiInputFlags_RouteAlways` 來繞過 routing 仲裁（會掩蓋真正的多視窗 shortcut 衝突），或放著 trickling 開著、賭混合型別的 batch 剛好一幀內排空。 | `editor.imgui_contract` 的 Ctrl+S routing assertion（2026-09-25 修正）。 |

## 6. 驗證命令與證據格式

施工中執行 focused test，交付前執行完整 gate：

```bash
cmake --preset linux-development
cmake --build --preset linux-development
ctest --preset linux-development

cmake --preset linux-shipping
cmake --build --preset linux-shipping
```

若 preset 開了 graphical shell，還要明確 configure 一次 feature-off build；現有 focused test 可用：

```bash
ctest --preset linux-development -R 'editor.imgui_contract|window_presentation.contracts|build.module_graph' --output-on-failure
```

不可用 Linux 宣稱 Windows/macOS validation。每筆 manual evidence 必須包含：

```text
commit: <sha>
host/os: <exact version>
window backend / RHI backend / GPU / driver: <values>
configuration and command: <values>
scenario: <acceptance checklist id>
result: pass | fail | blocked
artifacts: <log/screenshot/video path>
notes: <validation messages or limitation>
```

必要 automated coverage 包括 feature OFF/ON configure、module graph、context lifetime、event/key table、
dock/layout ID、各 recovery outcome、draw-list conversion、texture generation、clip/offset/index-width golden、
resize/recreate、resource retirement、重複 frame 且 allocation 有界。必要 human evidence 包括 output 可讀、
真實互動、docking、focus、DPI、IME、crash recovery；screenshot 本身無法證明 input/lifetime 行為。

### 本機 Windows 基本驗收與獨立 100k 壓力層級（2026-10-22）

✅ 本機分層基本驗收已完成：309 項中 303 passed、6 skipped、零失敗，
另有重新執行的 240-frame 硬體 smoke 通過。原完整 suite 的 303／3 timeout／6 skip 與
`nexora-wo1` blocked 狀態維持不變。

目前開發機的 ED-M0 基本主機驗收不要求完成 100,000-node CPU／ImGui fixture。
這些 fixture 屬於獨立規模／壓力層級，不是最低硬體規格，也不是 native GPU benchmark。
僅憑目前 timeout 不能判定原因一定是硬體、組態或實作成本；未量測前，不宣稱新的節點數
或效能保證已驗收。

- **本機 Windows 基本驗收：**configure／build 圖形版 Development Editor，執行全部已註冊
  測試，但排除下列明確的壓力集合；`editor.imgui_contract` 與
  `editor.windows_dpi_ime_contract` 必須註冊且通過，再執行 240-frame native smoke。
  每個 skip 都要交代。本次 snapshot 共 312 項，分層後本機基本集合為 309 項。
- **獨立 100k 壓力層級：**`editor.deep_hierarchy`、`editor.hierarchy_scale_lifecycle`、
  `editor.overview_pose_snapshot`，另以 `nexora-wo1` 保留 blocked 追蹤。
  原測試完整保留於 full suite／CI，交由另行記錄且具足夠
  處理能力的主機驗證；目前這台電腦的壓力驗收仍為 blocked。不得提高期限、放寬 assertion
  或縮小 fixture，藉此宣稱通過。
- **完整 suite 與產品驗收：**本機基本集合通過不等於完整 CTest 通過。只有選取的測試與
  smoke 實際通過，才能依明確修訂的本機基本條件關閉 `nexora-nqn.4.1`，不得因此驗收
  `nexora-wo1`。保留原本 303 passed／3 timeout／6 skipped 與
  原始證據；ED-M0、0/8 milestone、實體 DPI／IME、鍵盤／Docking／Recovery 及其他平台
  驗收維持 open。新的本機基本證據另存於[主機報告](../../Tools/Build/evidence/EditorEDM0-Windows-LocalBaseline-2026-10-22.md)。

本機限定的明確選取指令為 `ctest --preset windows-development -V -E '^(editor\.(deep_hierarchy|hierarchy_scale_lifecycle|overview_pose_snapshot))$'`。
必須保存完整／選取測試清單、精確排除式、指令、exit code、來源／二進位雜湊及主機資訊。
未篩選的 `ctest --preset windows-development` 仍是 repo 完整 gate；本文件不修改
CMake／CTest／CI 行為。

### 驗收對照與 target-host 交接

自動化結果與實際操作觀察必須分列證據。Xvfb 通過不會完成 physical-display 項目。各待驗項目由
指定 target host 的操作者負責；使用上述格式記錄確切 commit、configuration、device、driver、
command、result 與 artifact。任何失敗項目維持 open，並阻擋 ED-M0 驗收。

| 工作包 | 自動化證據 | 尚待 target-host gate |
| --- | --- | --- |
| WP0 | 完整 Development OFF/ON gate、Shipping engine build、相依 revision 與 feature isolation | 明確缺口盤點，包含不支援的 host/configuration |
| WP1 | `window_presentation.contracts`、`renderer.contracts` | Native graphics validation 與 supported-backend parity；portable trace 不證明實體 GPU 行為 |
| WP2 | `editor.imgui_contract` 的 draw conversion、texture generation、completion retirement、DPI rebuild 與 512-frame soak；`editor.imgui_context_lifetime` allocation ownership；`editor.native_surface_lifetime` owner／resize 重用與 4290-upload native soak | Native output 可讀、resize/font rebuild 與 GPU resource lifetime |
| WP3 | `editor.linux_display_acceptance`；native Vulkan scene/PBR/upload test | Linux physical-display render、resize、minimize/restore、close 與 recovery |
| WP4 | `editor.imgui_contract`、`editor.pointer_dpi`、Linux display acceptance | 真實 typing/shortcut、drag docking 與 layout 還原、雙軸 wheel、按住 input 時 focus loss |
| WP5 | DPI bucket 與 pointer test | Windows 100/125/150/200% text/hit target、反覆跨螢幕、同 frame resize/DPI、minimize/restore |
| WP6 | Unicode Rename contract；Windows-only `editor.windows_dpi_ime_contract` | Windows 已安裝 IME 的 composition/update/commit/cancel 與多 DPI candidate placement |
| WP7 | Recovery success/failure/exactly-once contract 與 Linux durable-journal SIGKILL/relaunch | Physical-display keyboard-only Recover/Discard、visible focus 與可處理的 failure/retry |
| WP8 | 完整 gate log 與本盤點 | 所有 required row 通過且附 artifact；macOS 未於 target host 實跑即維持 unverified |

Linux physical-display 驗收使用可拋棄的 project，在真實 X11 desktop 執行一般
`NexoraEditor --graphical --project=<path>`。記錄 typing、Hierarchy selection、dock panel 並 restart
確認位置、水平／垂直 wheel、按住 key/button 時切換 focus，再執行 resize/minimize/restore 與 close。
使用 project 副本，在 SIGKILL 前寫入並 fsync 合法 workspace journal，relaunch 後分別僅以鍵盤操作
Recover 與 Discard。比較各選擇前後 committed workspace/journal，保留 corrupt-journal failure 證據。
不可對操作者正在工作的 project 注入演練。既有 Xvfb script 是自動化參考演練，不是實體顯示觀察。

Windows 使用 graphical Development build 與實際選用的 backend。在 100/125/150/200% 記錄可讀
text、吻合的 pointer hit target、反覆跨螢幕、resize/minimize/restore，以及沒有累積放大的 style。
在 Hierarchy Rename 以已安裝 IME 執行 start/update/commit/cancel composition、移動 caret，再於
另一 DPI/monitor 重複。確認 committed text 恰好出現一次，candidate 跟隨 caret。執行
`editor.windows_dpi_ime_contract` 作為輔助自動化；其 injected callback 不證明真實 IME composition
或跨螢幕移動。Screenshot/recording 與 checklist 一起保存 host metadata。Basic keyboard shell
證據不會完成 ED-M7 screen-reader 工作。

## 7. AI 施工與變更紀律

- 一次只做一個 WP 與一個 architectural boundary。編輯前在 change note 寫明 invariant、files、expected
  test、rollback point。
- 新增 abstraction 前先搜尋既有 public abstraction；不可從 roadmap 猜 API，必須查 header/test。
  不可修改 generated build output 或 fetched dependency source。
- Patch 要可 review：RHI contract、backend implementation、Editor integration、evidence update 應各自使用
  conventional commit，除非 atomic compilation 確實要求合併。
- 只用 repo `.clang-format` 格式化碰過的 C++。English/Traditional Chinese roadmap 在同一 commit 同步。
- Ownership、lifetime、threading、error、deferred-work behavior 改變時，同 patch 更新 owning README；
  dependency 改變時更新 `Config/Modules/modules.json` 與 test。
- Gate 失敗不算完成。記錄確切 failure、保留最後 buildable commit；應 revert 目前 WP，不可加 private
  bypass。
- 不可只看 source 就勾 status。「Implemented」需要 automated result；「accepted」還需要上文指定的
  target-host evidence。

## 8. 明確 non-goal 與後續 handoff

ED-M0 不交付 Content Browser/thumbnail、Scene View、gizmo、Game View/PIE、inspector widget、specialized
tool、build/profile UI、detached OS-level ImGui viewport、user-authored theme 或 screen-reader accessibility
tree。WP2 texture registry 只是未來 panel 可使用的 backend contract，不代表可以提早施工。

✅ 具體的 [ED-M0 至 ED-M7 交接](Editor_Accessibility_Handoff.md) 已盤點既有 panel／command ID、
缺少的 role／action／value、focus／failure／live-region 需求與 platform bridge 候選方案。
此項只完成文件交接；未實作 semantic tree 或 reader support，實體鍵盤／無障礙驗收維持 open。

ED-M7 handoff 必須列出 stable semantic ID、label、role/action/value gap、focus order、keyboard-only failure、
live-region 需求與候選 platform bridge。該文件可建議 secondary accessibility library，但採用 dependency
需要獨立決策與核准。在此之前，只能誠實宣稱「basic keyboard-operable ED-M0 shell；screen-reader
support 尚未實作」。
