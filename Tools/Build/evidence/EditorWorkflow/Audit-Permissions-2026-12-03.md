# Read-only audit permissions and native reusable workflows (2026-12-03)

Status: ✅ **main6401 full Build and corrected read-only collection verified**; final own PR-head
CI remains separate. Task: `nexora-6t0.1.1`. No ED-WF parent or milestone is completed here.

## Integrated delivery and standalone verification

PR848 and other-owner PR849 were externally merged as `92ef6440` and `6401bd55`; this agent did
not perform those merges or infer that the earlier PR-head full Builds passed. Original repair
candidate1edaa Build47045249451 has now completed with its four cloud provenance failures retained.
PR849 fixes the exact two reviewed bilingual V2 roadmap snapshots. At its separate source1ff30a27,
the selected client27/27 twice and headless16/16 twice pass **86 required tests, zero skips** in
Build47045982090. Full24h/V2 and current-main full acceptance are separate.

✅ That exact dependency source1ff Build has now completed successfully: Linux desktop611 passed/
one font skip/612 and dedicated Editor300/300, verified by read-only audit47062082460.
It explicitly reports cooked-product4.44s and native controls78.28s/84.38s. The
[ordered source-bound receipt](ED-WF-05-08-09-Hosted-2026-12-03.md) retains the original records,
sources and unchanged fixture comparison. These later passes do not classify the original e1
failure or certify the integrated-main6401/final-candidate full gate.

