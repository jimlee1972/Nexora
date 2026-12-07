# PR compilation and full validation

**PR Compile** (`pr-compile.yml`) runs automatically for pull requests targeting `main` and
can also be started manually. It configures, compiles and links the Windows/Linux/macOS
Development profiles, including the graphical Editor, native ProjectPlayer, Zig gameplay and
Slang shaders. `BUILD_TESTING=OFF` excludes test binaries and test-only interfaces. It executes
no test suite, documentation audit, sanitizer acceptance, packaging or artifact upload.
Every PR, including documentation-only PRs, gets the same three compile jobs; there is no path
filter or documentation route. `PR compile result` succeeds only when every compile job succeeds,
and rejects failure, cancellation and skipping. Superseded runs for the same PR are cancelled.

**Actions > Full Validation > Run workflow** runs the existing complete cross-platform pipeline
at the chosen ref: documentation/workflow checks, CTest, native Editor/display acceptance,
sanitizers, Shipping/package checks and cloud integration. The workflow remains `build.yml`,
with the existing job/artifact identities, so release gates and historical evidence still resolve
the same producer. Standalone focused/native/audit Actions remain available for their named scopes.
Audits inspect retained evidence and do not rerun native tests. Full validation is independent of
routine PR merging; release/publication still requires successful exact-source manual validation.
Existing GitHub branch protection is not changed or bypassed.

Static policy regressions: `python3 Tools/Build/TestWorkflowSeparation.py`. Native execution of
the revised workflows must be reported separately from passing static checks.

The first compile-only run47739263530 passed Linux and exposed existing Network portability
errors on macOS and Windows. Optional event guarantees now inspect standard optional move
assignment instead of libc++'s unannotated converting assignment; policy fingerprint flags
explicitly convert both booleans before bit operations for MSVC. These are compile-time/type
repairs: event publication, encoded policy bytes and strict compiler diagnostics remain intact.
That original failed run is retained; the repaired source needs its own hosted compilation.
Run47740107833 then reached the same optional trait in the interpolation bridge and an MSVC
exported-class comma-separated constexpr declaration in AIIntegration. Apply the same optional
move trait and separate the two constant declarations without changing names, values or layout.
These original failures remain retained; no current-source acceptance is inferred.

Windows Showcase acceptance retains a bounded failure-only snapshot/process observation before
cleanup. Only actual Boolean process states and Int32 exit codes are recorded; unavailable getters
never become a running process or exit0. The original fresh-export reader, key order, deadlines, visual predicates and cleanup
remain unchanged; success emits no diagnostic record. Existing manual Windows Vulkan acceptance
also runs the owning reader/consumer fixture and the observation controls. The original missing
Runtime export remains unclassified; implementation and exact-source validation status are kept
in the [failure observation record](evidence/EditorWorkflow/Windows-Showcase-State-2026-12-04.md).

The desktop and Linux-display artifact inventories include
`artifacts/editor-packaged-source-interleaved/` and
`artifacts/editor-native-source-process-scope/`. The existing native cases write interleaved
SDK/source-publication screenshots and receipts to the former; their process scopes write
original outcome, cleanup and survivor receipts to the latter. Missing uploads previously
prevented inspection after hosted runners disappeared. This inventory addition changes no
test input, deadline, predicate, job selection or manual trigger. Static path checks are not
proof of native success or hosted retrieval; those remain pending at the actual source.

The separate `editor.linux_twod_asset_controls` case ports the previously external X11 probe
into hosted acceptance. It uses real input and rendered pixels for Atlas/Clip/source information
popups, narrow controls and Preview Resume/Pause/Restart; Help/Cancel/close conserve authored
file hashes. It retains screenshots, streams and a source-bound receipt beneath
`artifacts/editor-atlas-clip/controls`, with process containment receipts beside it. It has its
own 120s bound and does not alter existing native authoring/Build fixtures. It passes at hosted
source `291a7101` with ten captures and ten conserved authored hashes; see
[the scoped result](evidence/EditorWorkflow/Compact-Atlas-Clip-Hosted-2026-12-03.md).
The standalone 1x/2x widget case also passes at main `48c7e4fd` with byte-identical UI code;
that separate source is recorded explicitly. Artifact inspection, full current-head CI, native
2x and physical-host acceptance remain pending. Earlier-source probe passes do not validate this port.

The existing manual **2D Native Regression Diagnostics** entry also builds the controls fixture,
requires all seven Linux cases (the prior six plus Sprite feedback layout), and uploads Atlas/Clip
outputs. Its Windows cases are unchanged. This focused run supplies only its selected scope;
full acceptance is independent of routine PR compilation.

