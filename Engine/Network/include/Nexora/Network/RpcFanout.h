#pragma once
#include "Nexora/Network/RpcDispatch.h"
namespace nexora::network {
struct RpcFanoutOptions final {
  std::size_t maximum_offers{64}, maximum_source_bytes{262144};
  std::uint32_t maximum_attempts{64};
};
struct RpcFanoutOffer final {
  RpcDispatchStream *peer{};
  ConnectionID peer_id{}; // Explicit host tag, not authentication or a route lookup.
  const RpcCall *source{};
};
enum class RpcFanoutBeginResult : std::uint8_t {
  Accepted,
  Busy,
  InvalidCycle,
  InvalidOffer,
  Capacity
};
enum class RpcFanoutPumpResult : std::uint8_t { Empty, Published, Backpressure };
struct RpcFanoutEvent final {
  std::uint64_t cycle{}, peer{}, call_epoch{}, call_id{}, registry{}, peer_epoch{};
  NetworkEntityID target;
  std::uint16_t method{};
  std::uint32_t attempt{};
  RpcSubmitResult result{RpcSubmitResult::InvalidCall};
  bool retry{}; // At publication. Cancel does not rewrite an already held event.
  friend bool operator==(const RpcFanoutEvent &, const RpcFanoutEvent &) = default;
};
// Caller-thread fair TX admission, not IO/auth/ownership/typed validation/effects/remote ACK.
// Serialize calls/destruction and inputs/peer access. Unique borrowed nonmovable peers outlive
// remaining offers or Cancel; accepted/terminal offers immediately release their references.
// Host may Consume/Reset peers between pumps; captured call epoch/registry fences still apply.
// Options:1..64 offers,125..4194304 logical source bytes,1..65535 attempts; invalid throws.
class NEXORA_NETWORK_API RpcFanout final {
public:
  explicit RpcFanout(RpcFanoutOptions = {});
  ~RpcFanout();
  RpcFanout(const RpcFanout &) = delete;
  RpcFanout &operator=(const RpcFanout &) = delete;
  // Idle/no-held-event only; nonzero strictly increasing cycle, nonempty unique peer/tag offers.
  // Noalloc full structural preflight, then stage deep copies before no-throw publication.
  // Require nonzero call epoch/ID/registry/method, valid target, args.id==call.id, <=256 total
  // known+opaque fields/nonzero unique IDs/valid wire types. Logical charge is exact canonical
  // nested PRSN(28+7 per field+payload)+97 RPC wire overhead,125..65536 per offer. Copied source
  // cap excludes allocation/RSS/temporary/peer/RMC/transport overhead. No input span is borrowed.
  // Per-peer role/schema/options/epoch/registry/queue semantics are reported by Submit at Pump.
  // Refusal/exception preserves scheduler, every peer and every channel.
  RpcFanoutBeginResult Begin(std::uint64_t cycle, std::span<const RpcFanoutOffer>);
  // At most one round-robin Submit. Only Backpressure retries, up to the finite attempt cap.
  // A held owning scalar event prevents further work. An exception preserves this attempt,
  // cursor/source/event and peer state; earlier accepted peers remain committed. Everything
  // after peer admission is nonthrowing. Acceptance releases scheduler source, not remote ACK.
  RpcFanoutPumpResult Pump();
  [[nodiscard]] std::optional<RpcFanoutEvent> TakeEvent() noexcept;
  // Release pending source/references only; preserve held event/cycle and admitted peer work.
  bool Cancel() noexcept;
  [[nodiscard]] const RpcFanoutOptions &Options() const noexcept;
  [[nodiscard]] std::uint64_t LastCycle() const noexcept;
  [[nodiscard]] std::size_t Remaining() const noexcept;
  [[nodiscard]] std::size_t SourceBytes() const noexcept;
  [[nodiscard]] bool HasEvent() const noexcept;

private:
  struct Implementation;
  std::unique_ptr<Implementation> implementation_;
};
} // namespace nexora::network
