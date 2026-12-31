# Nexora Window 與 Native Presentation Roadmap

Player 透過 CLI 與 MCP 提供可選的 D3D12、Vulkan 整幀管線統計與 Metal 單一渲染通道計數器。三個後端均支援裁剪前後的圖元計數，Metal 另提供通過測試的片段數。Player 在每次裝置重建後重新累積，最多保留 600 筆已觀測提交的計數器。D3D12 與 Metal 分別保留各影格槽的完成結果，結束時即使讀回順序不同，仍能依提交編號合併。CLI 與 MCP 依指標統計實測筆數，並區分裝置區間與單筆提交的量測。外部量測比對支援連續分段的槽位週期與 DRAM 讀寫位元組增量，涵蓋筆數與原生量測分開統計。Metal 可量測單一渲染通道各階段的週期，佇列時間窗區分各自執行與重疊的時間。Vulkan 可在相容驅動上單次量測著色器佔用率與記憶體頻寬。D3D12 可選用 AMD GPUPerfAPI 量測波前佔用率與本機顯示記憶體流量，僅在計數器排除快取流量時換算頻寬。D3D12 可另行取樣 Intel IGCL 記憶體讀寫速率或 NVIDIA NVML GPM 的 SM 佔用率及 DRAM 頻寬使用率，與單筆繪圖提交分開呈現。另可透過 NVIDIA Nsight Perf SDK 量測單筆 D3D12 繪圖提交的佔用率與 DRAM 頻寬，延遲解碼時保留原提交編號。CLI 與 MCP 可依顯示表面與提交標記比對外部提供的 Intel D3D12 與 Metal 繪圖量測。Player 可透過 CLI 或 MCP 擷取最後一幀，供 PIX 分析 D3D12 或 Xcode 分析 Metal。PIX 擷取使用獨立提交標記比對外部量測。選用的建置期介面已接上繪圖命令起訖，並驗證提交編號、槽位週期與 DRAM 讀寫增量。Intel D3D12（`nexora-ali.1`）與 Metal（`nexora-ali.2`）的原生逐筆著色器佔用率及 DRAM 頻寬讀取器均受外部 SDK 阻塞。各後端的[解除阻塞條件](../../Engine/Presentation/README.md#optional-completed-gpu-timing)分開追蹤，原生驗收仍待執行。

取樣貼圖自動整理涵蓋最大 16 MiB 的配置，並依大小間隔多幀安排大型搬移。原生像素與耗時驗收待辦。

Vulkan [佇列計時](../../Engine/Presentation/README.md#queue-and-compute-intervals) 支援繪圖、運算與複製佇列使用不同位寬的計數器，兩組比較各自處理回繞。跨幀複製重疊量測會保留批次空檔並扣除 Metal 可辨識的相依等待。兩組比較也會回報整段 GPU 時間內各佇列的涵蓋率及並行占比。各裝置會分別統計每條佇列已完成及可計時的幀數，較晚回收的舊幀也會列入。測試案例涵蓋回繞、延遲完成、重複回收與時鐘中斷，原生執行待驗收。

共用 GPU 預算在只能取得容量時，最多沿用兩秒內的實測值。Metal 可依 Registry ID 分組。Player 品質調整與報告會辨識額度歸零。取樣貼圖仍可使用已預留的空隙，暫停配置新頁面。多裝置原生驗收待辦。

手動[串流記憶體壓力測試](../../Engine/Presentation/README.md#streaming-memory-soak)涵蓋雙視窗、貼圖整理、圖塊更新、提交後重建裝置、畫素讀回與存活配置量測。僅完成靜態檢查，原生執行待辦。

Player 最多動態管理三層稀疏 Mip，預取相鄰圖塊時不擴大 Heap。D3D12 與 Vulkan 依繪製可見性調整稀疏頁面優先序，一般播放每幀可用 GPU 位元圖記錄一筆繪製的多層 Mip 圖塊取樣範圍。啟用 GPU 效能分析時，會嘗試涵蓋 UI 與線性世界繪製的每個稀疏貼圖來源並回報不完整幀數。不支援時保留單圖塊檢查。檢查在基底、自發光與遮罩貼圖間輪替，遮罩只要求第零層。Metal 依已完成的 GPU 圖塊回饋選擇驅逐對象，擴容時在 GPU 內複製保留區域。原生驗收待辦。

可啟用 [Sprite 圖集稀疏駐留](../../Engine/Presentation/README.md#sparse-sprite-atlases)，在 D3D12、Vulkan、Metal 更新多個取樣區域並保留過濾邊界。像素案例涵蓋尚未結束的讀取、重用、擴充、獨立複製佇列統計、移動遮罩與自發光共用圖集及改用完整貼圖。Vulkan 選擇佇列前會檢查 BC 區塊與邊界限制。規劃測試涵蓋縮減初始配置與擴充受拒後重選可重用圖塊。僅完成靜態檢查，原生驗收待辦。

✅ 已交付原生裝置來源記錄：Vulkan／DX12 報告保留實際選中的裝置名稱、vendor／device ID 與觀測到的原始驅動版本；Metal 保留所選裝置名稱，ID／驅動明確維持不可用。十進位字串避免 DXGI 64-bit 精度遺失。品質 benchmark 在 JSON／Markdown 保留識別並拒絕不同的觀測裝置／驅動；舊報告明確維持未識別。7 個證據政策測試於一般與最佳化 Python 通過。Build 1778（來源 `46eac3a50f83`）18 個工作全過，Linux 145/145、Windows 128/128、macOS 127/127，並通過原生 Shipping gate 與三品質量測，保留實際 llvmpipe／驅動觀測。品質 benchmark 的 GPU timestamp 與螢幕更新率仍不可用；VIS 維持 5/7，實體 GPU 預算與最終美術驗收保持開放。 [驗證證據](../../Apps/Showcase/evidence/VIS-M6-Native-Device-Provenance-CI-2026-10-07/acceptance.md).

> 版本：v1.0｜狀態：規劃基線｜更新：2026-10-02

> **進度：實作完成**（WP-M0 至 WP-M4 已實作；WP-M1/WP-M2 的 Windows/DX12 驗收已記錄，Linux Showcase Vulkan composition 已通過未跳過的 Xvfb/lavapipe 驗收；physical-display、Windows/Vulkan 與 macOS/Metal 仍須各 target-host runner。）

## 1. 目的與 ownership

本 Roadmap 負責 Zig Showcase、圖形化 Editor 與未來 game executable 共用、目前缺少的
OS window 與 window-system presentation 邊界。RHI 繼續擁有 GPU resource/queue；platform window
module 擁有 native handle/event；presentation adapter 擁有 swapchain，並將 window 變化轉成
backend-neutral surface event。Zig gameplay 不得取得 native window、device、queue 或 swapchain pointer。

## 2. 現有基線

- ✅ Optional native GPU timing 現由 Vulkan／DX12 timestamp query 與已完成 Metal
  command buffer 發布 copied completed submission ID／optional milliseconds。Editor 明確啟用，
  其他 surface 維持不配置 query 的預設。Linux 真實 query／failure／fence／resize／drain 與
  default opt-out contract 通過；實體校準與 Showcase benchmark ingestion 仍為獨立工作。
  [Editor 證據](../../Tools/Build/evidence/EditorEDM6-NativeGpuTiming-Linux-2026-10-09.md)。

- ✅ Native UI 替換 descriptor 在 DX12 現依 fence 回收；Vulkan bounded UI pool 支援
  64 個可替換 Editor image 與 in-flight generation。Editor native lifetime gate 執行
  超過 4096 次 upload；target-host visual 驗收仍獨立追蹤。

- ✅ X11 修飾鍵事件現回報 transition 後的 flags、保留仍按下的左右配對鍵，並在失焦／銷毀時
  清除追蹤狀態。原生 Xvfb gate 驗證四組修飾鍵。

- ✅ Validation 與 native RHI device 可執行 deterministic offscreen workload。
- ✅ Renderer scene extraction 與 offscreen `Present` state validation 已有測試。
- ✅ `NexoraShowcase` 保留 headless lifecycle，並可擁有可重用的 native render surface。
- 已實作：Win32 window/input translation 與 DX12 presentation 已有 WP-M1/WP-M2 Windows 驗收證據；Showcase 整合仍是獨立的 target-host gate。

✅ `RenderSurface::UiResourceDomain()` 現提供 opaque process-local cache identity，
resize／move 保留，teardown 後失效。Editor native 更換／DPI 測試拒絕過期 upload acknowledgement，
不保留 owner，也不暴露 native image handle。

## 3. 必要 contract

- Backend-neutral `WindowDescriptor`、`WindowHandle`、`WindowEvent` 與 `SurfaceDescriptor`。
- 明確 ownership：application 擁有 window；presentation surface 不得比 window 長壽；銷毀
  swapchain/window 前必須先 drain GPU work。
- Event pump、resize、fullscreen transition 與 render submission 的 threading 規則。
- Unsupported backend、surface loss、out-of-date swapchain、minimized/zero extent、device loss
  與 display/DPI change 的可恢復錯誤。
- 由具 timestamp 的 window event 產生 input snapshot，不暴露 platform message struct。
- Native type 只存在 private platform/backend translation unit。

## 4. Milestones

### ✅ WP-M0 — Contract 與 module boundary

- 定義公開 window/surface descriptor、event、error、ownership 與 threading contract。
- 加入 feature option 與 module graph 宣告，不得讓 headless build 依賴 window SDK。
- 加入 fake-window/fake-surface lifecycle、resize coalescing、zero extent 與 teardown tests。

交付證據：`Nexora::Window` 與 `Nexora::Presentation` 的公開 type 全為 backend-neutral；module
README 記錄 ownership、lifetime、threading、resize 與 recovery 規則。兩個 module 均受
`NEXORA_ENABLE_WINDOW_PRESENTATION` 控制，dependency 已加入受驗證的 module graph，且
`window_presentation.contracts` 覆蓋 fake lifecycle gate。本 milestone 不宣稱已有 native window
或 swapchain backend。

### ✅ WP-M1 — Win32 window 與 input

- 建立/關閉/顯示/resize Win32 window，支援 DPI-aware client size 與 deterministic event pump。
- 將 keyboard、text/IME、pointer、wheel、focus 與 close event 轉成 backend-neutral snapshot。
- 覆蓋重複 create/destroy、resize storm、minimize/restore 與 event queued 時 shutdown。

### ✅ WP-M2 — DX12 swapchain presentation

- 建立、acquire、render to、resize 與 present DXGI swapchain，不洩漏 DXGI/D3D12 type。
- 定義 backbuffer/fence ownership、frames in flight、vsync/tearing policy、color format 與 present diagnostics。
- 處理 occlusion、zero extent、surface loss、device removal 與 resize failure，不損壞 active generation。

Windows 驗收證據由 `window_presentation.contracts` 產生：測試會建立真實 Win32 視窗、acquire、clear 並 present 四個 DX12 frame、調整 swapchain 大小，且斷言診斷計數器。2026-09-28，本機 x64 `windows-dx12-development` preset 以關閉 Vulkan 的 native D3D12 path 建置並通過此 contract，已記錄 WP-M1/WP-M2 的 target-host evidence。Linux 契約結果或 screenshot 均不足以單獨作為證據。

### ✅ WP-M3 — Showcase 與 Editor 整合

- 讓 `NexoraShowcase --mode=interactive --backend=dx12` 擁有可見輸出與 input。
- 提供 Scene/Game view 可重用的 render surface，不讓 Runtime 依賴 Editor。
- 保留 deterministic Linux headless path，fallback 必須顯示原因而不得靜默發生。

交付證據：`NexoraShowcase --mode=interactive --backend=dx12` 會建立由 Presentation 擁有、可重用的
`RenderSurface`，pump input 並持續 present 至關閉；自動化可使用有 frame 上限的執行方式。Editor
Scene/Game view 可使用相同 public owner，不必讓 Runtime 新增 Editor dependency。Auto fallback 會輸出
並記錄原因，明確指定 DX12 時失敗不會 fallback，non-Windows contract test 則保留 deterministic
headless gate。Showcase command 的實際 Windows/DX12 執行仍屬 target-host 驗收證據，不宣稱已在 Linux cloud 驗證。

### ✅ WP-M4 — 其他平台與 hardening

- 在支援的 Linux/Windows host 加入 Vulkan window-system surface，並在 macOS 加入 Metal presentation。
- 驗證 multi-window/multi-surface lifetime、HDR/color-space negotiation、fullscreen、hot-plug
  與長時間 resize/device-loss stress。
- 分開記錄 target-host evidence；cross-compilation 不等於 runtime validation。

交付證據：Linux 使用 X11 window implementation 與 Vulkan WSI swapchain；Windows 可在 DX12 之外選擇 Vulkan；macOS 使用 Cocoa window 與 `CAMetalLayer`。Backend negotiation 會記錄選定的 present mode 與 color space；portable contract gate 覆蓋 fullscreen、multi-surface lifetime、2,048-cycle resize stress、zero extent、out-of-date、surface-loss 與 device-loss path。這些 source 與跨平台 contract 完成 implementation scope；WP-M1/WP-M2 Windows/DX12 runtime 驗收已記錄，✅ Linux Showcase Vulkan composition 在 2026-10-02 通過未跳過的 Xvfb/lavapipe 驗收（Development 67/67）；physical-display 與其他平台 runtime 驗收仍為獨立 target-host gate。參見[驗收紀錄](../../Apps/Showcase/evidence/V1-Phase-A-Linux-Vulkan-2026-10-02/acceptance.md)。

## 5. 驗證與 Definition of Done

- Unit/contract tests 覆蓋 ownership、event ordering、resize、zero extent 與 failure injection。
- Windows/DX12 runner 證明真正 acquire/render/present 並擷取 diagnostics；screenshot 只是
  補充視覺證據，不是 correctness oracle。
- Linux headless configure/build/test 不依賴 desktop display。
- Windowed shutdown 後不可留下 GPU resource、queued callback 或 native handle。
- Showcase 與 Editor 只使用 public window/presentation contract。

✅ Linux/Vulkan scene boundary 也通過 Xvfb/lavapipe 的 native indexed/depth/light/transform pixel 驗收與 600-frame normalized camera-input integration（Development 70/70）。參見 [Phase B 驗收紀錄](../../Apps/Showcase/evidence/V1-Phase-B-Linux-Vulkan-2026-10-02/acceptance.md)。Physical-display 與其他平台 gate 仍為獨立驗收。

## V1 Visual Showcase 後續整合（2026-10-03）

✅ Linux/Vulkan application 已在 Xvfb/lavapipe 呈現八個 live Runtime room、可讀原生 GPU UI、held keyboard／pointer control 與 210 秒導覽。Full package tooling 包含 content、可重現 ZIP／SHA-256 與 Linux shared-library isolated resolution。此為 V1 Visual Showcase 整合證據，不取代本 roadmap 既有平台 gate，也不代表新版 Windows clean-machine 圖形驗收。

✅ Vulkan/DX12 已實作原生 SceneDrawData hardware instance 與有界 fence-owned upload；Linux Vulkan 像素驗收確認獨立 translation/scale/tint，DX12 目標主機執行仍待驗收。

✅ 原生 Vulkan／DX12 SceneDrawData 現可指定範圍內的實體像素 viewport，供 docked Scene View 使用。Portable 邊界檢查與 Linux Vulkan 像素讀回驗證裁切；Editor 整合及 DX12 目標主機的 viewport 證據仍待完成。

✅ Vulkan/DX12 的 Scene UV/RGBA8 材質已提供有界且不可變的 scene-only texture ID、white fallback 與 fence-protected upload lifetime。Linux 像素驗收確認 sampler selection、快取重用與 resize 重傳；DX12 目標主機材質執行仍待驗收。

✅ 原生 owner 的 Offscreen → Main → UI → Present 已使用 Vulkan/DX12 fence 持有的 scene color 與 GPU copy，並拒絕重複 acquire 及未完成 copy 的錯誤順序。Linux Vulkan 像素、互動及同步驗證 gate 共 75/75 通過。套件內 Windows `accept-v1.ps1` 記錄隔離副本截圖、checksum 與原生計數器；新版實體顯示／乾淨主機驗收由使用者本地執行。

✅ 新版 Windows Full Shipping／DX12 隔離副本圖形驗收已在 [CI 37053279518](https://github.com/jimlee1972/Nexora/actions/runs/37053279518) 通過：14 筆 checksum、12 張可見截圖、asset／plugin 拒絕案例、339 次原生 graph／copy／present 及退出碼 0。[版本化 Windows CI 證據](../../Apps/Showcase/evidence/Windows-V1-Native-Graph-CI-2026-10-03/acceptance.md)。此 hosted VM 不代表實體顯示或獨立乾淨主機驗收；兩項仍由使用者本地完成。

✅ Windows DX12 本地 Development/Full 與 Shipping/Full 原生執行已記錄於
[Windows-V1-DX12-Local-2026-10-03](../../Apps/Showcase/evidence/Windows-V1-DX12-Local-2026-10-03/acceptance.md)。
GTX 960 開發主機驗收涵蓋八個房間、primitive/texture/instance rendering、
原生 offscreen graph/UI/present、輸入／編輯／reload／animation 截圖、Lab asset/plugin 拒絕
以及完整 210 秒 guided tour。明確的 Development preset 與 stock PowerShell 5 預設路徑修正
讓本地文件流程可重現。乾淨主機與實體顯示操作聲明仍待驗收；V1 最終驗收尚未完成。
✅ Windows 本地驗收腳本現要求當次匯出、已修改場景的成功 snapshot round trip、
導覽重播歸零與 M5／M6 指定拒絕案例的實際輸入／輸出。Source／package hash 採固定 LF 位元組。
基底 e4a140139189 通過 Linux Development 77/77 與 Shipping package CI；
實體顯示與乾淨主機最終 gate 仍待驗收。

✅ SceneDrawData 現支援在單次 Vulkan／DX12 depth pass 中繪製有界 index／instance mesh 批次。
空批次維持既有繪製行為。Portable 溢位／範圍檢查與不同幾何的 Vulkan 像素驗證涵蓋 offset 及
錯誤後仍可成功提交；DX12 執行仍屬目標主機 gate。

2026-10-04 補齊 Metal Showcase scene／instance／材質／depth／copy 與 Cocoa 控制／Retina 原始碼，✅ macOS hosted Shipping/Full 隔離封裝已以 Metal scene／copy／UI／present 與 resize 執行八房間（96 幀；[紀錄](../../Apps/Showcase/evidence/V1-Metal-Hosted-CI-2026-10-04/acceptance.md)）；✅ 原生像素／輸入／depth／lifecycle CTest 已通過 macOS Development（73/73）與 mimalloc（63/63）；實體 Mac 畫面仍待驗收。Linux 發佈套件回歸已通過 80/80，原生 gate 無 skip。見[發佈證據](../../Apps/Showcase/evidence/V1-Distribution-Linux-2026-10-04/acceptance.md)。

✅ Optional row-major affine SceneInstance matrix 與共用 private model／inverse-transpose packing
已實作於 Vulkan／DX12／Metal（[ADR-0003](ADR-0003-Presentation-Affine-Instances.md)）。Portable test
驗證精確 point、normal、override 語意、determinant 相消的精確判定與無效輸入；Vulkan pixel
比較鏡像／剪切 instance 與獨立
烘焙的 geometry／normal。Legacy TRS、empty identity、batch budget 與 fence ownership 維持相容；
Editor Scene／Game 現透過 CPU gate 使用精確 matrix；physical-display／GPU 驗收仍為獨立項目。

✅ Vulkan Scene／Game upload 現會重用 fence-protected frame slot 的有界容量。穩定、縮小
或沒有 Scene 的 frame 保留配置；放大時先完成新配置才釋放舊配置，resize／teardown 會等待
GPU 完成。Native call tracing 與像素測試驗證 100 個穩定 frame、最大 descriptor 預算、
放大失敗及無洩漏生命週期。Legacy draw 仍複製最新 geometry；可選的 Vulkan mesh residency
擴充如下。跨 backend persistent per-asset GPU cache 及完整圖形化驗收仍待完成。

✅ Vulkan 現可選擇保留 exact immutable mesh geometry，不受 combined frame layout 影響。
Editor Scene／Game 透過 capability 啟用；有上限的 key／native allocation、current-draw lease
及 completion-safe LRU eviction 保留失敗回退、resize 重用與 teardown。真正 native tracing／
pixels 及 portable contract 涵蓋 canonical identity、geometry 變更、最新參數、allocation／
mapping／completion 失敗與 memory 上限。DX12／Metal residency 仍待完成。
[ADR-0008](ADR-0008-Editor-Mesh-Geometry-Residency.md) ·
[證據](../../Tools/Build/evidence/EditorEDM2-VulkanMeshResidency-2026-10-13.md)。

✅ DX12／Metal 現支援 immutable mesh residency，共用 Vulkan 的 canonical key 及有界
重複／失敗 admission。Native requirement／size 計量、completed retirement、current-draw
lease 與 legacy-prefix invalidation 保留最新 frame data 及 resize 重用。DX12 native PBR
與 Metal Scene／UI／shadow／reflection guard 會要求 residency 並切換模式；portable
admission tests 及 Vulkan tracing 保留 allocation／completion 失敗證據。實際 hardware OOM、
更完整的 policy 及完整 target-host 驗收仍待完成。
[證據](../../Tools/Build/evidence/EditorEDM2-NativeMeshResidency-2026-10-13.md)。

✅ 全部 native adapter 現以固定 metadata 解析 4,096 個 mesh binding，每次最多對 64 個
distinct range 進行 admission。大量重複 batch 保留 exact geometry 重用；額外 range 個別
回退，保留先前成功／失敗 memo 結果。Portable full-limit 上限與真正 native pixels 驗證此
擴充，不增加 GPU entry／memory 上限。
[證據](../../Tools/Build/evidence/EditorEDM2-FullBatchResidency-2026-10-13.md)。

## Vulkan FIFO 影像就緒與呈現同步（2026-10-18）

✅ 共用 Vulkan 呈現以一個可重用 fence 等待 FIFO 影像就緒，再開始 CPU frame work；
Immediate 保留非同步行為。呈現 semaphore 由各影像持有；受 fence 保護的 upload／timestamp
遵循 descriptor 的有界 frame slot。預設雙影像 VSync 與公開 C++／C／Zig layout 不變。
Native regression 涵蓋首次 SUBOPTIMAL 尺寸恢復與部分配置清理。本機 MSVC Development
完整建置／Shipping、native 生命週期／失敗測試及原負載 Vulkan 兩輪各六組實體 2D 篩檢均通過。
[證據](../../Engine/TwoD/evidence/Windows-M6-VulkanPacing-2026-10-18/acceptance.md) 區分逐幀診斷、正式篩檢及最終 CI。此結果不驗收其他 Showcase 視覺預算、
輸入到顯示延遲、任意 GPU-heavy 吞吐、產品最低 PC／長時間或乾淨主機 gate。
該次混合篩檢記錄為 23/24；保留當時 DX12 sparse 一次 72.36 ms 最大值，超過 66.67 ms 上限。

## DX12 VSync 佇列 admission（2026-10-18）

✅ 共用 DX12 VSync 持有一個 DXGI waitable handle，於呈現佇列有容量後開始每個 CPU 幀。
上限遵循既有二／三個 slot，保留 CPU／GPU 平行處理；獨立 GPU fence 繼續保護 allocator、
upload、timestamp 與 retirement 的重用。Immediate 保留非同步取得。縮放保留建立旗標／handle，
零尺寸在等待前暫停，等待失敗於 slot reset 前拒絕，釋放僅關閉 handle 一次。原生二／三 slot、
首幀、錯誤執行緒、等待失敗、縮放／恢復與未提交幀 regression 通過；舊 adapter 因缺少 admission
被同一回歸拒絕。此 DX12 變更不改公開 header／C／Zig ABI 或預設影像數。

實體原負載 2D 篩檢現為 24/24，並保留可選緩衝逐幀證據；本機相關回歸 33/33 與完整
Development／Shipping 建置通過。[證據](../../Engine/TwoD/evidence/Windows-M6-DX12Pacing-2026-10-18/acceptance.md) 保留不採用的單一排隊幀退步試驗及
歷史 72.3556 ms DX12 失敗，該次事件唯一原因仍未追出。最終 head 的託管 gate 見
[PR #644](https://github.com/jimlee1972/Nexora/pull/644)。此結果不驗收 Showcase 視覺預算、
任意 GPU-heavy 吞吐、輸入到顯示延遲、完整 M6 或最低 PC／長時間 gate。

## 整合 2D 長測後續（2026-10-18）

後續固定同機流程保留全部原 10k 負載，新增 UI／VFX 與每原生後端 30 分鐘測量。本機相關
契約 34/34、原生功能／樣本檢查全部通過，但實機效能仍為 **NOT ACCEPTED**：原篩檢
23/24、整合 3/4、長測 1/2。DX12 長測 cycle p99／最大值為 28.4662／62.8658 ms；
Vulkan 為 27.7955／**134.9232 ms**。

Vulkan 第 24,415 幀 EndFrame 花費 113.6250 ms；對應 GPU 提交 24,416 的區間為
0.448736 ms，該幀沒有重載／資源取樣。此邊界包含命令結束、queue submit／present 與
指標讀取，尚未證明個別 API 或 OS／Driver 原因。本次不改原生 API、buffer 數、VSync
政策或引擎 ABI。[原始證據與保留失敗](../../Engine/TwoD/evidence/Windows-M6-IntegratedSoak-2026-10-18/acceptance.md)；
`nexora-j4q.2.6` 追蹤原生 API／執行緒週期／排程關聯。先前 24/24 為歷史證據，
不代表後續或更長運行必然通過；完整 M6 維持未驗收。

## M6 目前開發機驗收負載（2026-10-19）

依使用者要求，目前開發機 M6 必要整合負載改為 5,000 個一般物件；1,000 用於功能短測，
10,000 保留為額外壓力測試。UI／VFX／查詢／更新／重載功能，以及既有 30 FPS／尖峰／資源
門檻維持不變。詳見[目前 M6 計畫](2D_Roadmap.md#m6-目前開發機負載修訂2026-10-19)。
Benchmark／runner 現提供明確的 `--objects 5000`，並保留預設 10,000 壓測與 1,000 功能短測；
原始六案例保留全部正確性／效能結果，僅所選負載以內案例參與必要效能判定。
新的 5,000 物件整合驗收為 NOT RUN，M6 維持開放。歷史 10k 失敗與原生提交／呈現追查均保留，
降低目標不表示尖峰已修復；只有修訂後全部必要檢查取得通過證據，才關閉 M6。

## SP-01 獨立 Player 顯示整合（2026-10-23）

✅ 可攜實作與回歸檢查：252 項通過、16 項原生前提不足而跳過、0 失敗；Monolithic Shipping consumer 通過。

獨立 2D Player 已加入可選專案視窗設定、尾端擴充且獨立協商的 C／Zig 顯示 table、
每幀一致的像素／logical／DPI 快照、原生視窗模式請求、遊戲指定畫框比例、安全畫框
投影／裁切，以及正確 DPI 的 UI／輸入。舊 services consumer 與專案描述檔保留原有
前綴／預設值。世界鏡頭跨度、HUD 排版與 UI 縮放仍由遊戲決定；本次未接入 Editor Play。

參見[顯示契約](../../Engine/TwoD/GameplayDisplay.md)、
[Linux 證據](../../Tools/Build/evidence/SP01-GameplayDisplay-Linux-2026-10-23.md)與
[Windows 操作程序](../../Tools/TwoD/WindowsDisplayAcceptance.md)。
Windows 實機 DPI／點擊／模式驗收維持 NOT RUN／NOT ACCEPTED；2D M6／M7 與既有里程碑
完成數不變，可攜實作檢查不等同於通過上述驗收。

✅ X11 原生關閉回歸：Xvfb 驗證事件處理前已銷毀視窗的查詢與清理；修正前 DSO 在同一探針失敗。

## SP-06 遊戲生命週期、關閉確認與震動（2026-10-23）

✅ 可選 Lifecycle V1 保留所有既有 services 前綴（含 SP-05 的 88 bytes），並檢查 C／Zig
欄位順序與每個 callback 的 API metadata。焦點／最小化／電源／斷線序號保留同批中斷，
固定更新前即可讀取；明確啟用 guard 後，Zig 可取消關閉 token，或實際保存成功後接受。
未啟用的舊模組維持原關閉行為。
✅ Windows 轉譯休眠／恢復及不被 resize 合併掉的最小化／恢復事件。XInput 有時限震動
回報能力與原生錯誤，在 owner tick 到期及失焦／最小化／休眠／關閉／Stop 時要求歸零。
DirectInput／DS4／Linux 震動仍明確不支援。
✅ 實際 Zig V3 診斷保留待選標記，在固定模擬前暫停，處理原子保存失敗重試及重新開啟暫停，
明確確認後三秒準備。可攜測試涵蓋原生輸出失敗重試、token／前綴／執行緒與實際 Storage
舊檔保留；獨立匯出 Player 驗證協商、UI 與資源所有權。

見[生命週期契約](../../Engine/Runtime/GameplayLifecycle.md)及
[雲端證據](../../Tools/Build/evidence/SP06-Lifecycle-Cloud-2026-10-23.md)。
正式遊戲卡片／交易接入及 Windows 實機焦點、最小化、拔插、休眠、震動仍待驗收
（`nexora-4j7.1`）；訊息注入不等於真實休眠或馬達感受。
本輪不代表 SP-06 正式產品驗收、M6／M7 或其餘 SP 缺口已完成。

前景恢復後的新移動輸入會保留；UI 確認仍等待中立狀態重新啟用。
