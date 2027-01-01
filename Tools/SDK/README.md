# Windows script-only 2D SDK

SDK 0.2.0 is published in the immutable [`sdk-2d-windows-x64-v0.2.0` release](https://github.com/jimlee1972/Nexora/releases/tag/sdk-2d-windows-x64-v0.2.0) and provides a Monolithic Shipping DX12 generic
host, asset compiler, Zig bindings/build entry, export tools, Ninja 1.13.2 and redistributable CRT.
Current source and newly built SDK candidates require Zig 0.17.1, CMake 3.25+ and Python 3.10+;
MSVC, Windows SDK and engine source are not consumer requirements. Published SDK 0.2.0 retains
its Zig 0.14.0 requirement; always follow the compiler version in the selected archive's manifest.
The SDK is for development, not the complete game.

Verify the archive SHA-256 against a reviewed game lock before extraction. Then run
`python Tools/SDK/SDK.py verify <sdk-root>`; `sdk.json` records version, source, target, ABI,
configuration and all payload hashes. The manifest excludes only itself. Keep SDK code read-only;
put Zig caches and build products in the consumer build directory. Never silently build engine
source after SDK validation/download failure. Published versions are immutable.

Before `project(... LANGUAGES NONE)`, select Ninja and set `CMAKE_MAKE_PROGRAM` to
`<sdk>/Tools/Ninja/ninja.exe`. Include `CMake/Modules/NexoraGameProject.cmake` and use
`nexora_add_game_module` as documented in `Tools/Zig/README.md`. Export with Python:

```text
Tools/TwoD/ExportGame.py Game/game.json --runtime <sdk>/bin/NexoraGameHost.exe
  --executable-name MyGame.exe --compiler <sdk>/bin/NexoraTwoDAssetCompiler.exe
  --vc-redist <sdk>/bin --output <fresh-package>
```

The copied host resolves `game.nx2game` beside its actual executable, even from another working
directory. No game C++ compilation, child Player or launcher is required. The optional executable
name leaves existing exporter callers unchanged. PE normal and delay imports are checked in Python;
Editor/non-system/missing CRT dependencies reject before publication. No new Gameplay ABI is added.
Keep the entire exported game directory together; players do not need SDK tools or Python.
Asset preparation keeps compiler arguments ASCII-relative and atomically publishes through Python,
so Unicode project/output paths do not pass through the legacy compiler's narrow Windows argv.

## Release and evidence

`build.yml` builds candidates on MSVC, then tests the exact ZIP in an independent Windows
job. That job physically denies access to renamed VS/Windows SDK installations, uses fresh Zig
caches and has no engine source checkout. The producer and consumer are separate jobs. A tagged
release promotes the tested ZIP bytes; `release` publication never rebuilds or overwrites an SDK.
在 Actions 選擇 **02 完整驗證與 Windows 2D SDK 發布**（`build.yml`），依需求選擇 `sdk_mode` 後執行一次。

- **僅完整驗證** 為預設值。保留既有跨平台驗證，不產生 SDK 或發布版本。
- **建立並測試 SDK 候選版** 在完整驗證通過後封裝並驗證獨立 Windows 使用端，保留候選套件及測試紀錄。
- **自動發布 SDK 正式版** 僅限 main。包含前兩項，通過後自動建立版本標籤與 GitHub Release。推送提交或標籤都不會啟動此流程。

候選版與正式發布依 GitHub Releases 中最高的 Windows 2D SDK 正式版本計算下一版，僅將修訂版號加一。
例如 `0.3.9` 之後為 `0.3.10`，起始候選版至少為 `0.3.1`。標籤格式為 `sdk-2d-windows-x64-v主版.次版.修訂版`。
草稿、預發版、僅測試的候選版和單獨的 Git 標籤不會遞增正式版號。發布前再次比對，若已有另一個版本先發布，則停止並要求重新建置。
若發布失敗後留下同名標籤，只有原提交可以沿用。其他提交不會覆寫標籤。

## Windows 本機驗證與正式發布

在完整的 Nexora 專案根目錄執行 `PublishNexoraSDK.cmd`。先安裝下方試建工具和 GitHub CLI，
執行 `gh auth login` 並確認 Git 有權推送至 `jimlee1972/Nexora`。請先提交要發布的程式碼。
雙擊後會先檢查本機 main 和 origin/main。
遠端領先時會自動快轉，再以新程序載入更新後的發布工具。本機領先時會保留待發布的提交。
若有未提交的檔案、分支不符、雙方歷史分岔或無法連線，會在建置前停止。
驗證期間若遠端有新提交，會停止發布。重新執行同一個 CMD 即可再次檢查更新。
沒有適用的 Zig 時，會下載 Zig 0.17.1 到專案建置目錄並核對 SHA-256。

此命令不啟動 Actions。它執行 SDK Python 測試、建置 Windows x64 SDK，並解壓新 ZIP，
用新的 Zig 快取及精簡 PATH 執行獨立使用端的離線重建、場景和 DX12 測試。
不會移動 Visual Studio 或變更檔案權限，也不涵蓋完整跨平台矩陣或實機控制器測試。
通過後再次檢查版本與來源，以一次原子推送更新 main 和版本標籤。
上傳至 GitHub 草稿後會核對 ZIP、校驗檔、sdk.json 和 validation.txt 的上傳狀態及 SHA-256。
公開前再次核對下一版號、遠端 main 與版本標籤，通過後才依草稿 ID 發布並檢查正式發布結果。
若上傳失敗，已推送的提交與標籤會保留。請在 GitHub Releases 檢查同名草稿，工具不會覆寫草稿。

輸出在 `build/windows-sdk/packages/<時間戳記>/`，使用端紀錄在其 `evidence/`，
建置與驗證日誌在 `build/windows-sdk/publish.log`。視窗預設等待 Q 鍵，腳本可傳 `--no-pause`。

## Windows 本機試建

將 `BuildNexoraSDK.cmd` 放在完整 Nexora Git 專案根目錄或空資料夾，雙擊執行。
每次建置前會自動檢查 GitHub main。遠端領先時先快轉，再用更新後的腳本建置。本機領先時保留本機提交。
若工作目錄有修改、分支不是 main、歷史分岔或無法更新，會停止建置。更新紀錄在 `build/windows-sdk/update.log`。
空資料夾模式會下載及快轉更新工具管理的 `Nexora-local`。請準備 Git for Windows、64 位元 Python 3.10 以上、
CMake 3.25 以上、Visual Studio 2022 的 C++ 桌面開發工具及 Windows SDK。需有讀取 Nexora 和下載 Ninja 的網路權限。

本機以遠端 Git 標籤估算測試版號，不會建立正式版本。只建置 Windows x64 DX12 的 GameHost、素材編譯器與 SDK，
不建置 Editor、單機遊戲或執行雲端完整驗證。輸出在專案下的 `build/windows-sdk/packages/<timestamp>/`，
每次另存 ZIP、SHA-256、sdk.json 和解開的 sdk 目錄。日誌在 `build/windows-sdk/build.log`。
按 Q 結束，命令列可傳入 `--no-pause`。

The original0.1.0 consumer evidence covers an asset-bearing script-only fixture, portable PE
checks and two independent finite headless host runs. Its historical native/physical scope is
unchanged. The0.2.0 native DX12/offline requirements below gate promotion; physical controller,
audio, DPI, formal assets and target-PC acceptance remain separate. See workflow artifacts and
game integration evidence for actual diagnostic/NX-00 observations.


## 0.2.0 HD2D delivery

0.1.0 remains available and immutable. 0.2.0 adds flat point lights, bounded planar soft shadows,
explicit linear emission masks/selective bloom, independently optional diagnostics/debug-map
suffixes and the reusable Zig DEV ONLY scene. Original services/Sprite prefixes remain compatible.
The archive includes paired-mask preparation and diagnostic staging tools plus Noto OFL/NOTICE
under `licenses/`; retain those notices when embedding the diagnostic raster font in a game.
No normal maps, 3D height shadows, HDR display output or Editor light-authoring tools are included.

Release promotion also checks the consumer receipt SHA-256 against the actual candidate ZIP,
its source commit, real native diagnostic result and offline rebuild. The source-free independent Windows consumer builds the actual reusable Zig scene using only the
candidate ZIP, executes its 144-frame headless fallback and native DX12 path, validates complete
inventories, then reuses the same SDK offline. Consumer validation is diagnostic engineering
acceptance; physical display/input, formal assets and target-PC FPS remain NOT_RUN. Publication takes the original ZIP, SHA-256, SDK manifest and unique consumer receipt from
the same workflow run. Only the publication job can write a release. It checks that main
still points to the tested commit and rejects older versions or tags on other commits.

## 發布失敗時

先查看失敗步驟。若已建立標籤但尚未發布，且 main 仍指向同一提交，可重跑失敗的發布工作。
它會重新核對原始套件和測試收據，不會重新封裝或覆寫既有 Release。
若 main 已更新，請改用最新來源重新驗證，並避開已使用的版本號。

## 0.3.0 authored-scene candidate

0.3.0 adds actual packaged ND2D scenes to the generic 2D host, startup/catalog export, deferred
Scene V1 Replace/Additive/Unload, fresh entity IDs and a shared Editor/runtime document decoder.
The C/Zig ABI and existing legacy single-scene descriptors remain compatible. The standalone
2D Studio scene selector is a source-tool workflow; the Windows script-only SDK does not ship
Editor. Main 3D Editor text scenes are not interchangeable with ND2D scenes.

The candidate workflow builds the Shipping host/compiler and a real relocated Zig consumer,
including authored Title Sprite rendering and scene transitions in headless/native DX12 runs.
Promotion requires the exact archive hash, prior HD2D/offline checks and both scene receipts.
0.2.0 remains immutable. A candidate is not a published SDK until its release and receipts exist;
consumers must pin the newly published archive's actual SHA-256.


## 0.3.1 device-discovery candidate

The candidate replaces periodic steady-state DirectInput enumeration with initial discovery and
PnP/XInput-slot changes. Notification callbacks only mark copied atomic state; DirectInput objects
remain on the input owner thread. Unsupported notification APIs retain a logged bounded fallback.
See the [input contract](../../Engine/Runtime/GameplayInput.md#native-gamepad-adapter-and-evidence)
and [pre-fix measurement](../../Engine/Runtime/evidence/GamepadDiscovery-Windows-2026-11-04.json).

The isolated native Windows consumer must observe `discovery=device_notifications`; its receipt
sets `gamepad_device_notifications=true`. Promotion of 0.3.1 or newer requires that flag in addition
to the existing exact source/archive, HD2D, offline rebuild and authored-scene checks. The candidate
still requires full CI and immutable publication. A physical game stutter/PS4 hotplug retest is a
separate gate; registration and unit scheduling tests do not establish physical acceptance.

### MSVC SDK diagnostics

Audio snapshot flags retain the loop, paused and downmix bits (1, 2, 4).
Static checks covered all eight combinations and verified launcher label targets.
The launcher preserves the Python exit code and uses inherited console input
for Q. Windows compilation and interactive console behavior await native validation.

### Collecting Windows build failures

Run `python -B Tools/SDK/CheckMSVC.py` for a source-only check of C/C++ files
under Engine, Apps and Tools. It flags oversized literal tokens and selected
Boolean bitwise patterns, including the previous atlas and audio failures.
It does not resolve types, expand macros or replace MSVC. A local preview logs
the candidates before building. The SDK Python tests also check the source tree.

Both local and Actions SDK producers pass `-k 0` to Ninja so independent units
can finish after an error. Failed prerequisites still block dependent steps.
The local log ends with distinct MSVC diagnostic lines on failure. The original
error status prevents packaging. See `build/windows-sdk/build.log`.

Static verification covered 819 source files, 24 reconstructed shader strings,
the SDK Python tests (including simulated repeated compiler errors), embedded
HLSL tests and workflow separation checks. Native Windows acceptance is pending.
