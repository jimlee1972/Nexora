#pragma once
#include "StructuredBuildConsoleIngress.h"

namespace nexora::editor::preview {
namespace detail {
struct GameBuildConsoleScope final {
  std::uint64_t project{}, operation{};
  bool operator==(const GameBuildConsoleScope &) const = default;
  bool Valid() const noexcept { return project && operation; }
  bool RegressedFrom(const GameBuildConsoleScope &previous) const noexcept {
    return project == previous.project && operation < previous.operation;
  }
  std::string Source() const {
    return "GameBuild project=" + std::to_string(project) +
           " operation=" + std::to_string(operation);
  }
  static constexpr auto kDiagnosticCategory = "GameBuildDiagnostic";
  static constexpr auto kStatusCategory = "GameBuildStatus";
  static constexpr auto kStatusPrefix = "Game build Console projection:";
};
} // namespace detail
using GameBuildConsoleIngress =
    detail::StructuredBuildConsoleIngress<detail::GameBuildConsoleScope>;
} // namespace nexora::editor::preview
