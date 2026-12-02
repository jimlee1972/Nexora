# ED-WF-05 → ED-WF-08 → ED-WF-09: Cloud reload failure (2026-12-02)

**Not accepted.** Original Linux Development configure/build pass; unfiltered CTest exits **8**,
with **570/571 passed in 6623.28s**, zero skips or per-case retries. The only failed case is
`editor.linux_packaged_source_reload`: replacement **28** misses its unchanged **90s** publication/
first-Update wait, ending the case at **1892.34s** after **27** valid replacements and six initial
expected rejections. The planned final rejection, complete 33/finalizer and Stop-cancellation checks
are not reached. Partial progress does not accept the failed case or ED-WF-05/08/09.

Validation source is main `b6521e519e1eef29ccf499baf0ea7db5060f0df4` plus the explicitly unpublished
55-hash Atlas/Clip/capture/diagnostic overlay on `feat/editor-atlas-diagnostics`. This documentation
starts from later main `536cdbb7`; it does not certify that clean main or deliver the failed overlay.
Exact source/overlay hashes, commands, configuration, original reports, receipts and scopes are in
the [machine-readable record](ED-WF-05-08-09-Cloud-ReloadFailure-2026-12-02.json).

| Order | Actual source55 Cloud scope | Result |
| --- | --- | --- |
| ED-WF-05 | Complete 33 native SDK replacements/seven rejects/cleanup sequence | **Failed; 27 replacements and six initial rejects are partial** |
| ED-WF-08 | Configured SDK five source/animation/pool phases, saved settings and unchanged authoring | ✅ Complete case passes |
| ED-WF-08 | 70 Atlas/source publications, half-frame clock, corrupt/missing last-good retention, SDK Build and saved reopen | ✅ Complete case passes |
| ED-WF-08 | Five actual replacements interleaved with 13 publications, old ticks, identities and independent source/pool/3D pixels | ✅ Complete case passes |
| ED-WF-09 | Graphical Clip selection/Save/read-only reopen, SceneOnly/SDK Build, deleted source and Unicode-relocated no-argument native Player | ✅ Complete case passes |
| ED-WF-09 | Full unfiltered Development gate | **Failed** |
| ED-WF-09 | New Shipping/TwoD-OFF/Windows ZIP/macOS/physical or clean-host evidence for this overlay | **Not run** |

Native Atlas/Clip, same-project Sprite and source-edit/read-only cases pass
**53.21s / 199.95s / 77.93s**. Source editing retains its original 150s limit and
four complete RGB captures. Actual 1x/2x widgets pass 2.29s;
the unchanged supplemental controls probe passes ten captures and unchanged authored hashes.
These are scoped results for an unpublished implementation, not a release qualification.

The post-failure snapshot retains an alive Editor and owned CMake/Ninja/Zig-test chain; the compile/
test pipeline is still pending. That locates the observed stage but does not establish a root cause,
deadlock or resource-limit finding. The scope keeps original exit 1 with zero leftovers/survivors.
The full original cohort is retained as **2653 payloads**, manifest SHA-256
`72f9cd793f48b4e75f750ac1edae12ac70c57756d58fda77a16927e23e6361bb`. The first failure retains **1163 payloads**, including the actual
pending compiler root, project, source55, native logs and process snapshot, manifest SHA-256
`6c53ec25e87c5e31a0e0686c2595ef2bfcd56e053674dee75991834a846ed5d2`. A collector mistakenly referenced a previous cohort's
targeted-evidence directory; its error/partial archive are preserved, and archival was completed
without repeating any test or changing repository source.

Earlier [source50 evidence](ED-WF-05-08-09-Cloud-2026-12-02.md) retains its own 33-reload pass and
failed 150.66s source-editing case. Source54's seven-failure cohort is also retained. Later passing
cases do not repair those historical causes; SDK timing and the original source/scope/startup/input
investigations stay unclassified. Existing owners, including the ED-WF-05 coordinator and strict
standalone ED-WF-08 work, remain unchanged.

Actual GUI close/project-switch during pending compilation and the additional GUI fault/work
scenarios listed in the receipt remain unestablished. No new TwoD-OFF/Full native Shipping profile
ran for source55; earlier Minimal Shipping and PR821 profile evidence retain their own source and
scope. Windows ZIP extraction/native Windows, macOS, physical GPU and independent clean-host
acceptance are not run here. ED-WF-05/08/09 stay unaccepted; workflow **6/9**, graphical Editor
**0/8** and TwoD **9/11** remain unchanged. Routine CI stays manual-only.
