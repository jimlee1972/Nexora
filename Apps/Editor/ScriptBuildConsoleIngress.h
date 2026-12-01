#pragma once
#include "StructuredBuildConsoleIngress.h"

namespace nexora::editor::preview {
namespace detail {
struct ScriptBuildConsoleScope final {
  std::uint64_t project{}, play{}, source{};
  bool operator==(const ScriptBuildConsoleScope &) const = default;
  bool Valid() const noexcept { return project && play && source; }
  bool RegressedFrom(const ScriptBuildConsoleScope &previous) const noexcept {
    return project == previous.project && play == previous.play && source < previous.source;
  }
  std::string Source() const {
    return "ScriptBuild project=" + std::to_string(project) + " play=" + std::to_string(play) +
           " source=" + std::to_string(source);
  }
  static constexpr auto kDiagnosticCategory = "ScriptDiagnostic";
  static constexpr auto kStatusCategory = "ScriptBuildStatus";
  static constexpr auto kStatusPrefix = "Script build Console projection:";
};
} // namespace detail
using ScriptBuildConsoleIngress =
    detail::StructuredBuildConsoleIngress<detail::ScriptBuildConsoleScope>;
} // namespace nexora::editor::preview
