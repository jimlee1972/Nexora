#include "Sorting.h"
#include <algorithm>
#include <cmath>
#include <tuple>
#include <unordered_map>

namespace nexora::twod::detail {
std::optional<std::vector<std::size_t>> SpriteSortRanks(std::span<const SpriteInstance> instances,
                                                        const SpriteSorting &sorting) {
  if (sorting.groups.size() > 4096 || sorting.members.size() > instances.size())
    return {};
  std::unordered_map<std::uint64_t, std::size_t> groups, sprites;
  groups.reserve(sorting.groups.size());
  sprites.reserve(instances.size());
  for (std::size_t i = 0; i < sorting.groups.size(); ++i) {
    const auto &g = sorting.groups[i];
    if (!g.id || !std::isfinite(g.worldY) || std::abs(g.worldY) > 1e12 ||
        !groups.emplace(g.id, i + 1).second)
      return {};
  }
  // Validate even empty groups. The bounded walk rejects cycles without recursion.
  for (const auto &g : sorting.groups) {
    auto parent = g.parent;
    std::size_t depth = 1;
    while (parent) {
      const auto found = groups.find(parent);
      if (found == groups.end() || ++depth > 32)
        return {};
      parent = sorting.groups[found->second - 1].parent;
    }
  }
  for (std::size_t i = 0; i < instances.size(); ++i)
    if (!sprites.emplace(instances[i].id, i).second)
      return {};
  std::vector<std::size_t> parents(instances.size());
  for (const auto &member : sorting.members) {
    const auto sprite = sprites.find(member.instance), group = groups.find(member.group);
    if (sprite == sprites.end() || group == groups.end() || parents[sprite->second])
      return {};
    parents[sprite->second] = group->second;
  }
  struct Node {
    std::int32_t layer, order;
    double y;
    std::uint64_t id;
    bool sprite;
    std::size_t index;
  };
  std::vector<std::vector<Node>> children(sorting.groups.size() + 1);
  for (std::size_t i = 0; i < sorting.groups.size(); ++i) {
    const auto &g = sorting.groups[i];
    const auto parent = g.parent ? groups.at(g.parent) : 0;
    children[parent].push_back({g.layer, g.order, g.sortY ? -g.worldY : 0, g.id, false, i + 1});
  }
  for (std::size_t i = 0; i < instances.size(); ++i) {
    const auto &s = instances[i];
    children[parents[i]].push_back(
        {s.sprite.layer, s.sprite.order, s.sprite.sortY ? -s.matrix[13] : 0, s.id, true, i});
  }
  for (auto &siblings : children)
    std::sort(siblings.begin(), siblings.end(), [](const Node &a, const Node &b) {
      return std::tie(a.layer, a.order, a.y, a.id, a.sprite) <
             std::tie(b.layer, b.order, b.y, b.id, b.sprite);
    });
  std::vector<std::size_t> ranks(instances.size());
  std::size_t next{};
  const auto visit = [&](const auto &self, std::size_t parent) -> void {
    for (const auto &node : children[parent]) {
      if (node.sprite)
        ranks[node.index] = next++;
      else
        self(self, node.index);
    }
  };
  visit(visit, 0);
  return ranks;
}
} // namespace nexora::twod::detail
