#include "Nexora/NetworkIntegration/CharacterPrediction.h"
#include "Nexora/NetworkIntegration/CharacterReplicationSession.h"

#include <bit>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <type_traits>
#include <utility>

namespace nexora::network::integration {
namespace {
using namespace runtime;
constexpr std::uint32_t CommandMagic = 0x3143504e;    // NPC1
constexpr std::uint32_t CorrectionMagic = 0x3152504e; // NPR1
constexpr std::uint32_t AllowedFlags = CharacterJump | CharacterCrouch | CharacterSprint;
bool Finite(SimulationVector v) {
  return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}
bool Bounded(SimulationVector v, double limit) {
  return Finite(v) && std::abs(v.x) <= limit && std::abs(v.y) <= limit && std::abs(v.z) <= limit;
}
bool Valid(const CharacterState &s) {
  return Bounded(s.position, 1e9) && Bounded(s.velocity, 1e6) &&
         s.ground >= CharacterGroundState::InAir &&
         s.ground <= CharacterGroundState::StreamingPending;
}
bool Valid(const CharacterCommand &c) {
  return c.epoch != 0 && c.sequence != 0 &&
         c.sequence != std::numeric_limits<InputSequence>::max() && std::isfinite(c.move_x) &&
         std::abs(c.move_x) <= 1 && std::isfinite(c.move_z) && std::abs(c.move_z) <= 1 &&
         (c.flags & ~AllowedFlags) == 0;
}
bool Valid(const CharacterCorrection &c) {
  return c.epoch != 0 && c.server_tick != 0 && c.collision_revision != 0 && Valid(c.state);
}
bool ValidSeconds(double seconds) {
  return std::isfinite(seconds) && seconds >= 1e-6 && seconds <= 1;
}
template <typename T> void Write(std::vector<std::byte> &out, T value) {
  static_assert(std::is_unsigned_v<T>);
  for (std::size_t i = 0; i < sizeof(T); ++i)
    out.push_back(static_cast<std::byte>((value >> (8 * i)) & 255));
}
void WriteDouble(std::vector<std::byte> &out, double value) {
  static_assert(sizeof(double) == sizeof(std::uint64_t) && std::numeric_limits<double>::is_iec559);
  Write(out, std::bit_cast<std::uint64_t>(value));
}
template <typename T> bool Read(std::span<const std::byte> bytes, std::size_t &offset, T &value) {
  static_assert(std::is_unsigned_v<T>);
  if (offset > bytes.size() || bytes.size() - offset < sizeof(T))
    return false;
  value = 0;
  for (std::size_t i = 0; i < sizeof(T); ++i)
    value |= static_cast<T>(std::to_integer<std::uint8_t>(bytes[offset++])) << (8 * i);
  return true;
}
bool ReadDouble(std::span<const std::byte> bytes, std::size_t &offset, double &value) {
  std::uint64_t bits{};
  if (!Read(bytes, offset, bits))
    return false;
  value = std::bit_cast<double>(bits);
  return true;
}
} // namespace

std::optional<CharacterPredictionFrame>
SimulateCharacterCommand(runtime::CharacterState state, const CharacterCommand &command,
                         double seconds, const runtime::PhysicsWorld &physics,
                         const runtime::CharacterController &controller, bool ground_ready) {
  if (!Valid(state) || !Valid(command) || !ValidSeconds(seconds))
    return std::nullopt;
  if (ground_ready)
    (void)controller.SetCrouched(state, (command.flags & runtime::CharacterCrouch) != 0, physics);
  // The current portable motor's only private value is external velocity, overwritten by each
  // Tick. Full CharacterState plus this command therefore supplies its complete replay state.
  runtime::StandardCharacterMotor motor;
  const auto movement = motor.Tick(state, {command.move_x, command.move_z, command.flags}, seconds,
                                   physics, controller, ground_ready);
  if (!Valid(state) || !Finite(movement.requested_motion) || !Finite(movement.actual_motion) ||
      !Finite(movement.motion_error) || !Finite(movement.desired_velocity) ||
      !Finite(movement.resolved_velocity) || !Finite(movement.ground_normal))
    return std::nullopt;
  return CharacterPredictionFrame{command, state, movement};
}

bool CharacterAuthorityRuntime::Bind(std::uint64_t epoch, runtime::CharacterState initial,
                                     std::uint64_t revision, double seconds) {
  if (!epoch || epoch <= epoch_ || !revision || !Valid(initial) || !ValidSeconds(seconds))
    return false;
  state_ = initial;
  epoch_ = epoch;
  revision_ = revision;
  seconds_ = seconds;
  accepted_ = server_tick_ = 0;
  return true;
}
std::optional<CharacterAuthorityFrame> CharacterAuthorityRuntime::Apply(
    const CharacterCommand &command, std::uint64_t tick, const runtime::PhysicsWorld &physics,
    const runtime::CharacterController &controller, std::uint64_t revision, bool ground_ready) {
  if (!epoch_ || command.epoch != epoch_ || !tick || tick <= server_tick_ || !revision ||
      revision < revision_ || command.sequence != accepted_ + 1)
    return std::nullopt;
  const auto simulation =
      SimulateCharacterCommand(state_, command, seconds_, physics, controller, ground_ready);
  if (!simulation)
    return std::nullopt;
  // All fallible physics/validation completed against a by-value candidate before publication.
  state_ = simulation->state;
  accepted_ = command.sequence;
  server_tick_ = tick;
  revision_ = revision;
  return CharacterAuthorityFrame{*simulation, *Snapshot()};
}
std::optional<CharacterCorrection> CharacterAuthorityRuntime::Publish(std::uint64_t tick,
                                                                      std::uint64_t revision) {
  if (!epoch_ || !tick || tick <= server_tick_ || !revision || revision < revision_)
    return std::nullopt;
  server_tick_ = tick;
  revision_ = revision;
  return Snapshot();
}
std::optional<CharacterCorrection> CharacterAuthorityRuntime::Snapshot() const noexcept {
  if (!server_tick_)
    return std::nullopt;
  return CharacterCorrection{epoch_, server_tick_, accepted_, revision_, state_};
}

CharacterPredictionBuffer::CharacterPredictionBuffer(const CharacterPredictionBuffer &other)
    : state_(other.state_), epoch_(other.epoch_), server_tick_(other.server_tick_),
      revision_(other.revision_), next_sequence_(other.next_sequence_),
      acknowledged_(other.acknowledged_), seconds_(other.seconds_), capacity_(other.capacity_) {
  pending_.reserve(capacity_);
  pending_.assign(other.pending_.begin(), other.pending_.end());
}
CharacterPredictionBuffer &
CharacterPredictionBuffer::operator=(const CharacterPredictionBuffer &other) {
  if (this != &other) {
    CharacterPredictionBuffer staged(other);
    *this = std::move(staged);
  }
  return *this;
}
bool CharacterPredictionBuffer::Bind(std::uint64_t epoch, runtime::CharacterState initial,
                                     std::uint64_t revision, double seconds, std::size_t capacity) {
  if (epoch == 0 || epoch <= epoch_ || revision == 0 || !Valid(initial) || !ValidSeconds(seconds) ||
      capacity == 0 || capacity > MaximumPending)
    return false;
  std::vector<PendingCharacterCommand> pending;
  pending.reserve(capacity);
  pending_.swap(pending);
  state_ = initial;
  epoch_ = epoch;
  revision_ = revision;
  seconds_ = seconds;
  capacity_ = capacity;
  next_sequence_ = 1;
  acknowledged_ = server_tick_ = 0;
  return true;
}

std::optional<CharacterPredictionFrame> CharacterPredictionBuffer::Push(
    double move_x, double move_z, std::uint32_t flags, const runtime::PhysicsWorld &physics,
    const runtime::CharacterController &controller, std::uint64_t revision, bool ground_ready) {
  if (epoch_ == 0 || revision != revision_ || pending_.size() >= capacity_)
    return std::nullopt;
  CharacterCommand command{epoch_, next_sequence_, move_x, move_z, flags};
  const auto result =
      SimulateCharacterCommand(state_, command, seconds_, physics, controller, ground_ready);
  if (!result)
    return std::nullopt;
  pending_.push_back({command, ground_ready});
  state_ = result->state;
  ++next_sequence_;
  return result;
}

bool CharacterPredictionBuffer::Reconcile(const CharacterCorrection &correction,
                                          const runtime::PhysicsWorld &physics,
                                          const runtime::CharacterController &controller,
                                          std::uint64_t revision, bool ground_ready) {
  if (!Valid(correction) || correction.epoch != epoch_ || correction.server_tick <= server_tick_ ||
      correction.acknowledged_sequence < acknowledged_ ||
      correction.acknowledged_sequence >= next_sequence_ ||
      revision != correction.collision_revision)
    return false;
  auto state = correction.state;
  std::vector<PendingCharacterCommand> pending;
  pending.reserve(capacity_);
  for (const auto &entry : pending_) {
    if (entry.command.sequence <= correction.acknowledged_sequence)
      continue;
    auto result = SimulateCharacterCommand(state, entry.command, seconds_, physics, controller,
                                           entry.ground_ready && ground_ready);
    if (!result)
      return false;
    state = result->state;
    pending.push_back(entry);
  }
  pending_.swap(pending);
  state_ = state;
  acknowledged_ = correction.acknowledged_sequence;
  server_tick_ = correction.server_tick;
  revision_ = revision;
  return true;
}

std::vector<std::byte> EncodeCharacterCommand(const CharacterCommand &c) {
  if (!Valid(c))
    return {};
  std::vector<std::byte> out;
  out.reserve(42);
  Write(out, CommandMagic);
  Write(out, std::uint16_t{1});
  Write(out, c.epoch);
  Write(out, c.sequence);
  WriteDouble(out, c.move_x);
  WriteDouble(out, c.move_z);
  Write(out, c.flags);
  return out;
}
std::optional<CharacterCommand> DecodeCharacterCommand(std::span<const std::byte> bytes) {
  if (bytes.size() != 42)
    return std::nullopt;
  std::size_t offset{};
  std::uint32_t magic{};
  std::uint16_t version{};
  CharacterCommand c;
  if (!Read(bytes, offset, magic) || !Read(bytes, offset, version) || magic != CommandMagic ||
      version != 1 || !Read(bytes, offset, c.epoch) || !Read(bytes, offset, c.sequence) ||
      !ReadDouble(bytes, offset, c.move_x) || !ReadDouble(bytes, offset, c.move_z) ||
      !Read(bytes, offset, c.flags) || !Valid(c))
    return std::nullopt;
  return c;
}
std::vector<std::byte> EncodeCharacterCorrection(const CharacterCorrection &c) {
  if (!Valid(c))
    return {};
  std::vector<std::byte> out;
  out.reserve(96);
  Write(out, CorrectionMagic);
  Write(out, std::uint16_t{1});
  Write(out, c.epoch);
  Write(out, c.server_tick);
  Write(out, c.acknowledged_sequence);
  Write(out, c.collision_revision);
  for (auto v : {c.state.position, c.state.velocity}) {
    WriteDouble(out, v.x);
    WriteDouble(out, v.y);
    WriteDouble(out, v.z);
  }
  Write(out, static_cast<std::uint8_t>(c.state.ground));
  Write(out, static_cast<std::uint8_t>(c.state.crouched));
  Write(out, c.state.ground_body);
  return out;
}
std::optional<CharacterCorrection> DecodeCharacterCorrection(std::span<const std::byte> bytes) {
  if (bytes.size() != 96)
    return std::nullopt;
  std::size_t offset{};
  std::uint32_t magic{};
  std::uint16_t version{};
  std::uint8_t ground{}, crouched{};
  CharacterCorrection c;
  if (!Read(bytes, offset, magic) || !Read(bytes, offset, version) || magic != CorrectionMagic ||
      version != 1 || !Read(bytes, offset, c.epoch) || !Read(bytes, offset, c.server_tick) ||
      !Read(bytes, offset, c.acknowledged_sequence) || !Read(bytes, offset, c.collision_revision) ||
      !ReadDouble(bytes, offset, c.state.position.x) ||
      !ReadDouble(bytes, offset, c.state.position.y) ||
      !ReadDouble(bytes, offset, c.state.position.z) ||
      !ReadDouble(bytes, offset, c.state.velocity.x) ||
      !ReadDouble(bytes, offset, c.state.velocity.y) ||
      !ReadDouble(bytes, offset, c.state.velocity.z) || !Read(bytes, offset, ground) ||
      !Read(bytes, offset, crouched) || !Read(bytes, offset, c.state.ground_body) || crouched > 1 ||
      ground > static_cast<std::uint8_t>(runtime::CharacterGroundState::StreamingPending))
    return std::nullopt;
  c.state.ground = static_cast<runtime::CharacterGroundState>(ground);
  c.state.crouched = crouched != 0;
  return Valid(c) ? std::optional{c} : std::nullopt;
}
struct CharacterReplicationSession::Implementation final {
  ReliableMessageChannel &channel;
  const CharacterSessionRole role;
  const CharacterSessionOptions options;
  CharacterPredictionBuffer prediction;
  CharacterAuthorityRuntime authority;
  std::optional<CharacterCommand> command;
  std::optional<CharacterCorrection> correction;
  std::optional<CharacterSessionEvent> event;
  std::uint64_t epoch{}, revision{};
  InputSequence submitted{};
  Implementation(ReliableMessageChannel &c, CharacterSessionRole r, CharacterSessionOptions o)
      : channel(c), role(r), options(o) {}
  CharacterSessionResult Context() const noexcept {
    if (!epoch)
      return CharacterSessionResult::InvalidState;
    return channel.Epoch() == epoch ? CharacterSessionResult::Accepted
                                    : CharacterSessionResult::EpochMismatch;
  }
};
namespace {
static_assert(std::is_nothrow_move_assignable_v<CharacterPredictionBuffer>);
static_assert(std::is_nothrow_move_assignable_v<CharacterAuthorityRuntime>);
static_assert(std::is_nothrow_copy_constructible_v<CharacterSessionEvent> &&
              std::is_nothrow_move_assignable_v<std::optional<CharacterSessionEvent>>);
CharacterSessionEvent PredictedEvent(CharacterSessionEventKind kind,
                                     const CharacterPredictionFrame &frame) noexcept {
  CharacterSessionEvent e;
  e.kind = kind;
  e.epoch = frame.command.epoch;
  e.command = frame.command;
  e.state = frame.state;
  e.movement = frame.movement;
  return e;
}
CharacterSessionEvent CorrectionEvent(CharacterSessionEventKind kind,
                                      const CharacterCorrection &correction) noexcept {
  CharacterSessionEvent e;
  e.kind = kind;
  e.epoch = correction.epoch;
  e.correction = correction;
  e.state = correction.state;
  return e;
}
} // namespace
CharacterReplicationSession::CharacterReplicationSession(ReliableMessageChannel &channel,
                                                         CharacterSessionRole role,
                                                         CharacterSessionOptions options) {
  if ((role != CharacterSessionRole::Client && role != CharacterSessionRole::Server) ||
      !options.maximum_pending ||
      options.maximum_pending > CharacterPredictionBuffer::MaximumPending ||
      !ValidSeconds(options.fixed_seconds) || channel.MaximumMessageBytes() < 96)
    throw std::invalid_argument("invalid character session role/options/channel capacity");
  implementation_ = std::make_unique<Implementation>(channel, role, options);
}
CharacterReplicationSession::~CharacterReplicationSession() = default;
bool CharacterReplicationSession::Bind(std::uint64_t epoch, runtime::CharacterState initial,
                                       std::uint64_t revision) {
  auto &s = *implementation_;
  if (!epoch || epoch <= s.epoch || epoch <= s.channel.Epoch())
    return false;
  CharacterPredictionBuffer prediction;
  CharacterAuthorityRuntime authority;
  if (s.role == CharacterSessionRole::Client) {
    if (!prediction.Bind(epoch, initial, revision, s.options.fixed_seconds,
                         s.options.maximum_pending))
      return false;
  } else if (!authority.Bind(epoch, initial, revision, s.options.fixed_seconds))
    return false;
  // All allocations/validation precede the channel reset. Every following publication is
  // nonthrowing.
  if (!s.channel.Reset(epoch))
    return false;
  s.prediction = std::move(prediction);
  s.authority = std::move(authority);
  s.command.reset();
  s.correction.reset();
  s.event.reset();
  s.epoch = epoch;
  s.revision = revision;
  s.submitted = 0;
  return true;
}
CharacterSessionResult CharacterReplicationSession::Submit(
    double x, double z, std::uint32_t flags, const runtime::PhysicsWorld &physics,
    const runtime::CharacterController &controller, std::uint64_t revision, bool ready) {
  auto &s = *implementation_;
  if (s.role != CharacterSessionRole::Client)
    return CharacterSessionResult::InvalidState;
  if (const auto context = s.Context(); context != CharacterSessionResult::Accepted)
    return context;
  if (s.event || s.prediction.Pending().size() >= s.options.maximum_pending)
    return CharacterSessionResult::Backpressure;
  if (s.submitted >= std::numeric_limits<InputSequence>::max() - 1 ||
      !Valid(CharacterCommand{s.epoch, s.submitted + 1, x, z, flags}))
    return CharacterSessionResult::Rejected;
  CharacterPredictionBuffer staged(s.prediction);
  const auto frame = staged.Push(x, z, flags, physics, controller, revision, ready);
  if (!frame)
    return CharacterSessionResult::Rejected;
  auto event = PredictedEvent(CharacterSessionEventKind::Predicted, *frame);
  const auto wire = EncodeCharacterCommand(frame->command);
  if (wire.empty())
    return CharacterSessionResult::Rejected;
  if (!s.channel.Queue(wire))
    return CharacterSessionResult::Backpressure;
  s.prediction = std::move(staged);
  s.submitted = frame->command.sequence;
  s.event = std::move(event);
  return CharacterSessionResult::Accepted;
}
CharacterSessionResult CharacterReplicationSession::Consume(const ReliableMessage &message) {
  auto &s = *implementation_;
  if (const auto context = s.Context(); context != CharacterSessionResult::Accepted)
    return context;
  if (message.epoch != s.epoch)
    return CharacterSessionResult::EpochMismatch;
  if (!message.id)
    return CharacterSessionResult::Rejected;
  if (s.role == CharacterSessionRole::Server) {
    const auto command = DecodeCharacterCommand(message.bytes);
    if (!command)
      return CharacterSessionResult::Rejected;
    if (command->epoch != s.epoch)
      return CharacterSessionResult::EpochMismatch;
    if (command->sequence <= s.authority.LastAccepted())
      return CharacterSessionResult::Stale;
    if (s.command)
      return CharacterSessionResult::Backpressure;
    if (command->sequence != s.authority.LastAccepted() + 1)
      return CharacterSessionResult::Rejected;
    s.command = *command;
  } else {
    const auto correction = DecodeCharacterCorrection(message.bytes);
    if (!correction)
      return CharacterSessionResult::Rejected;
    if (correction->epoch != s.epoch)
      return CharacterSessionResult::EpochMismatch;
    if (correction->acknowledged_sequence > s.submitted)
      return CharacterSessionResult::Rejected;
    if (correction->server_tick <= s.prediction.LastServerTick() ||
        correction->acknowledged_sequence < s.prediction.LastAcknowledged() ||
        correction->collision_revision < s.revision)
      return CharacterSessionResult::Stale;
    if (s.correction)
      return CharacterSessionResult::Backpressure;
    s.correction = *correction;
  }
  return CharacterSessionResult::Accepted;
}
CharacterSessionResult
CharacterReplicationSession::ApplyCommand(std::uint64_t tick, const runtime::PhysicsWorld &physics,
                                          const runtime::CharacterController &controller,
                                          std::uint64_t revision, bool ready) {
  auto &s = *implementation_;
  if (s.role != CharacterSessionRole::Server)
    return CharacterSessionResult::InvalidState;
  if (const auto context = s.Context(); context != CharacterSessionResult::Accepted)
    return context;
  if (s.event)
    return CharacterSessionResult::Backpressure;
  if (!s.command)
    return CharacterSessionResult::NoPending;
  auto staged = s.authority;
  const auto frame = staged.Apply(*s.command, tick, physics, controller, revision, ready);
  if (!frame)
    return CharacterSessionResult::Rejected;
  auto event = PredictedEvent(CharacterSessionEventKind::AuthorityApplied, frame->simulation);
  event.correction = frame->correction;
  const auto wire = EncodeCharacterCorrection(frame->correction);
  if (wire.empty())
    return CharacterSessionResult::Rejected;
  if (!s.channel.Queue(wire))
    return CharacterSessionResult::Backpressure;
  s.authority = std::move(staged);
  s.revision = frame->correction.collision_revision;
  s.command.reset();
  s.event = std::move(event);
  return CharacterSessionResult::Accepted;
}
CharacterSessionResult CharacterReplicationSession::Publish(std::uint64_t tick,
                                                            std::uint64_t revision) {
  auto &s = *implementation_;
  if (s.role != CharacterSessionRole::Server)
    return CharacterSessionResult::InvalidState;
  if (const auto context = s.Context(); context != CharacterSessionResult::Accepted)
    return context;
  if (s.event)
    return CharacterSessionResult::Backpressure;
  auto staged = s.authority;
  const auto correction = staged.Publish(tick, revision);
  if (!correction)
    return CharacterSessionResult::Rejected;
  auto event = CorrectionEvent(CharacterSessionEventKind::Heartbeat, *correction);
  const auto wire = EncodeCharacterCorrection(*correction);
  if (wire.empty())
    return CharacterSessionResult::Rejected;
  if (!s.channel.Queue(wire))
    return CharacterSessionResult::Backpressure;
  s.authority = std::move(staged);
  s.revision = correction->collision_revision;
  s.event = std::move(event);
  return CharacterSessionResult::Accepted;
}
CharacterSessionResult
CharacterReplicationSession::ApplyCorrection(const runtime::PhysicsWorld &physics,
                                             const runtime::CharacterController &controller,
                                             std::uint64_t revision, bool ready) {
  auto &s = *implementation_;
  if (s.role != CharacterSessionRole::Client)
    return CharacterSessionResult::InvalidState;
  if (const auto context = s.Context(); context != CharacterSessionResult::Accepted)
    return context;
  if (s.event)
    return CharacterSessionResult::Backpressure;
  if (!s.correction)
    return CharacterSessionResult::NoPending;
  auto event = CorrectionEvent(CharacterSessionEventKind::CorrectionApplied, *s.correction);
  if (!s.prediction.Reconcile(*s.correction, physics, controller, revision, ready))
    return CharacterSessionResult::Rejected;
  event.state = s.prediction.State();
  s.revision = s.correction->collision_revision;
  s.correction.reset();
  s.event = std::move(event);
  return CharacterSessionResult::Accepted;
}
std::optional<CharacterSessionEvent> CharacterReplicationSession::TakeEvent() noexcept {
  auto &s = *implementation_;
  auto event = s.event;
  s.event.reset();
  return event;
}
bool CharacterReplicationSession::HasEvent() const noexcept {
  return implementation_->event.has_value();
}
bool CharacterReplicationSession::HasPendingWork() const noexcept {
  return implementation_->command.has_value() || implementation_->correction.has_value();
}
CharacterSessionRole CharacterReplicationSession::Role() const noexcept {
  return implementation_->role;
}
std::uint64_t CharacterReplicationSession::Epoch() const noexcept { return implementation_->epoch; }
std::uint64_t CharacterReplicationSession::CollisionRevision() const noexcept {
  return implementation_->revision;
}
InputSequence CharacterReplicationSession::LastInputSequence() const noexcept {
  const auto &s = *implementation_;
  return s.role == CharacterSessionRole::Client ? s.submitted : s.authority.LastAccepted();
}
InputSequence CharacterReplicationSession::LastAcknowledged() const noexcept {
  const auto &s = *implementation_;
  return s.role == CharacterSessionRole::Client ? s.prediction.LastAcknowledged()
                                                : s.authority.LastAccepted();
}
std::uint64_t CharacterReplicationSession::LastServerTick() const noexcept {
  const auto &s = *implementation_;
  return s.role == CharacterSessionRole::Client ? s.prediction.LastServerTick()
                                                : s.authority.LastServerTick();
}
const runtime::CharacterState &CharacterReplicationSession::State() const noexcept {
  const auto &s = *implementation_;
  return s.role == CharacterSessionRole::Client ? s.prediction.State() : s.authority.State();
}
std::span<const PendingCharacterCommand>
CharacterReplicationSession::PendingInputs() const noexcept {
  const auto &s = *implementation_;
  return s.role == CharacterSessionRole::Client ? s.prediction.Pending()
                                                : std::span<const PendingCharacterCommand>{};
}
std::optional<CharacterCorrection> CharacterReplicationSession::AuthoritySnapshot() const noexcept {
  const auto &s = *implementation_;
  return s.role == CharacterSessionRole::Server ? s.authority.Snapshot() : std::nullopt;
}
} // namespace nexora::network::integration