The focused Linux job additionally builds the cooked-product host/compiler and requires the
original `twod.cooked_product_native` case separately after the seven Editor cases. Its report
and acknowledged SAVE position are emitted before final assertions, and both focused/full desktop
uploaders retain `artifacts/twod-product-native/` on failure. Native commands,900 frames, waits,
predicates and90s remain intact. This diagnostic addition awaits manual validation at its source.
Original sourceb17 full Linux records611 passed/one font skip/one cooked-product failure/613;
read-only audit47078254013 preserves that failure and its raw hash. Actual conjunction values
were absent there, as in sourcee1; no cause is inferred from later passes.

`editor.sprite_source_feedback_ui` reuses the actual Inspector fixture in its separate
`--feedback-layout` mode: writable/read-only/Play at150/280/1000 logical widths and1x/2x.
Blocked feedback must reserve the font-measured wrapped height plus item spacing relative to
the writer baseline. Scene, World and project files remain byte-identical; original control
positions are restored. Its90s case and direct test-only ImGui dependency preserve the default
fixture/native producer and original assertions. ✅ Source18857030 passes18 Linux observations
in1.21s and all seven selected cases; final current-head full CI remains pending. Text measurement
runs inside the actual Inspector Begin/End before EndFrame and requires its prebuilt atlas intact;
the [source-bound receipt](evidence/EditorWorkflow/Narrow-Sprite-Feedback-Linux.md) preserves both
initial failed measurements.
These are UI geometry checks; native2x and rendered-image inspection remain separate.

The separate manual **Editor Evidence Audit** entry reads retained same-repository logs.
Supply the original run ID, exact source SHA and completed job IDs. The hosted collector uses
read-only Actions permission, validates their linkage, retains original log hashes and prints
bounded CTest failure/workflow summaries. It executes no native tests and does not replace an
original failed conclusion. Its own source and the audited source are separate fields. Native
diagnostics still run their original jobs; audit success never satisfies a native merge gate.
This performs evidence analysis where the logs reside; executor network settings are unchanged.

Some GitHub CLI versions reject control sequences in original job logs. Only after that exact
CLI rejection, the collector retries the raw job-log API with `--allow-escape-sequences`, directing
bytes to its owned file. Older CLIs retain their normal path. Original bytes and hashes are
preserved; concise output remains JSON-encoded and parsing/identity/native conclusions stay
unchanged. Per-job `download_errors` retain the initial rejection even after a successful retry.
Unrelated API/auth failures follow the existing fallback and remain failures if both readers fail.

The concise case selection includes the registered native Atlas/Clip controls and cooked-product
Player cases. This exposes their original status and timing alongside the ordered workflow
cases; it does not rerun tests or infer the cause of an earlier failure from a later pass.

The audit entry is deliberately not reusable. The original contents-only native call chain rejects
an audit job requesting `actions: read` inside its reusable workflow and invalidates the call graph
even when that job is skipped. Original integrated-main Build47044020940 fails before any job
starts for exactly this reason. The independent audit entry keeps its own job-scoped read
permission independently of native caller grants. Earlier successful direct audits below
used the historical combined entry and did not validate its reusable call chain.
See [the original failure and repair scope](evidence/EditorWorkflow/Audit-Permissions-2026-12-03.md).

✅ Standalone manual audit47047162372 succeeds at integrated main6401, including eight parser
tests and unchanged original e1 failure/pass/skip records. It runs no native tests. Fresh full
Build47047103906 at the same source has since completed successfully:23 successful jobs and one
expected optional diagnostics skip, Linux611/one font skip/612 and dedicated Editor300/300.
✅ Corrected collectore4efa40d audit47064388741 verifies both original Linux logs and its ten tests,
actually exercising the raw-control opt-in path. Exact source/timing/hash records and the retained
failed collector are in the linked scope. Final own PR-head full CI, native2x and image/physical
gates remain separate; audit success never replaces native execution.

Static checks use pinned PyYAML6.0.3 from `documentation-requirements.txt`:

```sh
python3 Tools/Build/TestWorkflowPermissions.py
python3 Tools/Build/WorkflowPermissions.py
```

The checker follows local reusable calls from every manual entry, including skipped jobs, and
rejects permission expansion or a non-reusable callee. External reusable workflows and GitHub's
repository-default token configuration are outside its scope; hosted CI remains required.

✅ Manual audit47030724600 at collector `958c3145` reads original sourcee1 Linux logs without
rerunning tests. It preserves Editor299/299 and the full desktop's608 passed/one skipped/one
failed among610, including the unknown resize/movement predicate. Original log digests, source
hashes and separate collector identity are in [the ordered ED-WF review](evidence/EditorWorkflow/ED-WF-05-08-09-Hosted-2026-12-03.md).
Audit success and earlier native passes do not qualify the later PR head for merging.

✅ A separate read-only audit47033314639 at collector `e38b7cdf` recovers published main48c's
original Editor299/299 and Linux609 passed/one skipped/610, zero failures. Its overall Build still
fails four cloud provenance checks; the later sourcee1 cooked-product failure remains separate.
The same ordered receipt binds both sources and neither audit executes native tests.

