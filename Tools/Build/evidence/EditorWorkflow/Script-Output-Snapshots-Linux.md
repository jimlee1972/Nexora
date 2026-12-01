# ✅ SDK compiler output snapshots — Linux qualification

Task: `nexora-gu7.14.5`. Baseline: main `bb9cfaa2` (PR #816).

The preceding full native SDK reload run passed its original acceptance, but the same Editor
Core log contains 145 `Script Build` rows and 22 consecutive equal-message pairs. Lines 8 and 9
repeat the exact compiler result. `GameScriptCompiler` intentionally retains its last output
when a later phase supplies no text; the native owner previously published that snapshot again.
This is a Console projection issue, not evidence that any historical timing cause was repaired.

The private owner-thread adapter remembers one owning output snapshot (16 KiB maximum) and its
project/Play/source context. Only consecutive equal snapshots in that context are suppressed.
Changed bytes and new contexts still reach the original Core async Info route and Runtime
Console. Empty, detached, foreign, malformed, over-budget or regressed observations cannot erase
an accepted identity. Core rejection consumes one attempt without retry; existing Core loss and
structured diagnostic/truncation accounting remain authoritative. Duplicate observations are
not lost producer bytes or records. No worker, watcher, compiler, reload, authoring, native input,
module graph or linkage behavior changes.

Regression checks use the actual compiler's phase inheritance and the real Core-to-Runtime
ingress, plus ownership, changed-back bytes, source/Play/project resets, exact UTF-8 bounds and
disabled-producer rejection counts. Existing native SDK Error/location/Info/Stop/read-only
checks and a fresh complete Linux configure/build/unfiltered CTest gate remain required.

Fresh Linux configure/build/unfiltered CTest passes **571/571 in 6273.44s**, zero failures/skips
or per-case retries. Final-head review and guarded delivery remain required. This supporting leaf does not close parent
Console completion, diagnostic investigations, other actors' claims or physical-host acceptance.

The fresh native SDK case completes 33 replacements, seven rejected candidates and five phases,
with obsolete-result discard, Stop cancellation and successful scratch cleanup. Its complete owning
Core log retains **123 Script Build records and 0 equal adjacent-message pairs**. This is
supplementary log observation without per-record source-context binding; the real compiler/ingress
regressions establish the context identity behavior. No historical timing cause is declared fixed.
