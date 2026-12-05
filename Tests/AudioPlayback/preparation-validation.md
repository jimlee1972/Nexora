# Core job DSP preparation validation

Manual native acceptance is pending. No local native configure/build/CTest executed.
Three added cases in both client link modes retain346 previous executions:352 total (133 per
client,43 per headless linkage). All previous convolution/spatial/Timeline/DSP regressions remain.

- Control: a real blocked Core worker makes request order deterministic. Older request becomes
  stale; latest copied IR prepares on an actual pool worker, without audio/callback consumption.
  Existing PCM continues until explicit allocation-free adoption, followed by real impulse/tail
  samples. Ready cancellation is idempotent; wrong-rate publication preserves both owners and
  retries the same result against a compatible owner. Receipts retain actual worker identity.
- Limits: shared Inspect/Create topology and exact convolution/delay/scratch parity without C++
  allocation; invalid bounds, full8 blocked slots, ninth refusal, cancelled resource charges until
  terminal, exact copied/prepared budgets and one-byte shortages, unknown IDs, invalid graph
  preservation, and actual worker/foreign-thread refusals.
- Runtime:1024 actual submit/wait/apply/PCM scalar cycles, bounded64 receipts, persistent voice
  references, stopped-pool refusal preserving Ready and ID/restart retry, consumed failed output
  and reopen, nonwaiting queued-owner destruction under a Core gate, continued pool use, empty/
  wrong-rate/wrong-audio-thread direct ownership-transfer refusal and subsequent valid adoption.

Nine actual optional/no-reverse/stripping graphs require six sources and an explicit Core target
edge. Existing audio markers use six sources; historical receipts retain their original source
counts. `audio_preparation` retains15 hashes, including scheduler/cancellation source identity and
module graph; accepted union60 hashes. Four ZIP digests/source/recipe/JUnit-no-skip/raw proof/SDK
identities require independent verification before acceptance. No private scheduler or SDK exists.

Metadata copy and status/adoption are owner control work; only preparation is submitted to Core.
Cancellation does not interrupt a running factory. This does not certify realtime scheduling,
physical/performance quality, full IR asset/room-send/HRTF or complete V2-M9.
