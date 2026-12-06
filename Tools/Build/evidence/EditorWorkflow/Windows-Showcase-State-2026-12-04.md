# Windows Showcase state-export failure observation

The original [manual Build47378290770](https://github.com/jimlee1972/Nexora/actions/runs/47378290770),
source `1f57f188a29d62200c31920cff6fb7fb624a8979`, failed Windows shipping
[job145199554921](https://github.com/jimlee1972/Nexora/actions/runs/47378290770/job/145199554921)
in **Native Windows isolated-copy visual acceptance**. The original five-second reader rejected
a missing `showcase-lab.json`. Its request name and pre-cleanup process status were not retained,
so the underlying cause remains unclassified. Both original artifact uploads completed; original
ZIP payloads and images were not independently inspected here. This accepts no failed producer.

The validator now retains one in-memory export observation: public request name, request/read phase
and request/read-completion UTC timestamps. Only its failure handler emits the observation and
the process's pre-cleanup running/exited/unavailable state, plus an exit code when already exited.
Four snapshot strings are each capped at64 characters; unrelated fields and file contents are
excluded. Observation exceptions cannot replace the original acceptance failure. Success emits
no failure context, and the helper reads no file, posts no input, waits for nothing and mutates
no process.

The original reader, fresh-file deletion, `F3, X, F3` input order, five-second export deadline,
all predicates, screenshot/restoration checks and process cleanup are preserved. New controls
extend the existing `TestShowcaseStateExport.ps1` fixture, invoked by the existing manual Windows
Vulkan job. They cover live/exited/unavailable process observations, bounded fields, and the
unchanged successful consumer's exact input/evidence. Local checks do not run this compiled
fixture; hosted PowerShell parsing/fixture and full native acceptance remain pending.

The first hosted observer control at source `8e7f6029`/Build47395616316/
job145260817586 passed the original reader/consumer controls, then rejected the new unavailable
process observation. PowerShell can return null for a failing scripted getter, so truthiness
incorrectly labeled it running. The observer now requires a Boolean state and an actual Int32
exit code; null/missing observations stay unavailable and never become exit0. Original controls
are retained, with added null-state/missing-exit cases. The failed producer remains failed;
the Vulkan app was not started in that step. Hosted validation of this correction is pending.

[Structured record](Windows-Showcase-State-2026-12-04.json). Original worker, upload, ray, readiness
and native-close histories remain separate; rendered-image/nativeOS2x/physical/clean-host/full
parent gates remain open. Workflow6/9, Editor0/8 and TwoD9/11 are unchanged.
