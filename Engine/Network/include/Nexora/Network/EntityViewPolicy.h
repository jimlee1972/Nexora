#pragma once
#include "Nexora/Network/EntityView.h"
namespace nexora::network {
struct EntityViewFieldPolicy final {
  std::uint16_t field{};
  bool owner_only{}, initial_only{};
};
struct EntityViewOwnership final {
  NetworkEntityID entity;
  ConnectionID owner{}; // 0 is unowned.
  friend bool operator==(const EntityViewOwnership &, const EntityViewOwnership &) = default;
};
// Host-only owning cache metadata; only view is serialized. Scope to one authenticated peer,
// epoch and exact policy/schema. Fingerprint is a cache identity, never authentication.
struct PeerEntityView final {
  ConnectionID viewer{};
  std::uint64_t policy_hash{};
  std::vector<EntityViewOwnership> ownership;
  EntityViewFrame view;
  friend bool operator==(const PeerEntityView &, const PeerEntityView &) = default;
};
enum class EntityViewPolicyError : std::uint8_t {
  None,
  InvalidPeer,
  InvalidPolicy,
  InvalidOwnership,
  InvalidBaseline,
  UnknownField,
  ViewRejected
};
struct EntityViewPolicyResult final {
  EntityViewPolicyError error{EntityViewPolicyError::None};
  EntityViewError view_error{EntityViewError::None};
};
// Synchronous borrowed inputs, externally serialized with source/cache/output access. Complete
// explicit policy table for every known schema field, <=256 rows; OwnerOnly fields must be
// optional. Complete <=64-entity ownership table; unknown fields refuse, including hidden inputs.
// InitialOnly freezes value OR absence against the exact actually ACKed baseline entity lifetime;
// owner-initial reseeds on newly granted access. Membership re-entry/new generations seed fresh.
// ack0 requires null baseline; otherwise exact viewer/fingerprint/epoch/ACK frame older than
// source. Host binds viewer/ownership/authentication, retains bounded submitted candidates, and
// supplies the actual stream AcknowledgedBaseline. No clock/state/ACK/history/IO/worker or World
// writes. Owning canonical output replaces only on success; exception/refusal preserves prior
// output. Output may alias the baseline; host metadata is not part of NEV1/EVS1 or schema wire
// changes.
[[nodiscard]] NEXORA_NETWORK_API EntityViewPolicyResult BuildPeerEntityView(
    const ReplicationSchema &, const EntityViewFrame &source, std::span<const EntityViewOwnership>,
    std::span<const EntityViewFieldPolicy>, ConnectionID viewer, std::uint64_t acknowledged_frame,
    const PeerEntityView *confirmed, PeerEntityView &output, EntityViewLimits = {});
} // namespace nexora::network
