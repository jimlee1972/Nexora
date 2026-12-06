#pragma once
#include "Nexora/Network/MessageChannel.h"
#include "Nexora/NetworkIntegration/CharacterPrediction.h"
#include <memory>
#include <optional>
#include <span>
namespace nexora::network::integration {
enum class CharacterSessionRole : std::uint8_t { Client = 1, Server = 2 };
enum class CharacterSessionResult : std::uint8_t {
  Accepted,
  Backpressure,
  NoPending,
  Rejected,
  Stale,
  EpochMismatch,
  InvalidState
};
enum class CharacterSessionEventKind : std::uint8_t {
  Predicted,
  AuthorityApplied,
  CorrectionApplied,
  Heartbeat
};
struct CharacterSessionOptions final {
  std::size_t maximum_pending{256};
  double fixed_seconds{1.0 / 60.0};
};
// Owning observation of a committed CPU state transition, not an external World/effect commit.
// Predicted/AuthorityApplied carry command+movement; CorrectionApplied/Heartbeat carry correction.
// state is the resulting local state (after pending replay on a client), while correction.state
// is the authority's received/published state. Fields unused by the kind remain default values.
struct CharacterSessionEvent final {
  CharacterSessionEventKind kind{};
  std::uint64_t epoch{};
  CharacterCommand command{};
  CharacterCorrection correction{};
  runtime::CharacterState state{};
  std::optional<runtime::CharacterMoveResult> movement;
};
// One character on one exclusively routed RMC, borrowed for this nonmovable owner's lifetime.
// Host owns Connection/IO/clocks/authenticated peer-character routing/immutable physics and
// controller snapshots/revisions/readiness/fixed scheduling/World effects. Caller-thread only.
// Invalid role/options or channel maximum below96 bytes throws invalid_argument; options bound
// history1..1024 and seconds[1e-6,1]. No input, controller or world pointers are retained.
class NEXORA_NETWORK_INTEGRATION_API CharacterReplicationSession final {
public:
  explicit CharacterReplicationSession(ReliableMessageChannel &, CharacterSessionRole,
                                       CharacterSessionOptions = {});
  ~CharacterReplicationSession();
  CharacterReplicationSession(const CharacterReplicationSession &) = delete;
  CharacterReplicationSession &operator=(const CharacterReplicationSession &) = delete;
  // Strictly newer than both channel and owner epochs; stages allocating history before Reset.
  // Success drops pending work/events/history and resets channel queues/clock, not Connection.
  bool Bind(std::uint64_t epoch, runtime::CharacterState initial, std::uint64_t collision_revision);
  // Client: stage bounded predictor copy/simulation/NPC1, queue, then publish without throwing.
  CharacterSessionResult Submit(double move_x, double move_z, std::uint32_t flags,
                                const runtime::PhysicsWorld &, const runtime::CharacterController &,
                                std::uint64_t collision_revision, bool ground_ready = true);
  // Only stores decoded next input/fresh known-ack correction. No simulation or state application.
  // Backpressure requires retaining/retrying this complete message before later channel messages.
  CharacterSessionResult Consume(const ReliableMessage &);
  // Server: retains pending input on refusal/exception; stages authority+NPR1 before queue
  // admission.
  CharacterSessionResult ApplyCommand(std::uint64_t server_tick, const runtime::PhysicsWorld &,
                                      const runtime::CharacterController &,
                                      std::uint64_t collision_revision, bool ground_ready = true);
  // Client: explicitly replays against the supplied current snapshot; failure retains pending work.
  CharacterSessionResult ApplyCorrection(const runtime::PhysicsWorld &,
                                         const runtime::CharacterController &,
                                         std::uint64_t collision_revision,
                                         bool ground_ready = true);
  // Server: initial/idle same-ack publication without simulation, sharing the authority tick fence.
  CharacterSessionResult Publish(std::uint64_t server_tick, std::uint64_t collision_revision);
  // One event gates Submit/Apply/Publish until taken. Consume may fill its separate one-work slot.
  [[nodiscard]] std::optional<CharacterSessionEvent> TakeEvent() noexcept;
  [[nodiscard]] bool HasEvent() const noexcept;
  [[nodiscard]] bool HasPendingWork() const noexcept;
  [[nodiscard]] CharacterSessionRole Role() const noexcept;
  [[nodiscard]] std::uint64_t Epoch() const noexcept;
  [[nodiscard]] std::uint64_t CollisionRevision() const noexcept;
  [[nodiscard]] InputSequence LastInputSequence() const noexcept;
  // Client: applied correction's ack. Server: queued correction's admitted input, not remote
  // commit.
  [[nodiscard]] InputSequence LastAcknowledged() const noexcept;
  [[nodiscard]] std::uint64_t LastServerTick() const noexcept;
  // Borrowed views until successful state mutation/destruction; server pending input span
  // empty.
  [[nodiscard]] const runtime::CharacterState &State() const noexcept;
  [[nodiscard]] std::span<const PendingCharacterCommand> PendingInputs() const noexcept;
  [[nodiscard]] std::optional<CharacterCorrection> AuthoritySnapshot() const noexcept;

private:
  struct Implementation;
  std::unique_ptr<Implementation> implementation_;
};
} // namespace nexora::network::integration
