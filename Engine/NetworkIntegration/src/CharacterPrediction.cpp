#include "Nexora/NetworkIntegration/CharacterPrediction.h"

#include <bit>
#include <cmath>
#include <limits>
#include <type_traits>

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
} // namespace nexora::network::integration
