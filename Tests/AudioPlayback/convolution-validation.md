# Prepared partitioned convolution validation

Selected Linux CPU reference accepted ✅ at `e4f6d62741d1df7edd491f0231cc2fb43d8865c9` in
[manual Action 47473740614](https://github.com/jimlee1972/Nexora/actions/runs/47473740614):346 required executions, zero selected skips/failures/errors.
Both130-case clients executed convolution signal/limits/runtime and all previous regressions;
both43-case headless profiles checked optional stripping. Four ZIP metadata digests, source/recipe/
JUnit/SDK/proof identities and53 selected hashes were independently verified, including12 convolution
inputs and nine actual five-source/no-reverse/stripping graphs. [PR949](https://github.com/jimlee1972/Nexora/pull/949)
merged as `50dac46130a83e3dfdb35c41a970e01561d66765` with identical tested tree. The [source-bound receipt](../Hardening/audio-convolution-native-acceptance-2026-12-05.json)
retains original successful jobs and source hashes. No local native configure/build/CTest executed.
The recipe retains340 previous required executions and adds three convolution cases in both client
link modes:346 total (130 per client,43 per headless linkage).

- Signal: independent scalar FIR at1/63/64/65/127/128/129/257 taps with mono/independent stereo,
  arbitrary partitions and exact chain/DAG/reset parity.1024 actual graph calls use an independent
  history oracle and C++ allocation probes. Shared diamond fanout executes once; caller IR edits do
  not change prepared copies. Dry intervals retain tail history for typed wet step/ramp/cancel/reset.
- Limits: malformed empty/channel/partial/rate/wet/nonfinite/coefficient/oversized metadata, zero/
  absolute/aggregate budgets, full65536 stereo impulse replay through the final tap, exact8390784
  payload and one-byte-short refusal,4096-frame processing, late nonfinite input/history refusal,
  and DelayWet versus ConvolutionWet kind checks.
- Runtime: actual PCM zero-latency response, source completion/reference release with continued
  tails, invalid replacement preservation, consumed failed wet write and correctly phased later
  echo on reopen, complete reset, actual Timeline-to-graph wet samples and clear-owned stats.

Nine actual optional/no-reverse/stripping graphs require five owning sources. All current previous
DSP/Timeline/spatial markers follow the new source count; historical accepted receipts retain their
original counts. `audio_convolution` records12 input hashes including private FFT source/header;
the accepted union is53 selected hashes. Source/recipe/JUnit-no-skip, raw proof markers, four ZIP
metadata digests and actual SDK identities were independently verified for this source.

This proves bounded CPU samples and lifetime/control semantics, not realtime performance/physical
quality or a complete reverb authoring/IR asset system. No local native binaries or fixtures run.