Graphical Linux jobs install `python3-pil` for native screenshot inspection in
`Tests/EditorImGui/LinuxGameRunConsole.py`. Setup checks the Pillow import before configuring
the engine so a missing image reader fails immediately. The Linux display job also requires
the Console case to be registered and runs it with the existing packaged-Play preflight before
the unchanged full Editor suite.

## Manual build and release control

PR compilation is the only automatic build entry. Full validation, focused tests/audits and
build/package/publication entries remain manual-only; pushes, tags, merges and environment startup
do not launch them. Agents must not invoke local builds or dispatch Actions without
an explicit request to run them. Existing build/packaging scripts remain the implementation used
by Actions; Editor project Build/Play remains an explicit user action.

Use **Actions > Full Validation > Run workflow** for full cross-platform validation at the selected ref.
Historical references to full Build below refer to this unchanged `build.yml` producer.
**Windows 2D SDK** builds and verifies a candidate; **Publish tested Windows 2D SDK** takes an
existing `sdk-2d-windows-x64-vMAJOR.MINOR.PATCH` tag and promotes its tested bytes. Publication
requires the latest manual candidate and full Build at the tagged SHA to have completed
successfully. A different publisher SHA also requires its own successful latest manual Build.
Creating a tag or recovery branch does not start anything.

**Actions > Release > Run workflow** accepts `platform`: `all` (default), `windows-x64`,
`linux-x64` or `macos-arm64`. Only selected Shipping/Full Showcase packages are built.
An empty `release_tag` uploads artifacts only. An existing `vMAJOR.MINOR.PATCH[-suffix]` tag
at the run's exact SHA requests a draft containing only selected platform assets. Run **Full Validation**
manually at that SHA first; its latest run must succeed before draft creation. Drafts require
separate publication by a person.

