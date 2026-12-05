#include "Nexora/Network/MessageChannel.h"
#include <algorithm>
#include <limits>
#include <stdexcept>
#include <utility>
namespace nexora::network {
namespace {
constexpr std::array Magic{std::byte{'N'}, std::byte{'X'}, std::byte{'R'}, std::byte{'1'}};
void Put(std::vector<std::byte> &b, std::uint64_t v, unsigned count) {
  for (unsigned i = 0; i < count; ++i)
    b.push_back(static_cast<std::byte>((v >> (8U * i)) & 255U));
}
std::uint64_t Get(std::span<const std::byte> b, std::size_t at, unsigned count) {
  std::uint64_t v = 0;
  for (unsigned i = 0; i < count; ++i)
    v |= std::to_integer<std::uint64_t>(b[at + i]) << (8U * i);
  return v;
}
std::uint64_t Next(std::uint64_t id) noexcept {
  return id == std::numeric_limits<std::uint64_t>::max() ? 0 : id + 1;
}
} // namespace
struct ReliableMessageChannel::Implementation final {
  struct Pending {
    std::uint64_t id{};
    std::vector<std::byte> bytes;
    std::size_t offset{};
  };
  struct Assembly {
    std::uint64_t id{}, start{};
    std::size_t total{};
    std::vector<std::byte> bytes;
  };
  Connection &connection;
  MessageChannelOptions options;
  std::uint64_t epoch{}, next_send{1}, next_receive{1}, now{}, expired{};
  std::size_t queued_bytes{}, buffered_bytes{};
  bool clock{};
  std::deque<Pending> outgoing;
  std::deque<ReliableMessage> ready;
  std::optional<Assembly> assembly;
  Implementation(Connection &c, std::uint64_t e, MessageChannelOptions o)
      : connection(c), options(o), epoch(e) {
    if (!e || !o.maximum_message_bytes || o.maximum_message_bytes > 65536 ||
        o.maximum_queued_bytes < o.maximum_message_bytes || o.maximum_queued_bytes > 131072 ||
        !o.maximum_queued_messages || o.maximum_queued_messages > 8 ||
        !o.maximum_fragments_per_pump || o.maximum_fragments_per_pump > 64 ||
        !o.assembly_timeout_milliseconds || o.assembly_timeout_milliseconds > 60000)
      throw std::invalid_argument("invalid reliable message bounds");
  }
};
ReliableMessageChannel::ReliableMessageChannel(Connection &c, std::uint64_t e,
                                               MessageChannelOptions o)
    : implementation_(std::make_unique<Implementation>(c, e, o)) {}
ReliableMessageChannel::~ReliableMessageChannel() = default;
bool ReliableMessageChannel::Queue(std::span<const std::byte> bytes) {
  auto &s = *implementation_;
  if (s.connection.State() != ConnectionState::Connected || !s.next_send ||
      bytes.size() > s.options.maximum_message_bytes ||
      bytes.size() > s.options.maximum_queued_bytes - s.queued_bytes ||
      s.outgoing.size() >= s.options.maximum_queued_messages)
    return false;
  std::vector<std::byte> owned;
  if (!bytes.empty())
    owned.assign(bytes.begin(), bytes.end());
  s.outgoing.push_back({s.next_send, std::move(owned), 0});
  s.queued_bytes += bytes.size();
  s.next_send = Next(s.next_send);
  return true;
}
std::size_t ReliableMessageChannel::PumpSends() {
  auto &s = *implementation_;
  std::size_t count = 0;
  while (!s.outgoing.empty() && count < s.options.maximum_fragments_per_pump &&
         s.connection.State() == ConnectionState::Connected) {
    auto &message = s.outgoing.front();
    const auto size = std::min(FragmentBytes, message.bytes.size() - message.offset);
    std::vector<std::byte> fragment;
    fragment.reserve(HeaderBytes + size);
    fragment.insert(fragment.end(), Magic.begin(), Magic.end());
    Put(fragment, s.epoch, 8);
    Put(fragment, message.id, 8);
    Put(fragment, message.bytes.size(), 4);
    Put(fragment, message.offset, 4);
    if (size)
      fragment.insert(fragment.end(), message.bytes.begin() + message.offset,
                      message.bytes.begin() + message.offset + size);
    if (!s.connection.Send(s.options.channel, ChannelSemantics::ReliableOrdered, fragment))
      break;
    ++count;
    message.offset += size;
    if (message.offset == message.bytes.size()) {
      s.queued_bytes -= message.bytes.size();
      s.outgoing.pop_front();
    }
  }
  return count;
}
bool ReliableMessageChannel::Advance(std::uint64_t now) noexcept {
  auto &s = *implementation_;
  if (s.clock && now < s.now)
    return false;
  s.clock = true;
  s.now = now;
  if (s.assembly && now - s.assembly->start >= s.options.assembly_timeout_milliseconds) {
    s.buffered_bytes -= s.assembly->total;
    s.assembly.reset();
    s.next_receive = Next(s.next_receive);
    if (s.expired != std::numeric_limits<std::uint64_t>::max())
      ++s.expired;
  }
  return true;
}
MessageConsumeResult ReliableMessageChannel::Consume(const Packet &packet) {
  using Result = MessageConsumeResult;
  auto &s = *implementation_;
  if (packet.channel != s.options.channel)
    return Result::OtherChannel;
  if (s.connection.State() != ConnectionState::Connected)
    return Result::Disconnected;
  if (!s.clock)
    return Result::ClockUnavailable;
  const auto b = std::span<const std::byte>(packet.payload);
  if (packet.semantics != ChannelSemantics::ReliableOrdered || b.size() < HeaderBytes ||
      b.size() > HeaderBytes + FragmentBytes || !std::equal(Magic.begin(), Magic.end(), b.begin()))
    return Result::Malformed;
  const auto epoch = Get(b, 4, 8), id = Get(b, 12, 8);
  if (epoch != s.epoch)
    return Result::StaleEpoch;
  const auto total = static_cast<std::size_t>(Get(b, 20, 4)),
             offset = static_cast<std::size_t>(Get(b, 24, 4));
  if (!id || total > s.options.maximum_message_bytes || offset > total || offset % FragmentBytes ||
      b.size() - HeaderBytes != std::min(FragmentBytes, total - offset) ||
      (total && offset == total))
    return Result::Malformed;
  if (!s.next_receive || id < s.next_receive)
    return Result::Ignored;
  if (id != s.next_receive)
    return Result::OutOfOrder;
  if (s.assembly) {
    const auto &assembly = *s.assembly;
    if (total != assembly.total)
      return Result::Malformed;
    if (offset < assembly.bytes.size())
      return offset + b.size() - HeaderBytes <= assembly.bytes.size() &&
                     std::equal(b.begin() + HeaderBytes, b.end(), assembly.bytes.begin() + offset)
                 ? Result::Ignored
                 : Result::Malformed;
    if (offset != assembly.bytes.size())
      return Result::OutOfOrder;
  } else if (offset)
    return Result::OutOfOrder;
  std::optional<Implementation::Assembly> candidate;
  if (!s.assembly) {
    if (s.ready.size() >= s.options.maximum_queued_messages ||
        total > s.options.maximum_queued_bytes - s.buffered_bytes)
      return Result::Backpressure;
    candidate.emplace();
    candidate->id = id;
    candidate->start = s.now;
    candidate->total = total;
    candidate->bytes.reserve(total);
  }
  auto &assembly = s.assembly ? *s.assembly : *candidate;
  const bool complete = offset + b.size() - HeaderBytes == total;
  // Allocate the complete-output slot before changing a retained prefix. The reserved vector
  // has room for the entire declared message; appending bytes/moving publication cannot allocate.
  if (complete)
    s.ready.emplace_back(ReliableMessage{s.epoch, id, {}});
  const auto before = assembly.bytes.size();
  assembly.bytes.resize(before + b.size() - HeaderBytes);
  std::copy(b.begin() + HeaderBytes, b.end(), assembly.bytes.begin() + before);
  if (candidate)
    s.buffered_bytes += total;
  if (complete) {
    s.ready.back().bytes = std::move(assembly.bytes);
    s.assembly.reset();
    s.next_receive = Next(id);
    return Result::Complete;
  }
  if (candidate)
    s.assembly = std::move(candidate);
  return Result::Accepted;
}
std::optional<ReliableMessage> ReliableMessageChannel::TakeReady() {
  auto &s = *implementation_;
  if (s.ready.empty())
    return std::nullopt;
  ReliableMessage message = std::move(s.ready.front());
  s.ready.pop_front();
  s.buffered_bytes -= message.bytes.size();
  return std::optional<ReliableMessage>{std::move(message)};
}
bool ReliableMessageChannel::Reset(std::uint64_t epoch) noexcept {
  auto &s = *implementation_;
  if (!epoch || epoch <= s.epoch)
    return false;
  s.outgoing.clear();
  s.ready.clear();
  s.assembly.reset();
  s.epoch = epoch;
  s.next_send = s.next_receive = 1;
  s.queued_bytes = s.buffered_bytes = 0;
  s.clock = false;
  s.now = s.expired = 0;
  return true;
}
std::uint64_t ReliableMessageChannel::Epoch() const noexcept { return implementation_->epoch; }
std::size_t ReliableMessageChannel::MaximumMessageBytes() const noexcept {
  return implementation_->options.maximum_message_bytes;
}
std::size_t ReliableMessageChannel::QueuedBytes() const noexcept {
  return implementation_->queued_bytes;
}
std::size_t ReliableMessageChannel::BufferedBytes() const noexcept {
  return implementation_->buffered_bytes;
}
std::size_t ReliableMessageChannel::QueuedMessages() const noexcept {
  return implementation_->outgoing.size();
}
std::size_t ReliableMessageChannel::ReadyMessages() const noexcept {
  return implementation_->ready.size();
}
bool ReliableMessageChannel::HasAssembly() const noexcept {
  return implementation_->assembly.has_value();
}
std::uint64_t ReliableMessageChannel::ExpiredMessages() const noexcept {
  return implementation_->expired;
}
} // namespace nexora::network
