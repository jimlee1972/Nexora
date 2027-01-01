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

`windows-2d-sdk.yml` builds candidates on MSVC, then tests the exact ZIP in an independent Windows
job. That job physically denies access to renamed VS/Windows SDK installations, uses fresh Zig
caches and has no engine source checkout. The producer and consumer are separate jobs. A tagged
release promotes the tested ZIP bytes; `release` publication never rebuilds or overwrites an SDK.
在同一份來源提交手動執行 **02 驗證｜完整驗證** 和 **03 SDK｜建立 Windows 2D 候選版**。
兩者最近一次手動執行都成功後，為該提交建立與 sdk.json 版本相符的標籤，例如
`sdk-2d-windows-x64-v0.3.1`。在 **04 SDK｜發布 Windows 2D 正式版** 填入該標籤。
若發布工作流程使用不同提交，該提交也須通過完整驗證。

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
acceptance; physical display/input, formal assets and target-PC FPS remain NOT_RUN. Tagged release
promotion requires the latest successful manually initiated candidate and full Build at the same source SHA;
no release rebuild or overwrite is permitted. The game lock pins the resulting archive SHA-256.

## Retrying immutable publication

The tag identifies the tested SDK source, not the publisher implementation. If publication fails
before creating a release, retain the tag and logs. Manually run **Publish tested Windows 2D SDK**
with the existing `sdk-2d-windows-x64-v<version>` tag in `release_tag`. Tag pushes and recovery
branches no longer trigger builds or publication. The latest manual candidate and full Build at
the tagged source must have completed successfully. If the selected publisher commit differs,
its latest manual full Build must also pass. The publisher downloads the original artifacts and
validates the unique consumer receipt recursively. Missing or multiple receipts fail. Source,
ZIP SHA, embedded manifest, native DX12 and offline-rebuild checks remain mandatory. Publication
does not rebuild or overwrite any release; `gh release create` rejects an existing version.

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