✅ The new standalone **Editor Evidence Audit** entry actually passes
[run47047162372](https://github.com/jimlee1972/Nexora/actions/runs/47047162372), job144049690924, at
integrated main `6401bd554ea569140d8901dd1fe90d2825c70d4f`. Its eight parser tests pass and it reads
original e1 Build47017651752/jobs143951379867/143951379696 with validated identity. The original
608 passed/one font skip/one failure among610 and Editor299/299 remain unchanged; no native tests
are executed. This proves the standalone manual entry, not a replacement full CI gate.

The audit artifact15690209018 is1244381bytes, SHA256
`7ff39850031cc9c94f0919bd823d5c10e908e0a7351a24f48b9dce79be14ceed`, agreeing with GitHub's API.
Executor ZIP/image inspection remains unestablished. Fresh integrated-main full manual
[Build47047103906](https://github.com/jimlee1972/Nexora/actions/runs/47047103906) has since completed
successfully:23 successful jobs and one expected optional diagnostics skip. At this source the static12-entry
permission graph and60-file provenance both pass. All earlier failed results remain retained.

✅ The same main6401 full Build's four selected cloud profiles now pass **27+27+16+16=86** required
tests with zero skips, separately bound to source6401 and recipe7587ae14 in the receipt. Its
Linux desktop passes611/one font skip/612 and dedicated Editor300/300; macOS/Windows desktop
also succeed. The fullV2/continuous24h flags remain false; final own PR-head CI stays separate.

## Additional native case reporting

Candidate task `nexora-6t0.1.2` adds only the registered `editor.linux_twod_asset_controls` and
`twod.cooked_product_native` names to concise audit selection. Existing full per-case records
remain unchanged. Eight parser checks pass; the retained real source291 six-case log now explicitly
selects its original controls pass78.02s without rerunning it or claiming current-source acceptance.
Actual source6401 records now show cooked-product4.99s and controls92.10s/93.06s passing.
The candidate's final current-head manual CI/review/delivery remain pending.

✅ The updated helper is now exercised by hosted read-only
[audit47061395060](https://github.com/jimlee1972/Nexora/actions/runs/47061395060), job144097509931,
collector `cca59661974749f527c7cf1aeeff80f66edb3176`. Its eight parser checks pass. It reads the
original source18857030 focused run47059113015 and reports feedback1.21s and native controls78.31s
as passed, preserving the complete Linux7/7 and Windows2/2 registries and original process receipt.
It executes no native tests. Source6401 records are subsequently verified by the corrected audit
below. The machine receipt records collector and original sources separately, original
downloaded-byte log hashes separately from executor connector-decoded log hashes, and artifact
15696843945 (90223bytes, SHA256 `3cc645a3b387a340c650f526ed834997a5bbfa27d2a1d08622ffed2e4235a891`).
The upload digest agrees with the API; ZIP/image inspection and full current-head CI remain separate.

## Raw-log CLI compatibility: retained collector failure

Task `nexora-6t0.1.3` records actual failed audit47062827095/job144102290000 at collectorcca59661.
The original main6401 Editor job144052306492 itself succeeds. The job-log API reader rejects
terminal control sequences and explicitly requests `--allow-escape-sequences`; the fallback
reports the original whole run still in progress. Eight parser checks pass, but no source6401
case results are accepted from this failed collector. Its521-byte diagnostic artifact15697653184
has SHA256 `225d7f9a203593077406679ec832251234fb856a6075e2636871d2e6fc0ebad2`, matching the API.
The original collector failure remains failed.

The correction retries only that precise CLI rejection, writing raw bytes with the requested
flag to its owned file. The initial rejection remains in `download_errors`, even after success.
Older CLIs use the original path; unrelated API/auth failures still use the original fallback
and cannot become successful. Identity checks, log hashing, parsing, redaction and original
native conclusions remain unchanged. Ten static tests pass, including legacy/new CLI behavior,
byte-exact control-sequence retention, mixed pass/skip/failure records and JSON-only console
output.

✅ Corrected [audit47064388741](https://github.com/jimlee1972/Nexora/actions/runs/47064388741),
job144107543671 at collectore4efa40d, passes all ten tests and reads both original main6401 Linux
jobs. Both actually exercise the CLI opt-in path: each retains the initial rejection in
`download_errors`, followed by a complete successful raw download. Linux611/one font skip/612
and Editor300/300 remain unchanged, with all10/11 process receipts at0/0/0/0. The
[ordered receipt](ED-WF-05-08-09-Hosted-2026-12-03.md) records exact SDK/reimport/interleaved,
controls and cooked-product timings. No native tests are executed by this collector.
Artifact15698746934 is1119660bytes, SHA256
`70a0e8ae893eeca076c27bcd0ed940030ebacc4b5a786eb44c133d698ca00d5b`, agreeing with API/upload.
The failed collector above remains failed. Final own PR-head full CI and image/native2x/physical
gates remain separate.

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
The original eight audit parser guards remain; the current ten tests and documentation routing16/16
pass. The YAML parser is pinned6.0.3.
No local native/configure/build/CTest/packaging command is run.

The [machine receipt](Audit-Permissions-2026-12-03.json) retains the original failure and static
source bindings. Integrated source6401 full Build/native/cloud scopes now pass; subsequent
own-PR current-head CI/review/delivery remain pending. Previous e1 cooked-product3.61s
failure and all older cohorts remain original failures. External merges are delivery evidence
only; source1ff/source6401 successes are bound to their actual runs. Existing artifact-inspection,
native2x/physical, complete ED-WF-05/08/09 and milestone gates remain open.

### ✅ Later source-bound diagnostic and Editor evidence

Source7e85dbcc manual diagnostics47079432532 passes Linux7/7 Editor cases plus unchanged
product1/1 (4.20s), and Windows2/2. Actual feedback18 rows pass0.84s and controls71.27s;
native process receipt0/0/0/0. Product observations now expose resize1 and entity_x0.7
matching the acknowledged SAVE with all900 presented frames,800×600 and SAVE/OPEN intact.
Original b17 dedicated Editor301/301 also passes, including feedback1.49s/controls93.22s;
its whole Build remains failed due the separate original product3.67s assertion. Source7e
read-only audit47083043732 passes ten tests and preserves those exact original conclusions.
✅ Full7e Build47079959707 succeeds:23 jobs/one expected optional skip; native2x/images/physical/full parents
stay unaccepted. See [the ordered source-bound evidence](ED-WF-05-08-09-Hosted-2026-12-03.md) and its JSON receipt for identities,
original hashes and separate scopes.
