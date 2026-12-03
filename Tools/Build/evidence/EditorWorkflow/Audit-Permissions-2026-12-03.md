# Read-only audit permissions and native reusable workflows (2026-12-03)

Status: ✅ **standalone manual audit verified at integrated main6401**; complete native/platform
CI at that source remains running. Task: `nexora-6t0.1.1`. No native acceptance or milestone is completed here.

## Integrated delivery and standalone verification

PR848 and other-owner PR849 were externally merged as `92ef6440` and `6401bd55`; this agent did
not perform those merges or infer that the earlier PR-head full Builds passed. Original repair
candidate1edaa Build47045249451 retains its four cloud provenance failures while native jobs continue.
PR849 fixes the exact two reviewed bilingual V2 roadmap snapshots. At its separate source1ff30a27,
the selected client27/27 twice and headless16/16 twice pass **86 required tests, zero skips** in
Build47045982090. Full24h/V2 and current-main full acceptance are separate.

✅ The new standalone **Editor Evidence Audit** entry actually passes
[run47047162372](https://github.com/jimlee1972/Nexora/actions/runs/47047162372), job144049690924, at
integrated main `6401bd554ea569140d8901dd1fe90d2825c70d4f`. Its eight parser tests pass and it reads
original e1 Build47017651752/jobs143951379867/143951379696 with validated identity. The original
608 passed/one font skip/one failure among610 and Editor299/299 remain unchanged; no native tests
are executed. This proves the standalone manual entry, not a replacement full CI gate.

The audit artifact15690209018 is1244381bytes, SHA256
`7ff39850031cc9c94f0919bd823d5c10e908e0a7351a24f48b9dce79be14ceed`, agreeing with GitHub's API.
Executor ZIP/image inspection remains unestablished. Fresh integrated-main full manual
[Build47047103906](https://github.com/jimlee1972/Nexora/actions/runs/47047103906) runs separately;
its actual final native/platform outcomes remain required. At this source the static12-entry
permission graph and60-file provenance both pass. All earlier failed results remain retained.

✅ The same main6401 full Build's four selected cloud profiles now pass **27+27+16+16=86** required
tests with zero skips, separately bound to source6401 and recipe7587ae14 in the receipt. Its
Editor/platform/full gate remains pending; the fullV2/continuous24h flags remain false.

## Additional native case reporting

Candidate task `nexora-6t0.1.2` adds only the registered `editor.linux_twod_asset_controls` and
`twod.cooked_product_native` names to concise audit selection. Existing full per-case records
remain unchanged. Eight parser checks pass; the retained real source291 six-case log now explicitly
selects its original controls pass78.02s without rerunning it or claiming current-source acceptance.
Actual source6401 records for both names and the candidate's final manual CI/delivery remain pending.

## Original integrated failure

After external merges of PR845/846/847, user-authorized manual
[Build47044020940](https://github.com/jimlee1972/Nexora/actions/runs/47044020940) at main
`9e893c717ea8c24820e87e62aebc6422bd4e6f66` ends `startup_failure`: **zero jobs, zero check runs**.
The actual GitHub run page reports:

```text
cloud-integration.yml (Line: 116, Col: 3): Error calling workflow
twod-native-diagnostics.yml. The nested job 'evidence-audit' is requesting
'actions: read', but is only allowed 'actions: none'.
```

Build calls cloud-integration with contents-read permission; that workflow also references the
native diagnostics workflow. The latter's audit job requests Actions-read access. GitHub validates
the nested job even when its condition is false. The successful earlier direct audit runs958/e38
did not exercise this permission ceiling. This is a workflow integration failure introduced by
the combined audit entry, not a native-test failure or evidence of a product regression.

## Repair and retained behavior

The **Editor Evidence Audit** entry is standalone, manual-only and exposes no `workflow_call`.
It owns its job-scoped contents-read/Actions-read grant and retains the same audit commands,
source/run/job validation, original logs, hashes, redaction and artifact upload. It runs no native
tests and cannot replace original failed conclusions or a full merge gate. At integrated main6401,
the native diagnostics workflow is byte-identical to native-tested source291: its six Linux/two Windows cases, compiler
probe, inputs, deadlines, containment and uploads remain unchanged. Build/cloud/native caller
grants are not broadened. No runtime, original fixture or test oracle changes.

The subsequent candidate [Sprite feedback geometry port](Narrow-Sprite-Feedback-Linux.md) adds
one separate fixture mode and seventh Linux selection while preserving the prior six cases
and both Windows cases. ✅ Source18857030 now passes the new case1.21s with18 actual Linux
observations and all seven selected Linux cases; its two earlier focused failures remain recorded.
The source6401 byte comparison above does not certify the later candidate's full current-head CI.

Build's existing static preflight gains a pinned YAML parser and permission-chain regression.
The checker follows local reusable calls from manual entries even through skipped jobs. It
rejects permission expansion, a standalone callee and recursive calls. Direct manual job grants
remain valid. External reusable calls and repository-default token grants are outside its scope;
the checker is not a replacement for GitHub workflow validation or hosted native acceptance.

## Static evidence and remaining gates

✅ Seven static regression cases pass. The checker rejects **two paths in the actual original9e
workflow files**, including Build → cloud → native evidence-audit. All **12 repaired manual entry
graphs** pass. The standalone audit job body matches the original successful direct-audit job
after removing only its old selection condition. Native workflow bytes equal source291 exactly.
The existing audit parser8/8 and documentation routing16/16 pass; the YAML parser is pinned6.0.3.
No local native/configure/build/CTest/packaging command is run.

The [machine receipt](Audit-Permissions-2026-12-03.json) retains the original failure and static
source bindings. Complete integrated-source full Build, native/cloud outcomes and any subsequent
own-PR CI/review/delivery gates remain pending. Previous e1 cooked-product3.61s
failure and all older cohorts remain original failures. External merges are delivery evidence
only; no successful full CI at those earlier PR heads is inferred. Existing artifact-inspection,
native2x/physical, complete ED-WF-05/08/09 and milestone gates remain open.
