# ✅ Scene Sprite guidance and native acceptance — Linux qualification

Task `nexora-nqn.34` starts from merged `d1bbc282` (PR #815). Healthy referenced Sprite sources
previously added the permanent Scene row `Sprite sources use cutout alpha.` despite the compact
Editor interface contract. The existing information popup now contains that static capability
note when TwoD is enabled. Missing-source/native-render warnings remain visible above the canvas
with Console guidance. Warning counts/severity, rendering, alpha-aware picking,
authoring/input permissions and existing native stability oracles remain unchanged. No public
API, module graph, production linkage boundary, process or renderer behavior changes.

The existing Scene-tool and source-preview tests pass **2/2 in 1.75s**. The Scene-tool case runs
actual ImGui controls at 1x/2x and checks the 240-wide dock's action bounds, tool/settings/help
availability, focus/modal/gesture guards and authoring/history preservation. This is preliminary
coverage; it does not replace the complete Linux gate or claim physical native DPI acceptance.

A supervised actual X11 Editor capture passes **58.34s** across three saved read-only fixtures:
healthy 620-wide Scene, 240-wide Scene and a fixture whose Atlas file is absent before launch.
Healthy/narrow Scenes show two real source ranges and a shared Atlas; actual rendered help contains
the cutout guidance. After closing help and moving away from its icon, each complete canvas restores
byte-for-byte with unchanged viewport bounds. All authored fixture hashes remain unchanged, all
three Editors exit normally, Vulkan validation is clean and the local process supervisor reports
original exit zero with no leftover descendants or cleanup survivors. Actual X11 captures are 1x;
the existing separate ImGui interaction case supplies the 1x/2x coverage.

![Healthy Scene without routine text](Scene-Sprite-Guidance/healthy.png)

![Existing information popup with preview guidance](Scene-Sprite-Guidance/help.png)

![Information action remains usable in a narrow Scene](Scene-Sprite-Guidance/narrow-help.png)

![Actual missing-source warning remains visible](Scene-Sprite-Guidance/missing-warning.png)

The first private capture remains **failed (11.29s)** in a 28-file checksum archive. Its pixel
comparison kept the pointer over the information icon after closing the popup; no original
post-close image was saved. A same-source follow-up explicitly captures the resulting navigation
hover tooltip covering the canvas, then observes exact restoration with a neutral pointer in both
widths. Only the external capture observer changed: no product, existing fixture, assertion or
180s observer limit changed. The first scope preserved exit 1 with no descendants. Failure and
follow-up evidence remain separate in the [machine-readable receipt](Scene-Sprite-Guidance-Linux.json).

The initial thirteen implementation/compatibility inputs remain unchanged. The current cohort also
freezes the native failure-evidence fixture/wrapper, three CLI containment files, source-workflow
failure retention, six private native evidence/caller inputs and original Showcase comparison
failure retention, for twenty-six inputs; inventory remains **571**.
The current fresh complete Linux gate passes **571/571 in 6863.80s**, zero failures/skips or
per-case retries. The five prior failed cohorts remain historical evidence; their causes are unclassified.
The fifth complete Linux configure/build/unfiltered CTest gate is terminal **570/571 in 6681.97s**,
exit 8, with no skips or per-case retries. Its single Showcase failure prevents qualification.

During the first complete cohort, unchanged `editor.play_twod_native` failed at **7.00s** on
its strict Sprite/UI red-pixel / outside-viewport predicate. That cohort cannot qualify this
change, even if remaining cases pass. The original test saves pixels only on success; original
launch/log/source/CTest artifacts are retained, but failure RGB/cycle/timing are unavailable.
The failed path calls `DrawProductShell(shell)` without a Scene document, so the changed Scene
help is not drawn; `Apps/Editor/main.cpp` is not linked into this test. Root cause remains
unclassified. Independent `nexora-gu7.38.14` initially prepared an external bounded observer of the
last actual XImage and phase timings, retaining all 32 cycles and the original 5s/30s/45s clocks.
No diagnostic or competing native/compiler workload ran before that full gate ended.

The first full gate is terminal **570/571 in 6739.54s** (exit 8), with no skips or per-case retries.
Its 1,270-file checksum archive retains the full logs/JUnit, source and native artifacts plus binary
hashes. Scene Sprite passes in that cohort, as do 33 successful SDK replacements / seven rejections,
70 reimports with preserved half-frame clock / last-good assets, and five interleaved replacements /
13 publications. These passes do not qualify the complete change after the pixel failure.

The first external observer failed to load its shared library because its extracted Ninja RPATH
retained shell escaping; it never entered the pixel test. That attempt is retained separately. A
byte-identical observer with only corrected RPATH passes all 32 cycles. The first actual readback
is black, then red within 1.014s; that is not a reproduction of the original 7.00s failure or proof
of a repair. The observed black image is an intermediate mismatch in a passing diagnostic, not the
missing original failure image. `nexora-gu7.38.14` remains open and unclassified.

Independent child `nexora-gu7.38.14.1` adds bounded failure-only artifact publication to the actual
native fixture. It keeps one unmatched XImage, records actual cycle/RGB/phase timings and writes
only after the original failure unwinds. A publication error remains secondary to exit 1. The
wrapper clears `scene.failure.json` / `scene.failure.ppm` before every launch. All original 32
cycles, 5s frame / 30s wrapper / 45s CTest clocks, sample coordinates, red/outside predicates,
success output, real module lifecycle and authoring/texture retirement assertions remain intact.

The changed native/services cases pass **2/2 in 2.03s**. A separate controlled negative uses a real
opaque X11 window over the unmodified test window: the actual pixel predicate fails with original
exit 1 and no leaked descendants. Its retained 640x480 pixels match both report RGB probes; cycle
0 has one sample at 7.214s, with UI phase maximum 7.085s. The original 5s deadline is unchanged:
a blocking phase may return after the deadline, and the original loop then fails. This deliberate
occlusion is not the unexplained original failure and cannot accept stability. Its 11-file archive
preserves the original negative output before a **2.81s** healthy real native launch proves the
wrapper removes stale failure files, exits 0 and leaves no descendants. A fresh complete gate on
the combined nineteen-input source set is required before delivery; these are preliminary checks.

The second complete cohort is terminal **566/571 in 6568.89s**, exit 8, with five failures and
no skips or per-case retries. Its 1,482-file checksum archive cannot qualify this change. CLI drivers
`editor.linux_game_animation_build` and `editor.linux_game_source_services` exceed their original
90s child limit at **90.54s / 91.62s**, before native pixel acceptance. Separate 52-file archives
retain each first failure. A seven-file follow-up preserves authored Scene files and records private
compiler ELF outputs timestamped beyond the 90s parent deadline (107.75–195.84s after fixture start),
without any post-failure build or retry launched by this agent. The later first-failure process
snapshot found no matching live children; it does not prove that no earlier compiler outlived its
parent. The initial timeout cause remains unclassified under `nexora-gu7.38.15`. Its independent
child `.15.1` now reuses existing descendant supervision for these CLI cases and preserves raw
partial stdout/stderr on timeout. This was applied only after the complete cohort was archived and
original-source diagnostics ended. GUI Build Console claims remain separate.

The same cohort also fails `editor.linux_prefab_instance_source_apply` at **16.90s** because the
original 15s search does not observe a visible Editor window. It has not reached source Apply,
Cancel, exact publication or read-only assertions. A separate 125-file checksum archive retains
the entire scratch fixture, raw output, Core logs, Mesa cache and source/configuration. Logs show
graphical-session start and saved-Scene open, but no original X11 tree, process exit snapshot or
stack trace was retained. `nexora-gu7.38.16` tracks this independently of claimed Prefab rebase/input
work. Its isolated original-source diagnostic passes in **10.38s**, without reproducing the failure
or executing its failure-only snapshot. No startup/shader/crash cause or authoring-conservation pass
is inferred from the original failure artifacts.

The second cohort also fails native source reimport at **196.48s** when actual `xdotool keyup
Control_L` exceeds its original 3s limit (27-file archive), and interleaved source operations at
**117.00s** when the original 90s SDK phase-zero wait ends with module absent / background compilation
pending (22-file archive). The existing interleaved supervisor reclaims six owned descendants with
zero survivors. A separate 32-file original compiler snapshot preserves its module ELF, with no
entry/script test executable present at that snapshot. No common cause or bypass of SDK tests is
inferred. Reimport is tracked under `nexora-gu7.38.17`; final 70-publication/clock/last-good acceptance
did not complete in that failed cohort. Its Editor output streams are files, not parent pipes.

After the second full cohort was archived, strictly sequential nonqualifying diagnostics pass:
CLI **40.88s** (actual CLI return 29.02s), Prefab **10.38s**, reimport **421.27s** (70 publications,
half-frame clock / last-good assets), and interleaved **349.63s**. All use the original 3s/15s/90s and
whole-case limits, source/pixel/lifecycle assertions, with no injected native outcomes or acceptance
of late results. Each supervisor exits zero without descendants. These passes do not repair or
accept the preceding failed full cohort; diagnostic parents `.14`, `.15`, `.16` and `.17` stay open.

The CLI containment change preserves all three original inner argv vectors, serial scheduling,
working directories and 150/150/240s case limits; a fresh 571-case inventory confirms the other
568 commands are unchanged. Existing process-scope integration passes **1/1 in 3.92s**. Actual CLI
cases pass **3/3 in 157.08s**, all original exits zero and no leftover descendants / cleanup survivors.
The shared helper keeps its original 90s child limit and retains partial raw stdout/stderr bytes.
This independently fixes fixture containment; it does not explain the initial compilation latency.

Independent `nexora-gu7.38.17.1` fixes unconditional deletion of source-workflow inputs on failure:
the receipt now owns the error and Editor exit state before cleanup, and records the retained
scratch root. Successful cleanup, all commands, predicates, phases/publication counts and clocks
are unchanged. A **16.14s** controlled negative intentionally invokes the actual Editor's help mode:
the Editor exits zero, the unchanged GUI fixture fails its 15s window search and exits 1, preserving
inputs/error context with no descendants. Its 63-file archive is solely an error-path check, not
native acceptance. The normal actual source-services case passes **1/1 in 68.80s**, with successful scratch cleanup,
no failure fields and a clean original-zero process scope. The fresh complete nineteen-input gate
remains required before delivery.

The third nineteen-input cohort is terminal **570/571 in 6949.84s**, exit 8, with no skips or
per-case retries. Its sole failure is `showcase.linux_vulkan_interaction` at **76.93s**: the courtyard motion image
does not change within the original five-second comparison deadline. The activated, paused and
last running images have identical 1280x720 RGB pixels. Successful X11 command exits do not prove
application consumption or presentation progress. The original 66-file fixture archive and four
Core diagnostic files are retained with checksums; the crash-reporter entries explicitly describe
demonstration captures. The complete failed cohort is retained in a **1340-file** checksum archive.
The cause remains unclassified under `nexora-gu7.38.18`; this cohort does not qualify delivery.

After that archive completed, one external nonqualifying observer invokes the unchanged real
Showcase fixture with its original comparisons, five-second motion bound and 180s whole-case bound.
It passes in **87.83s**, including motion/replay and resize, without triggering the failure-only
process/thread observer. The supervisor preserves original exit zero with no descendants or cleanup
survivors. Its **80-file** checksum archive is diagnostic evidence only: isolated success does not
explain or repair the spontaneous failure. A fresh complete gate remains required.

The fourth nineteen-input cohort is terminal **565/571 in 6112.33s**, exit 8, with no skips or
per-case retries. It is retained in a **5550-file** checksum archive and does not qualify delivery. Its Showcase
case passes **85.02s**, but native Play soak fails **20.77s** at cycle 6 on the original shared
three-second captured-motion deadline. The module records actual `dx=40, dy=-20` delivery; Game
before/last pixels and pixel-phase completion times were not retained. The existing retained RGB
pair measures only the authoring Scene and is unchanged, so it cannot classify the Game failure.
`nexora-gu7.38.19` preserves this distinction and all 32-cycle, input, pixel and timing assertions.
The separate Prefab isolation case fails **17.77s** in its original 15s startup window search,
before Prefab actions. Its process state/window tree was not observed; no common cause with the
earlier source-Apply startup is proven. Both actual soak roots and the complete Prefab scratch,
logs, drivers and inventory are retained in a verified **141-file** first-failure archive.
All diagnostic causes and the six implementation leaves remain open.

The fourth cohort also records `editor.linux_native_play_mesh_assets` at **23.37s**: its writable
mesh/Play phase finishes, but the second, read-only process fails the original 15s visible-window
search before read-only assertions. Its real project/state, module, driver and logs are retained
in a separate **31-file** checksum archive. `.38.16` now tracks these distinct startup observations;
a common cause remains unproven. None of these partial phases qualify complete acceptance.

Three native source workflows also fail in that fourth cohort. Reload fails **1606.55s** while
waiting for fixture code/reload 24 under its original 90s bound: codes 0 through 23 are observed,
and SDK source 33 remains at compile stage 4. Initial reimport fails **149.17s** before SDK phase 0,
so it does not complete 70 publications. Interleaved fails **165.85s** at the first replacement;
its final logs contain admission/live code 1, but original deadline observation times are absent,
so this does not accept late results or complete 5 replacements/13 publications. Their actual
project inputs, errors and Editor exit-before-cleanup state are retained. The original native
supervisors reclaim **6/6/0** remaining descendants with zero survivors. Separate first-failure
archives contain **2012/1001/1011 files**, including identified compiler inputs. `.38.15` remains
an unclassified compile/admission investigation; `.38.17.1` retains failed inputs without changing
commands, predicates, cleanup ownership or deadlines.

After the complete failed archive, the unchanged real soak fixture with external bookkeeping
passes all 32 cycles in **88.87s**. Maximum accepted motion is **0.376s**, acquisition **0.177s** and
pixel readback **0.041s**, all within the original three-second bound; no failing Game pixels are
produced in that pass. An external Prefab startup observer passes the original fixture in **49.34s**
without triggering its failure-only observation. Their **16/14-file** checksum archives are
nonqualifying diagnostics, not reproduction or remediation. Startup, captured motion and SDK
timing causes remain open; no fifth full repeat is inferred to be a fix.

Independent `.38.19.1` now keeps only the current cycle's actual Game baseline and last pixel
probe, plus acquisition/provider/probe timestamps and maximum readback time. The existing shared
three-second clock, comparison and 32-cycle actions remain unchanged; authoring Scene samples
remain separate. `.38.16.1` adds a best-effort callback only after the original 15s window search
fails in Prefab isolation, source Apply and both writable/read-only native Game launches. It records
bounded owning process/descendant/thread/pipe context and a read-only isolated X11 window tree.
X11 collection runs in a child capped at one second; errors cannot change the original failure.
Source-workflow failures also capture the same pre-cleanup process context. The private collector
checks PID/start time/UID and never signals, consumes pipe output or accepts a late window.

The actual five related native cases pass **5/5 in 228.11s**: 32-cycle soak **87.75s**, Prefab
isolation **48.68s**, mesh Game **11.21s**, source Apply **11.05s**, source services **69.39s**.
Two actual Editor-help startup negatives preserve the original error/exit after **15.20s / 15.01s**,
including a real evidence-publication I/O failure. A real worker-thread-spawned detached child is
observed by the process collector while an unrelated sibling is excluded.

A visual-only, input-transparent X11 window then covers only the actual Game sampling region.
The original fixture fails at cycle 1 on its original three-second pixel deadline, preserving
`Captured motion did not change native Game pixels` and exit 1. It retains two actual 10,800-byte
Game samples, 56 probes and unchanged authoring Scene samples; both process scopes leave no
survivors. This deliberate negative is evidence-path verification, not stability qualification.
Two earlier control attempts remain separate: the first cannot read this environment's `/proc`
children file and applies no fault (the actual 32-cycle fixture passes); the second opaque window
also intercepts pointer input and fails the original seed-frame check. Only the external control
changes; no product, fixture assertion, original action or timing limit changes.

The twenty-five-input configure/build/unfiltered gate ends **570/571 in 6681.97s**, exit 8.
All six implementation leaves remain open and unqualified; no commit or PR is created. The four preceding failed full cohorts and all negative attempts
remain retained independently; diagnostic parents and target-host acceptance remain unfinished.

The fifth, twenty-five-input cohort is terminal **570/571 in 6681.97s**, exit 8, with no skips or
per-case retries. Its sole failure is unchanged Showcase interaction at
**61.87s**: `courtyard-refraction-restored.png` does not exactly match its reference within the
original five-second deadline. Its final actual 1280x720 RGB equals the refraction-off image and
differs from the reference in **8,168 pixels**. Both original F8 commands return zero, which does
not prove native consumption or presentation. A verified **51-file** first-failure archive and
four original Core logs are retained; CrashReporter entries explicitly say demonstration capture.
All 571 tests finish; the verified **1361-file** whole-cohort checksum archive cannot qualify delivery. `.38.18`
tracks this distinct effect-restoration observation alongside the earlier motion failure without
assuming a common cause. External consumed-key/state/frame-phase and failed-comparison observation
copies remain uncompiled/unexecuted at terminal archival. The guarded external diagnostic can now
run only against the verified unchanged source/binary bindings.
All six implementation leaves remain pending; no assertion or deadline change is made.


In this terminal fifth cohort, the original SDK reload case passes **1777.73s**: exact codes /
accepted counts 0..33 and Runtime generations 1..34, 33 replacements / 34 live observations,
seven rejections, five native phases, advancing ticks and unchanged scene/entity/pool identities.
Valid retired DLL finalizers 0..32 each execute once; obsolete results are discarded and Stop
cancels compilation. Reimport passes **380.60s** with 70 publications, preserved half-frame clock
and last-good corrupt/missing sources. Interleaved passes **340.41s** with five replacements,
13 publications, continuing old-module ticks, unchanged identities and independent source/pool/3D
pixels. All three original process scopes exit zero without leftover descendants or cleanup
survivors; successful scratch cleanup and absence of failure fields are verified. These are
individual normal-path passes within a failed full cohort, not root-cause repairs or qualification.

After the fifth archive, the external Showcase observation copy first fails a later plugin probe:
its relocated executable lacks the original sibling plugin. The refraction image restores exactly;
this is an independently retained **86-file harness-failure archive**, not the original pixel failure.
The same observer binary/source then receives byte-identical original post-build Zig/plugin siblings
and passes the complete original native case in **82.87s**, with original 5s comparisons / 180s cap
and clean inner/controller scopes. Its **92-file** archive records consumed refraction toggles and
maximum acquire/scene/graph spans of **0.260 / 0.201 / 1.287s** in that passing diagnostic only.
Neither original motion nor refraction failure is reproduced; their live process/sample timing
remains unavailable and the cause stays unclassified.

Independent `.38.18.1` now saves the existing failing reference/last RGB, original comparison
deadline and capture spans plus bounded owning process context before the real fixture's cleanup.
It performs no extra native read or input, retains one bounded pair only after the original failure,
and clears stale comparison files before launch. Existing native and handshake CTest
cases pass **2/2 in 80.33s**; the four existing handshake regressions also pass with Python optimization. A real input-transparent X11 cover triggers the original refraction
restoration error / exit1; 20 actual captures and two matching **2,764,800-byte** RGB files are
verified against the real PNGs and owning pre-cleanup process. A real report-publication I/O fault
also preserves the same primary failure/exit1 with 21 captures and matching retained RGB; all
controlled-negative scopes are clean. These controls are error-path evidence, not native stability.
A subsequent healthy original native case passes **84.92s** after starting with copied prior failure
artifacts; all four stale comparison files are removed and both scopes exit zero without descendants.
The seven supporting implementation leaves pass the fresh twenty-six-input complete Linux gate,
**571/571 in 6863.80s**; exact-head reviewed delivery remains required; historical investigations and physical gates remain open.

```bash
cmake --preset linux-development
cmake --build --preset linux-development
ctest --preset linux-development
```

This supporting Scene presentation slice does not close the parent shell/Editor milestones,
historical stability investigations, other actors' claims or physical-platform acceptance.