For a downloadable standalone Editor, use **Editor Release**, currently Windows x64 DX12.
An empty `release_tag` produces an artifact. For a draft, first create an
`editor-vMAJOR.MINOR.PATCH[-suffix]` tag, manually run **Full Validation** at its SHA and require the latest
run to succeed. Select that tag and supply it as `release_tag`. The workflow calls
**Windows Editor package** under the same manual event, including extracted ZIP startup and
Build/Play verification. See [Editor download instructions](../Editor/README.md#editor-release-download).
The package workflow can also be launched directly by hand.

VS Code disables automatic configure/build and debugger pre-launch tasks. Debugging prompts for
an existing executable and working directory. Its tasks explicitly dispatch manual GitHub
Actions using an authenticated `gh` CLI and a prompted Git ref. `cloud-setup.sh` installs tools
and reports versions without configuring the project.

The Build workflow's change-detection and documentation validator remain available; manual runs
select full validation. `CI result` fails if any selected job fails or is cancelled.

## Reproducible Linux Vulkan sanitizer environment

`PrepareVulkanICDOrder.py` collects every ICD manifest from the normal Linux/XDG discovery
directories, requires exactly one lavapipe descriptor and places it first, followed by every
other manifest in lexical order. It does not remove drivers or change device-selection rules.
Existing driver selectors/filters, malformed manifests and ambiguous lavapipe descriptors fail
closed. The Build contract passes this complete order only to the ASan CTest step and its
failure collector; desktop/Xvfb and Shipping retain their normal discovery configuration.

With Mesa25.2.8, manifest discovery order can change GNU UNIQUE ownership and whether lavapipe
remains loaded. Its unload path can leave driver allocations reported after module symbols have
disappeared. The complete lavapipe-first order stabilizes the existing process-retained driver
configuration. This is a CI mitigation: it does not repair Mesa unload cleanup or establish
default-order driver-unload memory cleanliness. That separate follow-up remains open.

The CI ASan configure additionally enables `NEXORA_BUILD_VULKAN_SANITIZER_CONTROL`. Its separate
`NexoraVulkanSanitizerControl` executable compiles the existing native scene source with a private
fault define. After all29 scene submissions, pixel/error/teardown assertions, it intentionally
loses17 bytes. Compilation requires ASan. `VerifyVulkanSanitizerControl.py` requires the completed
scene marker/capture, a nonzero native exit and exactly that one symbol-attributed17-byte leak;
disabled detection, unavailable execution, additional errors or unrelated crashes fail. The four
original acceptance executables retain their assertions and deadlines. Registration of those
four gates and the positive control is required before the full ASan suite executes. The control
is opt-in, Linux-native-only, excluded from ordinary Development/Shipping, and adds no skip path.

Linux ASan CI 保留正常 Linux／XDG 搜尋到的全部 ICD，只固定為 lavapipe 優先、其他 manifest
依路徑排序，不移除驅動或改變裝置選擇規則。這穩定既有的 process-retained 驅動環境，不代表
Mesa 卸載清理已修復；一般順序／卸載後的記憶體乾淨程度仍待追蹤。獨立原生正向對照完成
29次場景提交與既有像素／清理斷言後，故意漏出17 bytes，必須由 LSan 精確偵測；關閉偵測、
缺少原生執行或其他錯誤皆不能通過。原本四個原生驗收程式、期限與 sanitizer 選項維持原樣。

## Failed Linux Vulkan sanitizer diagnostics

The mandatory `linux-sanitizers` CTest gate retains its original exit status. Only after that
gate fails, `DiagnoseVulkanSanitizers.py` retains its `LastTest.log`, public system Vulkan
ICD/layer identity fields and fixed graphics/runtime package versions. One additional existing
native scene helper invocation records Vulkan loader diagnostics and glibc `LD_DEBUG=files`
mapping bases before driver unload. The helper's 30-second native deadline is unchanged; the
outer diagnostic invocation is bounded to 45 seconds. Its exit code is retained and propagated.
It is evidence only and cannot turn the original failed job into a pass.

Only the native child receives tracing variables. The collector preserves its caller's complete
driver order, layer settings and sanitizer options, without suppression, whole environment dump
or credential capture. An always-run artifact step
retains available diagnostic files for seven days after the original sanitizer failure. Passing
gates incur no diagnostic invocation. Public inventory, the bounded native probe output and
mapping/unload lines also appear in job logs; the full original suite log stays in the artifact.
This supports allocation attribution; an unexplained
passing diagnostic does not prove the hosted leak fixed or complete ED-M7 acceptance.
Run `python3 Tools/Build/tests/test_vulkan_sanitizer_diagnostics.py -v` for process-level
checks of native-only tracing, existing driver/sanitizer environment preservation, original
failure-log conservation, successful-probe nonreplacement, and failure/unavailable exit codes.

Linux sanitizer 原始 CTest 失敗狀態持續保留；僅失敗後收集公開 ICD／layer 身分、固定套件
版本與原始日誌，再透過既有 native helper 記錄一次 loader 診斷與卸載前 mapping base。
保留 native 30 秒期限及外層 45 秒界限，繼承呼叫端完整驅動次序與 sanitizer／layer 設定。
診斷回傳碼會保留並傳遞，檔案保存七天；不擷取完整環境或憑證，不宣稱洩漏已修復。

## Native Zig test linking

Zig 0.17.1 no longer provides `@cImport`. ABI tests declare `C_HEADER` through
`nexora_add_zig_test`; `RunZigAbiTest.py` translates that canonical header with the selected Zig
compiler on every test invocation, then imports the generated `c` module. Included C headers
therefore cannot leave stale ABI evidence. Translation and test failures propagate normally,
and generated files stay in the binary tree. Translation caches are shared within that test
directory while each test owns its generated module and local cache.

`nexora_add_zig_test` runs ordinary `zig test` on Linux and Windows. On macOS,
`RunZigTestWithHostLinker.py` asks Zig to emit assembly for its standard test runner, then
builds Zig's bundled compiler-rt object, then uses the configured C++ compiler and optional SDK
sysroot to assemble/link and execute it. The compiler-rt object supplies quad-precision conversions
used by Zig's UBSan diagnostics that Apple Clang's runtime does not provide.
This avoids Zig's Mach-O libSystem resolution failure with newer Apple SDKs. Each test owns a
separate output directory. Compile, link and test failures remain failures; tests are not skipped.
Debug assertions, UBSan diagnostics and stack-probe instrumentation retain Zig's defaults.

## Documentation-only scope

- All changed paths must end in `.md` (case insensitive).
- `.github/`, `Tests/`, `Content/`, `AGENTS.md`, and `CLAUDE.md` require full CI even when Markdown.
- Any other file type, a mixed change, an empty/unknown comparison, or a version tag requires full CI.
- PRs compare the merge base with their head; ordinary pushes compare before/after commits. A new
  topic branch compares against the default branch. A new default branch uses full CI.
- Git rename detection is disabled, so renaming code to Markdown cannot hide the old code path.
- Routing supports historical event fixtures; only the separate PR Compile workflow starts on PRs.

The documentation validator checks UTF-8, nonempty content, final newlines, closed fenced blocks,
and the existence of local Markdown links/images in changed files, using a pinned CommonMark parser
for inline/reference links, balanced parentheses and list containers. It skips code examples,
remote URLs, and heading-anchor validation. Roadmaps in `Roadmap/en/` and `Roadmap/zh-TW/` must
exist, change, or be deleted as bilingual pairs. A maintained mapping covers differently named
legacy pairs; new same-name pairs are required automatically. This checks paired updates, not
translation equivalence. When the comparison is unavailable,
changed-document validation is unavailable and full CI is required.

Existing build check names remain available as skipped checks on documentation-only changes.
`CI result` aggregates the manual Full Validation; `PR compile result` aggregates PR compilation.
This change does not edit repository protection settings. The whole workflow is not filtered with `paths-ignore`, avoiding
required workflow checks left pending by an omitted run.

## Local validation

For the exact cloud Editor branches listed in `editor-ci-cleanup.cjs`, change detection cancels
only queued/running `build.yml` runs from superseded heads in this repository. It rereads the
branch before each cancellation and stops when the head changes. Current-head push and PR runs,
main, foreign repositories and unlisted branches remain eligible for their complete CI gates.
Cleanup errors are warnings; they never override build acceptance. The existing actions-write
permission and legacy ED-M0 allowlist remain unchanged. The current roadmap group additionally
requires the repository owner as workflow actor and the same actor on every superseded candidate;
missing/foreign actors are retained. This group includes only published session-owned branches and
its own cleanup branch, never a wildcard or arbitrary future branch. Run the guard cases with
`node Tools/Build/tests/editor-ci-cleanup.test.cjs`.

```bash
python3 -m pip install --requirement Tools/Build/documentation-requirements.txt
python3 Tools/Build/TestDocumentationCI.py
python3 Tools/Build/DocumentationCI.py --event /path/to/event.json --event-name pull_request
```

The scripts use Git and pinned `markdown-it-py`/`mdurl` packages. Workflow changes themselves require full CI.

Routing-test repositories disable automatic Git maintenance and GC in their own local config
before the first commit. Detached housekeeping must not outlive these temporary fixtures or race
their strict cleanup. Production repositories, user/global Git settings, routing decisions and
cleanup error handling are unchanged; cleanup failures still fail the tests.

## 繁體中文

`editor-ci-cleanup.cjs` 只對明列的本次雲端 Editor branch 清理本 repo 舊 head 的 queued／running
`build.yml` run。每次取消前重新讀取 branch；head 推進即停止。當前 head 的 push／PR run、main、
其他 repo 與未列 branch 均保留完整 CI。清理失敗僅回報 warning，不取代驗收；既有 actions-write
permission 與 ED-M0 清單維持原樣。可執行 `node Tools/Build/tests/editor-ci-cleanup.test.cjs`
驗證八個 guard case。

`PR Compile` 對送往 main 的 PR 自動執行三平台編譯與連結，關閉測試，不執行文件檢查、
CTest、驗收或封裝。`Full Validation`（保留 `build.yml`）須由 Actions 手動啟動，執行原本
完整文件／建置／測試／封裝。以下文件差異分類僅是保留的工具規則；手動入口一律選完整範圍。
純 `.md` 可走文件路線，但 `.github/`、`Tests/`、`Content/`、
`AGENTS.md`、`CLAUDE.md`、其他副檔名、混合變更、未知／空白比較與 tag 都保留完整 CI。
新 topic branch 與 default branch 比較；PR 使用 merge base。停用 rename detection，避免
程式改名成 `.md` 後漏掉完整驗證。

文件檢查涵蓋 UTF-8、非空內容、檔尾換行、code fence 與本地 link／image 路徑存在；使用
固定版本 CommonMark parser 處理 reference link、平衡括號與清單縮排，略過程式碼範例、
遠端 URL 與 heading anchor。Roadmap 中英文文件要求成對存在、更新或刪除；異名舊文件
以映射配對，新增同名文件自動要求另一語言版本；不自動驗證翻譯等價。無法比較時，文件
差異驗證不可取得，改跑完整 CI。

`CI result` 固定回報結果，分類失敗或應執行工作失敗／取消皆會失敗。既有建置工作在純文件
變更時呈現 skipped。可將 `CI result` 作為 branch protection 的彙總檢查；本變更不修改
保護設定。Release 維持手動，發佈仍要求相同來源的完整手動 Full Validation；tag 不會觸發建置。

Routing test 的短期 Git fixture 在第一個 commit 前以自己的 local config 關閉自動
maintenance／GC，避免 detached housekeeping 超出 fixture lifetime 並與嚴格 cleanup 競爭。
正式 repo、user／global Git 設定、路由判斷與 cleanup error handling 都維持原樣；cleanup
失敗仍使測試失敗。

## Courtyard asset conversion

`PrepareCourtyardAssets.py` converts only the pinned CC0 KayKit single-node, single-primitive
untransformed GLBs and RGBA8 palette atlas in `Content/Showcase/Courtyard`. It verifies source
hashes, bounded accessors, triangle indices, finite streams, PNG CRC/filter data and bounded
decompression. Unsupported transforms/external buffers reject rather than being silently lost.
The generated private Showcase header retains position/normal/UV identity and a 64x64 area-filtered
atlas; authoring payloads still pass through Runtime import/cook/bundle activation before use.
`--check` and rejection tests run through CTest without Pillow or a runtime glTF dependency.
Original sources/license/inventory ship through the existing checksum-verifying package flow.

## Pose Search profile verification

`VerifyPoseSearchProfiles.py` configures six isolated CMake File API fixtures without SDK downloads.
It checks the actual compile-source and target graphs: Development and Monolithic Shipping Full
include PoseSearch with only a Foundation dependency; explicit OFF, Shipping Minimal/Dedicated,
and headless builds omit its implementation and target. `build.pose_search_profiles` runs this
gate through CTest. It does not replace compiling/testing the enabled library.

`VerifyAnimationProfiles.py` checks the optional Foundation-only `NexoraAnimation` target and source
graph in Development, explicit OFF, Shipping Minimal/Full/Dedicated, and headless profiles. Only
Development and Shipping Full include pose storage/retarget code; Full uses Monolithic linkage.

## Shipping optimization

Custom `Shipping` configuration names do not inherit CMake's Release compiler flags.
`NexoraBuildConfig.cmake` explicitly selects `/O2` on MSVC and `-O2` on other supported compilers,
in addition to the existing required IPO/LTO. Development and Debug retain their existing settings.
This policy retains descriptor checks, assertions and precise floating-point semantics; it does
not introduce `NDEBUG` or fast-math. It applies with both single- and multi-configuration generators.

自訂 `Shipping` 設定名稱不會繼承 CMake 的 Release 編譯旗標。建置政策在既有 IPO／LTO
之外明確指定 MSVC `/O2` 或其他支援編譯器 `-O2`；Development／Debug 維持既有設定。
保留描述資料驗證、assertion 與精確浮點語意，不加入 `NDEBUG` 或 fast-math；單一與多重
configuration generator 均適用。效能改善需由目標主機實测驗證，不能由旗標直接宣稱驗收。

## Parser soak on local hosts

`editor.parser_robustness` retains its deterministic seeds, assertions and default 2,000 mutations
per parser. It prints each parser's start and elapsed completion time for timeout diagnosis.
`NEXORA_PARSER_ROBUSTNESS_TIMEOUT` is a positive integer in seconds (default 300); zero and malformed
values reject at configure time. A slower local host can explicitly select a larger bounded deadline
without lowering iterations. CI keeps its 300-second default. Retain the selected deadline and any
original timeout in host acceptance evidence; a successful run does not retroactively erase failure.

`editor.parser_robustness` 保留固定 seed、斷言及預設每個 Parser 2,000 次變異，並輸出各
Parser 的開始及完成耗時，方便診斷 Timeout。`NEXORA_PARSER_ROBUSTNESS_TIMEOUT` 為秒數
正整數，預設 300；零或格式錯誤會在 Configure 拒絕。較慢的本機可明確選用較大的有界
時間上限，不降低 Iteration；CI 保持 300 秒預設。驗收證據須記錄所用上限與原始 Timeout，
後續成功不回溯抹除失敗。

For the three large Editor hierarchy/pose correctness runs,
`NEXORA_EDITOR_HIERARCHY_TIMEOUT_SCALE` is a positive integer multiplier (default 1) of the
existing aggregate deadlines. It does not change the 100,000-node fixtures, sample counts or
assertions, and does not redefine a frame-time acceptance budget. C++ capture JSON validators
use `NEXORA_CAPTURE_TIMEOUT_SECONDS` from their process environment (positive finite seconds,
default 30) for the generator child. Schema/precision/rejection checks still run, including under
Python `-O`. Record local overrides and original failures; CI retains all defaults.

三項大型 Editor 階層／Pose 正確性測試可用 `NEXORA_EDITOR_HIERARCHY_TIMEOUT_SCALE`
正整數倍率調整既有整體期限，預設 1。10 萬節點 Fixture、Sample 數及斷言都不變，亦不
重新定義產品幀時間預算。C++ Capture JSON 驗證器從 Process 環境讀取
`NEXORA_CAPTURE_TIMEOUT_SECONDS`，須為正且有限的秒數，預設 30，僅控制產生器 Child 的
期限；Schema／精度／無效資料拒絕檢查照常執行，包含 Python `-O`。須記錄本機 Override
與原始失敗；CI 維持所有預設。


The 100k-node hierarchy correctness and lifecycle executable emits flushed phase transitions to
stderr, including run, dataset, DPI, cycle (`-1` for correctness), and elapsed milliseconds on
completion or exception. Source generation/write, scene load, warmup/navigation/reload, source/history
checks and fixture destruction are distinguishable. A hard timeout can leave a final `status=start`
without completion; that identifies active work, not its cause. Benchmark stdout remains schema-1
JSONL, and phase logging stays outside each measured frame. Run `ctest --preset linux-development
--output-on-failure` for failures, or add `-V` for successful phase output; CTest also retains it in
`build/linux-development/Testing/Temporary/LastTest.log`. The same-commit Windows timeout investigation
remains open; fixture sizes, samples, assertions, deadlines and production budgets are unchanged.

10 萬節點 Hierarchy 正確性／生命週期程式會把階段切換立即 flush 至 stderr，包含 run、
dataset、DPI、cycle（正確性為 `-1`），完成或例外時記錄毫秒耗時。可區分 source 產生／寫入、
scene 載入、warmup／navigation／reload、source／history 檢查與 fixture 銷毀。硬性逾時可能只
留下最後的 `status=start`，可定位當時執行的工作，但不能證明原因。Benchmark stdout 保持
schema-1 JSONL，階段輸出位於個別量測 frame 之外。CTest 的 `--output-on-failure` 顯示失敗
輸出，`-V` 可顯示成功輸出；完整紀錄亦保留於上述 `LastTest.log`。相同 commit 的 Windows
耗時差異仍待調查；fixture 規模、sample、斷言、期限與 production budget 均未改動。


The exact session-owned `feat/twod-cooked-services` branch uses the existing stale-run cleanup
with a separate one-branch allowlist. Only repository-owner runs at superseded SHAs are eligible;
current-head push/PR runs, contributor actors, forks, other branches and a branch that advances
during inspection are retained. This does not change required checks or general branch policies.

## Testing option initialization

The root configures CTest before Engine/App subdirectories. This establishes CTest's canonical
BUILD_TESTING default (ON) before any module decides whether to compile its private test interfaces.
A fresh non-preset configure must not compile a module with an undefined testing option and then
register/link tests after CTest later enables it. Explicit `-DBUILD_TESTING=OFF` remains authoritative;
private test seams stay excluded and no tests are registered. Preset/cached ON is not a substitute
for testing this clean default configuration. This changes initialization order, not assertions,
timeouts, build feature dependencies or Shipping acceptance requirements.


## Integrated cloud acceptance entry

After the cloud-priorities candidate merged into main, its branch-only wrapper was removed from
`build.yml`. All Build jobs retain the common documentation route and aggregate gate. Cloud
integration acceptance remains available through the separate manual `cloud-integration.yml`
entry; it is not silently skipped behind a retired feature-branch condition. This repairs the
routing failure observed in manual Build run 46892041992 without changing its strict tests.


## Focused native 2D regression diagnostics

The manual **2D Native Regression Diagnostics** workflow builds the actual graphical Editor and
runs reflected numeric/array controls, the real compiler diagnostic route and Sprite-mask GPU
pixels. It retains native screenshots/streams and reports the pinned Zig compiler's invalid-build
exit code after the native gesture test, so the probe does not warm its measured startup path.
The existing native gesture deadlines, Save/Undo/Redo/readonly checks and pixel assertions remain.
The compiler fixture uses the separately observed argv `build-obj build.zig` to verify syntax
error/location transport without timing Zig 0.17's unrelated cold build-runner bootstrap.
Before a newly added workflow is registered on main, the existing manual Cloud Priorities entry
can call it with `native_2d_diagnostics=true`; the default cloud profile matrix is unchanged.
The Windows diagnostics job compiles the actual pinned-Zig native wait fixture, then exercises
GUI source invalidation/cancellation and state-export writer ownership with their original bounds.
Each GUI click observes actual Editor focus, pointer, press and release before testing its result;
the complete gesture shares the original ten-second input bound without retrying the click.
When the launched game owns the Windows foreground lock, native input queues attach only for
activation and always detach before the observed gesture. The gesture moves and records the
actual OS cursor before acknowledging pointer delivery, keeping native polling and owned-HWND
messages consistent. The state-export C# writer is compiled
as `NexoraShowcaseStateExportFixture` during test-host build; the functional test loads its DLL,
retaining its twenty-second outer bound and five-second incomplete-publication check without
including cold Roslyn compilation in that budget.
Focused diagnostics supplement Full Validation; routine PR merging requires successful PR compilation
at the current source. This entry is dispatched only on an explicit user request.

### ✅ Later source-bound diagnostic and Editor evidence

Source7e85dbcc manual diagnostics47079432532 passes Linux7/7 Editor cases plus unchanged
product1/1 (4.20s), and Windows2/2. Actual feedback18 rows pass0.84s and controls71.27s;
native process receipt0/0/0/0. Product observations now expose resize1 and entity_x0.7
matching the acknowledged SAVE with all900 presented frames,800×600 and SAVE/OPEN intact.
Original b17 dedicated Editor301/301 also passes, including feedback1.49s/controls93.22s;
its whole Build remains failed due the separate original product3.67s assertion. Source7e
read-only audit47083043732 passes ten tests and preserves those exact original conclusions.
✅ Full7e Build47079959707 succeeds:23 jobs/one expected optional skip; native2x/images/physical/full parents
stay unaccepted. See [the ordered source-bound evidence](evidence/EditorWorkflow/ED-WF-05-08-09-Hosted-2026-12-03.md) and its JSON receipt for identities,
original hashes and separate scopes.

### Read-only Linux workflow artifact receipts

The manual **Editor Evidence Audit** entry also accepts `evidence_artifact_kind=linux-workflow`
with an original artifact ID, exact source/run and one original job ID. The default artifact kind
remains `windows-package`; leaving the artifact ID empty retains the original log reader.
Only the completed successful manual Build's Linux desktop or dedicated Editor artifact contracts
are accepted. The reader checks original repository/source/run/attempt/job/name and outer size/digest,
then reads the timestamped interleaved receipt and exactly four source-process JSON receipts.
Five successful replacements,13 source publications, recovery6, original counters/handles,
rejections/finalizers and zero interrupted/leftover/surviving owned processes must remain complete.
The original four cycle rows and six live observations are distinct from five replacements.

Archive/path/JSON/resource/download guards are shared with the package reader. Original capture
bytes are streamed only to verify the receipt's hashes; no images/binaries are executed, rendered
or printed. Owned temporary archives are removed, and only bounded text evidence is uploaded.
These four selected directory receipts do not replace the separate whole-job10/11 process-log
observations. Synthetic guards alone establish no hosted/native/visual/physical acceptance;
source-bound actual artifact inspection and final-head delivery qualification remain required.

The initial collectors47108076331/47108213377 at c1f2a5d8 failed after checking the archives because they incorrectly
required the reimport-only `saved_reopen_verified` field in an interleaved receipt. The original
successful source7e producer remains unchanged. The corrected contract checks the actual shared
publication count, preserved half-frame clock and failed-import retention; it does not claim a
reopen observation for this scenario. Keep the failed collector separately from native acceptance.

✅ Original7e Linux Editor/desktop artifact inspection passes at collector8d in audits47108621065
and47108804080: four clean source-process receipts, five receipt hashes, interleaved5/13 and11
capture byte hashes per archive. Original size/digest and collector text-artifact API/upload hashes
agree. See [the immutable receipt evidence](evidence/EditorWorkflow/Linux-Artifact-Receipts-2026-12-03.md).
Rendered-image/native2x/physical and full-parent gates remain unaccepted.

The optional `linux-source-workflows` artifact kind additionally reads the original services,
SDK reload and reimport receipts from the same two archive contracts. It requires five phases,
33 replacements/34 live observations, seven rejects, obsolete-result discard, Stop cancellation,
codec80, retired finalizers0..32 and stable native handles/counters. Reimport requires32 cycle
rows,70 publications, Build verification and its own reopen flag. Additional capture bytes are
hashed; unknown JSON fields and command logs are excluded from the bounded text report.
✅ Actual reader4fac audits47123039273/47123616509 verify both original7e archives: SDK33, seven rejects, Stop, reimport70, five phases, eight JSON hashes and35 PNG byte hashes each.
See [the full source record](evidence/EditorWorkflow/SDK33-Reimport70-Artifact-Receipts-2026-12-03.md); later-head CI and unaccepted image/device/parent gates remain separate.

✅ The later delivered main payloaddc80 (qualified sourcee01) passes full Build47185374084 and
read-only log audit47205324628: Linux614/Editor301 complete registries and10/11 zero-leftover
process scopes. Its cloud recipe requires88 selected tests, all passing without skips. This is
log/native qualification at that source; it does not inspect later reader archives or render images.
See [the ordered source-bound record](evidence/EditorWorkflow/ED-WF-05-08-09-Hosted-2026-12-03.md).
PR853 reader integration still requires its own current-source manual CI/artifact audits/reviews.

### Native compiler-close receipt audit

Explicit `evidence_artifact_kind=linux-compiler-close` reads one successful original full Linux
artifact or the opt-in `native_suite=compiler-close` diagnostic artifact. The bounded reader
checks exact producer/source/run/attempt/job/artifact identity and ZIP digest, actual compiler
ancestry/source fingerprints, native-close exit0/no late admission, expected authored bytes and
one separate zero-cleanup process scope. It emits two JSON hashes and text only; archive contents
are never executed. Original Windows/log/basic/full-source modes keep their contracts.
✅ Focused source199d9fe run47238333063 passes2/2; audit47239677960 passes55 pure guards
and verifies the original17,348-byte archive/two JSON hashes. ✅ Later source3ab3 full
Build47240155497 and five actual audits verify both full Linux original8JSON/35capture and new
2JSON close contracts; latest-main52713653 integrated-source CI/PR858 delivery remain pending.
See [native-close scope and source-bound acceptance](evidence/EditorWorkflow/Native-Compiler-Close-2026-12-04.md).

✅ Reader source8c291 was delivered by PR853 as089846f4 after complete manual Build47213065641,
three current-source audits47229184884/47229331359/47229438324 and31 final-head checks.
Both original7e compatibility reads and actual current archives match their respective digests;
current archives each verify8 JSON/35 captures/SDK33/reimport70. This delivery supersedes the
previous pending PR853 reader-integration status; it does not accept native-close-while-compiling,
rendered-image/nativeOS2x/physical/clean-host/full-parent gates or the unclassified ray cause.
