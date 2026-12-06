#pragma once
#include "Nexora/Network/Replication.h"
#include <array>
#include <memory>
#include <span>
namespace nexora::network {
// Positions/radii use host-agreed integer world units; no float conversion or implicit origin.
struct InterestEntity final {
  NetworkEntityID entity;
  std::array<std::int64_t, 3> position{};
  std::uint32_t zone{}, team{};
  ConnectionID owner{};
};
struct InterestViewer final {
  ConnectionID connection{};
  std::array<std::int64_t, 3> position{};
  std::uint64_t radius{};
  std::uint32_t zone{}, team{};
  bool limit_zone{}, limit_team{}, include_owned{};
  std::vector<NetworkEntityID> subscriptions;
};
// Copies immutable inputs. Up to4096 entities,64 viewers and64 subscriptions/viewer. Valid
// active indices and viewer IDs must be unique. Coordinates +/-1e9, radius0..2e9. Invalid inputs
// return null; allocation exceptions propagate before publication. Input owners are never kept.
// Zone/team gates precede distance OR explicit subscription OR enabled ownership. Query scans
// at most min(max_work,64) candidates, returns canonical IDs and an inspected-candidate cursor.
// Zero work/invalid cursor is incomplete; unknown connection is complete/empty, never global.
// Keep this same owner through an entire InterestManager scan; replace only at scan boundaries.
// Calls/destruction are externally serialized. No world ownership, worker or live index is added.
[[nodiscard]] NEXORA_NETWORK_API std::unique_ptr<IInterestProvider>
    CreateInterestSnapshot(std::span<const InterestEntity>, std::span<const InterestViewer>);
} // namespace nexora::network
