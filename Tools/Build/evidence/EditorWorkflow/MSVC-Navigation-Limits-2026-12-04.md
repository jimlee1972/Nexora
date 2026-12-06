# Exported navigation limits: Windows compile observation

Original source `8a6e79842aa3b584f7d61a7d4a0592c4d63b4041`,
[manual Build47340060855](https://github.com/jimlee1972/Nexora/actions/runs/47340060855), attempt1,
Windows mimalloc job145065621334 fails before CTest. MSVC14.52.37025 reports C2487 for
`MaximumQueries` in `NavMeshCharacterNavigation.h:34`, the second declarator in the exported
class's `static constexpr std::size_t MaximumAgents = 64, MaximumQueries = 64;` declaration.

The repair splits that declaration into two `static constexpr std::size_t` declarations.
Both names, both64 values, public scope and the existing class export annotation remain
unchanged. There is no explicit extra member export annotation to remove. Rejoining only
the declarations restores the original header bytes. Per-update query budgets, retained-ticket
limits, ownership, cancellation, interfaces and compiler warning policy remain unchanged.

New-source Windows DLL compilation and complete native acceptance remain pending. The preceding
NavNodeId expectation fix is also not Windows-native-qualified: this earlier build failure
prevents the regular registry from running. Original9c9 C4389 and8a6e C2487 runs/logs stay
preserved without rerun or cancellation. Earlier85fa/920 worker causes remain independent and
unclassified; no physical/nativeOS2x/image/clean-host or full parent acceptance is inferred.
See the [source-bound observation](MSVC-Navigation-Limits-2026-12-04.json).
