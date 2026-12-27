# Nexora

跨平台 3D 引擎。C++20 engine core、語言中立的穩定 C ABI、統一 RHI（DX12 / Vulkan / Metal）、
Node + Component 編輯流程搭配 data-oriented runtime 儲存。Zig 是 gameplay 語言，目前已有可選的 ABI smoke build。

## 回應語言

以繁體中文回應。程式碼、識別字、commit message 維持英文。

## 提交與推送

從最新的 `origin/main` 開始，檢查差異並通過相關靜態檢查後，直接提交並推送至 `main`。
若使用者指定其他分支，則推送至該分支。無需建立、等待或自動合併 PR。
若遠端有新提交，先同步、整合並重做受影響的檢查。禁止強制推送或略過分支保護。
推送後核對遠端分支，回報提交 SHA、檢查結果與待驗證項目。

## Build 與驗證

建置、編譯測試、完整驗收（`build.yml`）、封裝與發佈均須由使用者明確要求後手動啟動。
不得因修改程式、commit、push、tag 或環境啟動而自行執行
本機 CMake configure/build、CTest、封裝或 `gh workflow run`。修改需求不代表啟動建置授權。
可執行相關靜態檢查。其餘原生驗收須標示待手動執行，不得虛報通過。
保留 Actions 與 Editor 專案 Build/Play 所需的底層腳本及 CLI。
發佈仍要求相同來源的完整手動驗證。提交與推送授權見 [AGENTS.md](AGENTS.md#standing-project-authorization)。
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
- 實作變更要附該提交的驗證證據，列出已做的檢查與待執行項目。舊驗收紀錄中的 PR 僅供追溯。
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
