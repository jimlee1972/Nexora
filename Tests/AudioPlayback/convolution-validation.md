# Prepared partitioned convolution validation

Manual native acceptance is pending. No local native configure/build/CTest executed.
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
metadata digests and actual SDK identities require independent verification before acceptance.

This proves bounded CPU samples and lifetime/control semantics, not realtime performance/physical
quality or a complete reverb authoring/IR asset system. No local native binaries or fixtures run.
