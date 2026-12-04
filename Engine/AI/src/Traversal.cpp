#include "Nexora/AI/AI.h"
#include <cmath>
#include <stdexcept>

namespace nexora::ai {
NavigationTraversalPolicy::NavigationTraversalPolicy(std::span<const NavigationActionCost> actions,
                                                     bool allow_unlisted)
    : allow_unlisted_(allow_unlisted) {
  if (actions.size() > MaximumNavigationActions)
    throw std::invalid_argument("navigation action policy exceeds capacity");
  for (const auto &entry : actions)
    if (!entry.action || !std::isfinite(entry.additional_cost) || entry.additional_cost < 0 ||
        entry.additional_cost > MaximumNavigationAdditionalCost ||
        !actions_.emplace(entry.action, entry.additional_cost).second)
      throw std::invalid_argument("invalid navigation action policy");
}
std::optional<double> NavigationTraversalPolicy::ActionCost(std::uint32_t action) const noexcept {
  if (!action)
    return {};
  if (const auto at = actions_.find(action); at != actions_.end())
    return at->second;
  return allow_unlisted_ ? std::optional<double>{0} : std::nullopt;
}
} // namespace nexora::ai
