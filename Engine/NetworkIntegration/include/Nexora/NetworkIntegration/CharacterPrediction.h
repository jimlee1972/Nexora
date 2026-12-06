#pragma once

#include "Nexora/Network/Prediction.h"
#include "Nexora/NetworkIntegration/Api.h"
#include "Nexora/Runtime/GameplaySimulation.h"

#include <optional>

namespace nexora::network::integration {

struct CharacterCommand final {
  std::uint64_t epoch{};
  InputSequence sequence{};
  double move_x{}, move_z{};
  std::uint32_t flags{};
  friend bool operator==(const CharacterCommand &, const CharacterCommand &) = default;
};
struct CharacterCorrection final {
  std::uint64_t epoch{}, server_tick{};
  InputSequence acknowledged_sequence{};
  std::uint64_t collision_revision{};
  runtime::CharacterState state;
};
struct CharacterPredictionFrame final {
  CharacterCommand command;
  runtime::CharacterState state;
  runtime::CharacterMoveResult movement;
};
struct PendingCharacterCommand final {
  CharacterCommand command;
  bool ground_ready{};
};
struct CharacterAuthorityFrame final {
  CharacterPredictionFrame simulation;
  CharacterCorrection correction;
};

// Caller-thread authority for one application epoch; host scheduling and authentication remain
// explicit. A command consumes exactly one host tick. Failed admission/simulation changes nothing.
class NEXORA_NETWORK_INTEGRATION_API CharacterAuthorityRuntime final {
public:
  bool Bind(std::uint64_t epoch, runtime::CharacterState initial, std::uint64_t collision_revision,
            double fixed_seconds = 1.0 / 60.0);
  [[nodiscard]] std::optional<CharacterAuthorityFrame>
  Apply(const CharacterCommand &command, std::uint64_t server_tick,
        const runtime::PhysicsWorld &physics, const runtime::CharacterController &controller,
        std::uint64_t collision_revision, bool ground_ready = true);
  // Fresh idle/heartbeat correction without simulation. Consumes this tick, preserves the ack.
  [[nodiscard]] std::optional<CharacterCorrection> Publish(std::uint64_t server_tick,
                                                           std::uint64_t collision_revision);
  // Owning last publication, absent before the first accepted Apply/Publish in a bound epoch.
  [[nodiscard]] std::optional<CharacterCorrection> Snapshot() const noexcept;
  [[nodiscard]] const runtime::CharacterState &State() const noexcept { return state_; }
  [[nodiscard]] InputSequence LastAccepted() const noexcept { return accepted_; }
  [[nodiscard]] std::uint64_t LastServerTick() const noexcept { return server_tick_; }
  [[nodiscard]] std::uint64_t Epoch() const noexcept { return epoch_; }
  [[nodiscard]] std::uint64_t CollisionRevision() const noexcept { return revision_; }

private:
  runtime::CharacterState state_;
  std::uint64_t epoch_{}, server_tick_{}, revision_{};
  InputSequence accepted_{};
  double seconds_{};
};

// Same caller-thread CPU motor step for server authority and client replay. No mutable world,
// clocks, transport, pose or external-force ownership. Root-motion commands are not admitted.
[[nodiscard]] NEXORA_NETWORK_INTEGRATION_API std::optional<CharacterPredictionFrame>
SimulateCharacterCommand(runtime::CharacterState state, const CharacterCommand &command,
                         double fixed_seconds, const runtime::PhysicsWorld &physics,
                         const runtime::CharacterController &controller, bool ground_ready = true);

class NEXORA_NETWORK_INTEGRATION_API CharacterPredictionBuffer final {
public:
  static constexpr std::size_t MaximumPending = 1024;
  CharacterPredictionBuffer() = default;
  // Copies reserve the same bounded history capacity; failed copy assignment preserves the target.
  CharacterPredictionBuffer(const CharacterPredictionBuffer &);
  CharacterPredictionBuffer &operator=(const CharacterPredictionBuffer &);
  CharacterPredictionBuffer(CharacterPredictionBuffer &&) noexcept = default;
  CharacterPredictionBuffer &operator=(CharacterPredictionBuffer &&) noexcept = default;
  // A successful rebind requires a strictly newer nonzero application session epoch.
  bool Bind(std::uint64_t epoch, runtime::CharacterState initial, std::uint64_t collision_revision,
            double fixed_seconds = 1.0 / 60.0, std::size_t capacity = 256);
  [[nodiscard]] std::optional<CharacterPredictionFrame>
  Push(double move_x, double move_z, std::uint32_t flags, const runtime::PhysicsWorld &physics,
       const runtime::CharacterController &controller, std::uint64_t collision_revision,
       bool ground_ready = true);
  // Replays only unacknowledged commands against the supplied current collision snapshot.
  // Original streaming holds remain holds; current unready collision holds all replayed steps.
  // Rejected corrections and failed replay preserve state, history, identities and revision.
  bool Reconcile(const CharacterCorrection &correction, const runtime::PhysicsWorld &physics,
                 const runtime::CharacterController &controller, std::uint64_t collision_revision,
                 bool ground_ready = true);
  [[nodiscard]] const runtime::CharacterState &State() const noexcept { return state_; }
  [[nodiscard]] std::span<const PendingCharacterCommand> Pending() const noexcept {
    return pending_;
  }
  [[nodiscard]] InputSequence LastAcknowledged() const noexcept { return acknowledged_; }
  [[nodiscard]] std::uint64_t LastServerTick() const noexcept { return server_tick_; }
  [[nodiscard]] std::uint64_t CollisionRevision() const noexcept { return revision_; }

private:
  runtime::CharacterState state_;
  std::vector<PendingCharacterCommand> pending_;
  std::uint64_t epoch_{}, server_tick_{}, revision_{};
  InputSequence next_sequence_{1}, acknowledged_{};
  double seconds_{};
  std::size_t capacity_{};
};

// Canonical little-endian v1 payloads, separate from Connection's wire/session envelope.
// No native struct serialization. Invalid/unknown/truncated/trailing data returns empty/nullopt.
[[nodiscard]] NEXORA_NETWORK_INTEGRATION_API std::vector<std::byte>
EncodeCharacterCommand(const CharacterCommand &command);
[[nodiscard]] NEXORA_NETWORK_INTEGRATION_API std::optional<CharacterCommand>
DecodeCharacterCommand(std::span<const std::byte> bytes);
[[nodiscard]] NEXORA_NETWORK_INTEGRATION_API std::vector<std::byte>
EncodeCharacterCorrection(const CharacterCorrection &correction);
[[nodiscard]] NEXORA_NETWORK_INTEGRATION_API std::optional<CharacterCorrection>
DecodeCharacterCorrection(std::span<const std::byte> bytes);
} // namespace nexora::network::integration
