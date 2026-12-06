# MSVC navigation-test integration failure

Original source `9c9b5b4dd61c0d5b8d5152ede317f5f3c55e7bb4`,
[manual Build47335208585](https://github.com/jimlee1972/Nexora/actions/runs/47335208585), attempt1,
Windows mimalloc job145048993372 fails compilation before CTest. MSVC14.52.37025 reports
C4389 signed/unsigned comparison in `std::optional` and C2220 because `/WX` remains enabled.
The instantiation points to `Tests/AI/NavMeshBlockerTests.cpp:112`: the new candidate-location
assertion compares `optional<NavNodeId>` against `int` expectations1026 and1025.

`NavNodeId` is `std::uint32_t`. The repair types those same two expectations as
`NavNodeId{1026}` and `NavNodeId{1025}`, matching the adjacent typed candidate array. Removing
only these wrappers leaves the original C++ tokens identical apart from formatting. Expected
IDs, geometry, ordering, optional semantics and every predicate remain unchanged. Compiler
warnings remain errors. No production implementation, build flags or worker/Editor inputs,
assertions, subprocess limits, lease, concurrency or retry budget changes.

New-source Windows compile and complete native qualification remain pending. The original failed
source/run/job/log remains preserved; it is never rerun or cancelled. This compile failure is
independent of the original85fa worker exit mismatch and920 macOS missing-field failure, whose
causes remain unclassified. No Editor parent, physical/nativeOS2x/image or clean-host acceptance
is inferred. See the [source-bound observation](MSVC-NavNode-2026-12-04.json).
