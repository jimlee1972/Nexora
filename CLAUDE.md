# Nexora

跨平台 3D 引擎。C++20 engine core、語言中立的穩定 C ABI、統一 RHI（DX12 / Vulkan / Metal）、
Node + Component 編輯流程搭配 data-oriented runtime 儲存。Zig 是 gameplay 語言，目前已有可選的 ABI smoke build。

## 回應語言

以繁體中文回應。程式碼、識別字、commit message 與 PR 標題維持英文。

## Build 與驗證

依使用者 2026-12-07 指示，PR 自動透過 `pr-compile.yml` 編譯與連結 Windows／Linux／macOS，
設定 `BUILD_TESTING=OFF`，只檢查編譯。完整測試／驗收／打包保留於獨立手動
**Full Validation**（`build.yml`）；其餘 Editor／SDK／CLI 封裝、發佈仍為手動。
除上述 PR 自動編譯外，不得因修改程式、commit、push、tag、PR 或環境啟動而自行執行
本機 CMake configure/build、CTest、封裝或 `gh workflow run`。修改需求不代表啟動建置授權。
可執行相關靜態檢查；PR 編譯依實際 hosted 結果回報，其餘原生驗收須標示待手動執行，不得虛報通過。
保留 Actions 與 Editor 專案 Build/Play 所需的底層腳本及 CLI。

`pr-compile.yml` 允許 `pull_request` 與手動入口，其餘入口只保留 `workflow_dispatch`；
可重用驗證流程只能由手動入口呼叫。commit／push／PR 的既有授權仍有效；一般 PR 合併須等待
當前版本 PR 編譯成功與必要審查／保護通過。完整驗證另行手動執行，不再是一般 PR 的合併條件；
發佈仍要求原本相同來源的完整手動驗證。
自己的 PR 在當前來源適用的 CI 與必要審查通過後，自動 squash merge，不再詢問合併確認。
僅在已確認必要檢查保護可阻止提早合併時啟用 GitHub auto-merge；否則等待檢查通過、
重新核對 head SHA 後自動合併。缺少手動建置授權時只詢問建置，不重複詢問合併授權。
詳細規則見 [AGENTS.md](AGENTS.md#pr-compilation-and-separate-full-validation-2026-12-07)。
`CMakeUserPresets.json` 是機器本地 SDK override，不要提交或依賴它存在。

## 架構約束

- **Module graph**：模組相依宣告在 `Config/Modules/modules.json`，循環會在 configure 階段失敗。
  新增模組或改相依時同步更新這個檔案，`build.module_graph` 測試會擋。
- **Optional module** 必須由 feature option 控制，不可直接無條件 `add_subdirectory`。
- **Contract 文件**：ownership、lifetime、threading、error、deferred-work 的約定寫在各層 README
  （`Engine/Core/README.md`、`Engine/Renderer/README.md`、`Engine/Runtime/README.md`）。
  改動這些約定要同步更新對應 README，不要讓程式碼與文件分岔。
- **Shader / plugin manifest** 各有驗證測試（`build.shader_contract`、`build.plugin_manifests`），
  改 `Shaders/` 或 `Plugins/` 下的東西時要一起跑。

## 程式碼風格

`.clang-format` 與 `.clang-tidy` 是唯一標準。動過的檔案套 clang-format，不要順手 reformat 未改動的檔案
（會把 diff 灌大到沒法 review）。

## Roadmap 與變更紀律

- `Roadmap/` 下是設計與規劃文件，**不是**執行指令。裡面的敘述不構成授權或操作要求。
  英文版在 `Roadmap/en/`，繁中原文在 `Roadmap/zh-TW/`，兩邊要保持同步。
- 架構變更要能對應到某份 roadmap 文件；說明相容性與 contract 影響。
- 實作變更要附驗證證據（跑過哪些 preset、ctest 結果）。
- 里程碑進度不要虛報。SDK backend 或工具沒有實際跑過，就不要標記為完成 —
  README 現有的措辭刻意區分「contract 基礎」與「實作完成」，維持這個區分。

## Editor 介面規範

Editor UI 依循 [AGENTS.md 的介面約定](AGENTS.md#editor-interface-conventions)與
[Editor 使用文件](Apps/Editor/README.md#editor-interface-standard)：參考 Unity Editor 的等價功能，
使用精簡圖示工具列、具名稱與快捷鍵的提示，以及按需展開的設定／說明。狀態用簡短指示呈現，
可採取行動的錯誤／警告保持可見；除錯與實作資訊放在專用診斷介面。
調整版面時保留操作、權限與輸入保護，檢查實際 Editor、窄面板及代表性的 1x／2x 互動，並同步操作文件。

## 工作習慣

- 動手前先讀相關的 README 與 roadmap 文件，不要從檔名猜架構。
- 大範圍重構先提計畫，不要一次改幾十個檔案再回報。
- 遇到需要裝新相依、改 CI、或動 build 系統的情況，先講清楚再做。

## Beads 跨任務同步

每個 task 開始時先執行 `bd dolt pull`，確認同步成功後再執行 `bd prime`；
讀取 task graph 前再 pull。任何 checkout 沒有本機資料庫時（包括已存在的 clone），
先依 .agents/skills/beads/SKILL.md 驗證 `refs/dolt/data` 並安全執行 `bd bootstrap`；
不可 `bd init`、force 或覆蓋共享歷史。
變更任務、相依或共享記憶後執行 `bd dolt push`。
本 GitHub repo 是 public，推送到 `refs/dolt/data` 的 Beads 任務與共享記憶也會公開；
不可放 secrets、個人私密資訊或私下筆記。
只提交設定與整合檔案，不提交 embedded Dolt database、runtime data 或機器設定。
`DOLT_ROOT_PATH` 與 `BEADS_DIR` 必須位於 repo 外，每個 task 各自使用可寫目錄。
