#include "Nexora/AI/SelfPlayExperience.h"
#include "PolicyInternal.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <limits>
#include <string_view>
#include <type_traits>
#include <utility>

namespace nexora::ai {
namespace {
static_assert(sizeof(float) == 4 && std::numeric_limits<float>::is_iec559);
static_assert(sizeof(double) == 8 && std::numeric_limits<double>::is_iec559);
static_assert(std::is_nothrow_move_constructible_v<std::optional<SelfPlayExperience>>);
bool Limit(std::size_t bytes) { return bytes && bytes <= SelfPlayExperienceMaximumBytes; }
std::uint32_t Checksum(std::span<const std::byte> bytes) {
  std::uint32_t crc = 0xffffffffU;
  for (std::size_t i = 0; i < bytes.size(); ++i) {
    crc ^= i >= 12 && i < 16 ? 0U : std::to_integer<std::uint8_t>(bytes[i]);
    for (unsigned bit = 0; bit < 8; ++bit)
      crc = (crc >> 1U) ^ (0xedb88320U & (0U - (crc & 1U)));
  }
  return ~crc;
}
bool Rows(std::span<const PolicyObservation> rows) {
  if (rows.size() > 1024)
    return false;
  for (std::size_t i = 0; i < rows.size(); ++i) {
    const auto &row = rows[i];
    if (!row.agent || row.values.empty() || row.values.size() > 256)
      return false;
    for (std::size_t j = 0; j < i; ++j)
      if (row.agent == rows[j].agent)
        return false;
    for (float value : row.values)
      if (!std::isfinite(value))
        return false;
  }
  return true;
}
bool Metadata(SelfPlayJobOperation operation, SelfPlayWorldId world, std::uint64_t epoch,
              std::uint64_t version, std::uint64_t step, std::uint64_t environment,
              std::optional<std::uint64_t> observation, std::optional<std::uint64_t> policy,
              std::size_t before, std::size_t after, bool done, bool truncated) {
  if (!world || !epoch || !version || step > 1000000 || before > 1024 || after > 1024 ||
      (!done && !after) || (done && truncated))
    return false;
  if (operation == SelfPlayJobOperation::Reset)
    return !step && !before && !observation && !policy && !truncated;
  return operation == SelfPlayJobOperation::Step && step && before && observation && policy &&
         *observation < *policy && *policy < environment;
}
struct Writer final {
  std::span<std::byte> bytes;
  std::size_t position{};
  template <class U> void UInt(U value) {
    static_assert(std::is_unsigned_v<U>);
    for (std::size_t i = 0; i < sizeof(U); ++i)
      bytes[position++] = std::byte((value >> (8U * i)) & 0xffU);
  }
  void Float(float value) { UInt(std::bit_cast<std::uint32_t>(value)); }
  void Double(double value) { UInt(std::bit_cast<std::uint64_t>(value)); }
  void Text(std::string_view text) {
    for (unsigned char c : text)
      UInt<std::uint8_t>(c);
  }
};
struct Reader final {
  std::span<const std::byte> bytes;
  std::size_t position{};
  bool valid{true};
  template <class U> U UInt() {
    static_assert(std::is_unsigned_v<U>);
    if (sizeof(U) > bytes.size() - position) {
      valid = false;
      return 0;
    }
    U value{};
    for (std::size_t i = 0; i < sizeof(U); ++i)
      value |= U(std::to_integer<std::uint8_t>(bytes[position++])) << (8U * i);
    return value;
  }
  float Float() { return std::bit_cast<float>(UInt<std::uint32_t>()); }
  double Double() { return std::bit_cast<double>(UInt<std::uint64_t>()); }
  std::string_view Text(std::size_t length) {
    if (length > bytes.size() - position) {
      valid = false;
      return {};
    }
    const auto text =
        std::string_view(reinterpret_cast<const char *>(bytes.data() + position), length);
    position += length;
    return text;
  }
};
void Action(Writer &w, const AIAction &a) {
  w.UInt(a.action_id);
  w.UInt<std::uint8_t>(std::uint8_t(a.character.movement_mode));
  for (unsigned i = 0; i < 3; ++i)
    w.UInt<std::uint8_t>(0);
  w.UInt(a.character.flags);
  const auto &c = a.character;
  for (double v :
       {c.desired_move_direction.x, c.desired_move_direction.y, c.desired_move_direction.z,
        c.desired_speed, c.desired_facing.x, c.desired_facing.y, c.desired_facing.z})
    w.Double(v);
}
bool Action(Reader &r, AIAction &a) {
  a.action_id = r.UInt<std::uint32_t>();
  a.character.movement_mode = static_cast<CharacterMovementMode>(r.UInt<std::uint8_t>());
  for (unsigned i = 0; i < 3; ++i)
    if (r.UInt<std::uint8_t>())
      return false;
  a.character.flags = r.UInt<std::uint32_t>();
  auto &c = a.character;
  c.desired_move_direction = {r.Double(), r.Double(), r.Double()};
  c.desired_speed = r.Double();
  c.desired_facing = {r.Double(), r.Double(), r.Double()};
  return r.valid && detail::ValidPolicyActions(std::span<const AIAction>(&a, 1));
}
void Row(Writer &w, const PolicyObservation &row) {
  w.UInt(row.agent);
  w.UInt<std::uint32_t>(std::uint32_t(row.values.size()));
  for (float v : row.values)
    w.Float(v);
}
bool ReadRows(Reader &r, std::size_t count, bool rewards, std::vector<PolicyObservation> *rows,
              std::vector<double> *values) {
  std::array<AgentId, 1024> ids{};
  if (rows)
    rows->reserve(count);
  if (values)
    values->reserve(count);
  for (std::size_t i = 0; i < count; ++i) {
    const auto agent = r.UInt<std::uint64_t>();
    const auto dimensions = r.UInt<std::uint32_t>();
    if (!r.valid || !agent || !dimensions || dimensions > 256 ||
        dimensions > (r.bytes.size() - r.position) / 4)
      return false;
    for (std::size_t j = 0; j < i; ++j)
      if (ids[j] == agent)
        return false;
    ids[i] = agent;
    PolicyObservation row;
    if (rows) {
      row.agent = agent;
      row.values.reserve(dimensions);
    }
    for (std::size_t j = 0; j < dimensions; ++j) {
      const auto v = r.Float();
      if (!std::isfinite(v))
        return false;
      if (rows)
        row.values.push_back(v);
    }
    if (rows)
      rows->push_back(std::move(row));
    if (rewards) {
      const auto value = r.Double();
      if (!r.valid || !std::isfinite(value))
        return false;
      if (values)
        values->push_back(value);
    }
  }
  return r.valid;
}
bool Read(std::span<const std::byte> bytes, SelfPlayExperience *output) {
  Reader r{bytes};
  if (r.Text(4) != "NXSP" || r.UInt<std::uint16_t>() != 1)
    return false;
  const auto flags = r.UInt<std::uint16_t>();
  if (flags & ~7U || r.UInt<std::uint32_t>() != bytes.size())
    return false;
  (void)r.UInt<std::uint32_t>();
  const auto world = r.UInt<std::uint64_t>(), epoch = r.UInt<std::uint64_t>(),
             seed = r.UInt<std::uint64_t>();
  const auto version = r.UInt<std::uint64_t>(), step = r.UInt<std::uint64_t>(),
             environment = r.UInt<std::uint64_t>();
  const auto observation = r.UInt<std::uint64_t>(), policy = r.UInt<std::uint64_t>();
  const auto length = r.UInt<std::uint32_t>(), before = r.UInt<std::uint32_t>(),
             after = r.UInt<std::uint32_t>();
  if (r.UInt<std::uint32_t>() || !r.valid || !length || length > 128 || before > 1024 ||
      after > 1024 ||
      SelfPlayExperienceHeaderBytes + length + std::size_t(before) * 84 + std::size_t(after) * 24 >
          bytes.size())
    return false;
  const bool is_step = (flags & 1U) != 0, done = (flags & 2U) != 0, truncated = (flags & 4U) != 0;
  const auto op = is_step ? SelfPlayJobOperation::Step : SelfPlayJobOperation::Reset;
  const std::optional<std::uint64_t> obs_tick = is_step ? std::optional(observation) : std::nullopt;
  const std::optional<std::uint64_t> policy_tick = is_step ? std::optional(policy) : std::nullopt;
  if ((!is_step && (observation || policy)) ||
      !Metadata(op, world, epoch, version, step, environment, obs_tick, policy_tick, before, after,
                done, truncated))
    return false;
  const auto id = r.Text(length);
  if (!r.valid || id.find('\0') != std::string_view::npos)
    return false;
  if (output) {
    output->operation = op;
    output->world = world;
    output->epoch = epoch;
    output->seed = seed;
    output->policy_version = version;
    output->environment_source_tick = environment;
    output->observation_source_tick = obs_tick;
    output->policy_source_tick = policy_tick;
    output->policy_id.assign(id);
    output->after.step = step;
    output->after.done = done;
    output->truncated = truncated;
  }
  if (!ReadRows(r, before, false, output ? &output->before : nullptr, nullptr))
    return false;
  if (output)
    output->actions.reserve(before);
  for (std::size_t i = 0; i < before; ++i) {
    AIAction a;
    if (!Action(r, a))
      return false;
    if (output)
      output->actions.push_back(a);
  }
  if (!ReadRows(r, after, true, output ? &output->after.observations : nullptr,
                output ? &output->after.rewards : nullptr))
    return false;
  return r.valid && r.position == bytes.size();
}
} // namespace

std::optional<std::size_t> SelfPlayExperienceEncodedSize(const SelfPlayExperience &e) noexcept {
  if (e.policy_id.empty() || e.policy_id.size() > 128 ||
      e.policy_id.find('\0') != std::string::npos ||
      !Metadata(e.operation, e.world, e.epoch, e.policy_version, e.after.step,
                e.environment_source_tick, e.observation_source_tick, e.policy_source_tick,
                e.before.size(), e.after.observations.size(), e.after.done, e.truncated) ||
      e.actions.size() != e.before.size() ||
      e.after.rewards.size() != e.after.observations.size() || !Rows(e.before) ||
      !Rows(e.after.observations) || !detail::ValidPolicyActions(e.actions))
    return {};
  for (double value : e.after.rewards)
    if (!std::isfinite(value))
      return {};
  std::size_t bytes = SelfPlayExperienceHeaderBytes + e.policy_id.size() + e.actions.size() * 68;
  for (const auto &row : e.before)
    bytes += 12 + row.values.size() * 4;
  for (const auto &row : e.after.observations)
    bytes += 20 + row.values.size() * 4;
  return bytes <= SelfPlayExperienceMaximumBytes ? std::optional(bytes) : std::nullopt;
}
std::optional<std::vector<std::byte>> EncodeSelfPlayExperience(const SelfPlayExperience &e,
                                                               std::size_t maximum_bytes) {
  if (!Limit(maximum_bytes))
    return {};
  const auto size = SelfPlayExperienceEncodedSize(e);
  if (!size || *size > maximum_bytes)
    return {};
  std::vector<std::byte> bytes(*size);
  Writer w{bytes};
  w.Text("NXSP");
  w.UInt<std::uint16_t>(1);
  w.UInt<std::uint16_t>(std::uint16_t((e.operation == SelfPlayJobOperation::Step ? 1U : 0U) |
                                      (e.after.done ? 2U : 0U) | (e.truncated ? 4U : 0U)));
  w.UInt<std::uint32_t>(std::uint32_t(*size));
  w.UInt<std::uint32_t>(0);
  for (auto value : {std::uint64_t(e.world), e.epoch, e.seed, e.policy_version, e.after.step,
                     e.environment_source_tick, e.observation_source_tick.value_or(0),
                     e.policy_source_tick.value_or(0)})
    w.UInt(value);
  w.UInt<std::uint32_t>(std::uint32_t(e.policy_id.size()));
  w.UInt<std::uint32_t>(std::uint32_t(e.before.size()));
  w.UInt<std::uint32_t>(std::uint32_t(e.after.observations.size()));
  w.UInt<std::uint32_t>(0);
  w.Text(e.policy_id);
  for (const auto &row : e.before)
    Row(w, row);
  for (const auto &action : e.actions)
    Action(w, action);
  for (std::size_t i = 0; i < e.after.observations.size(); ++i) {
    Row(w, e.after.observations[i]);
    w.Double(e.after.rewards[i]);
  }
  Writer checksum{std::span<std::byte>(bytes).subspan(12, 4)};
  checksum.UInt(Checksum(bytes));
  return bytes;
}
std::optional<SelfPlayExperience> DecodeSelfPlayExperience(std::span<const std::byte> bytes,
                                                           std::size_t maximum_bytes) {
  if (!Limit(maximum_bytes) || bytes.size() < SelfPlayExperienceHeaderBytes ||
      bytes.size() > maximum_bytes)
    return {};
  Reader crc{bytes.subspan(12, 4)};
  if (crc.UInt<std::uint32_t>() != Checksum(bytes) || !Read(bytes, nullptr))
    return {};
  SelfPlayExperience output;
  if (!Read(bytes, &output))
    return {};
  return output;
}
} // namespace nexora::ai
