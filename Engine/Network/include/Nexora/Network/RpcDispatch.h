#pragma once
#include "Nexora/Network/ReliableEntityEvents.h"
#include "Nexora/Network/RpcAdmission.h"
namespace nexora::network {
enum class RpcRole : std::uint8_t { Client = 1, Server = 2 };
enum class RpcDirection : std::uint8_t { ClientToServer = 1, ServerToClient = 2, Both = 3 };
struct RpcMethod final {
  std::uint16_t id;
  RpcDirection direction;
  bool requires_ownership;
  // Nonzero host-assigned typed binding/version identity. Schema hash alone is insufficient
  // for Bytes semantic agreement (e.g. generated Boolean/UTF8/quantization options).
  std::uint64_t argument_contract;
  ReplicationSchema arguments;
};
struct RpcOptions final {
  std::size_t maximum_wire_bytes{65536}, maximum_argument_bytes{60000},
      maximum_argument_fields{256}, maximum_pending_calls{8}, maximum_pending_bytes{131072};
};
struct RpcCall final {
  std::uint64_t epoch{}, id{}, registry{};
  std::uint16_t method{};
  NetworkEntityID target;
  Snapshot arguments;
  friend bool operator==(const RpcCall &, const RpcCall &) = default;
};
enum class RpcSubmitResult : std::uint8_t {
  Accepted,
  Backpressure,
  InvalidCall,
  UnknownMethod,
  DirectionDenied,
  WrongRegistry,
  EpochMismatch
};
enum class RpcConsumeResult : std::uint8_t {
  CallReady,
  Acknowledged,
  IgnoredAcknowledgement,
  StaleCall,
  Backpressure,
  Malformed,
  UnknownMethod,
  DirectionDenied,
  OwnershipDenied,
  WrongRegistry,
  ArgumentsRejected,
  EpochMismatch,
  RateLimited
};
// Fixed PRSN envelope schema0x31435052/v1: required method1U64, registry2U64, arguments3Bytes.
// Nested argument PRSN ID equals NRE1/call ID. Old NRE1/PRSN/NRC1 framing is unchanged.
[[nodiscard]] NEXORA_NETWORK_API const ReplicationSchema &RpcEnvelopeSchema();
// Caller-thread noncopyable/nonmovable owner of checked immutable registry/role and one call.
// Exclusively borrows RMC for life; Connection/IO/clocks/authenticated peer routing/rate budgets/
// current target-generation+ownership decisions/typed argument decoding/World effects stay
// host-owned. 1..64 methods, unique nonzero u16 IDs/nonzero argument contracts, <=1024 total schema
// fields, each valid schema<=configured1..256 fields/names<=64. Input definitions copied after
// bounds checks. Options: wire125..65536<=channel, args28..wire-97, calls1..8, pending bytes
// wire..524288. Invalid role/options/definitions throw. No callbacks, implicit IO, worker, replies
// or timeouts. Reconnect/dispatcher or registry replacement requires a fresh coordinated epoch;
// NRC1 ACKs identify epoch+call ID, while the registry fence accompanies data calls.
class NEXORA_NETWORK_API RpcDispatchStream final {
public:
  RpcDispatchStream(ReliableMessageChannel &, RpcRole, std::span<const RpcMethod>, RpcOptions = {});
  // Optional local receive policy, excluded from registry/wire identity. Empty rules disable
  // quotas. <=65 unique scopes:0 aggregate or a registered method; calls rate/burst1..65535,
  // bytes rate1..4194304/burst125..4194304. Checked/copied/sorted immutable; invalid throws.
  // Existing four-argument construction remains unlimited and retains its original symbol.
  RpcDispatchStream(ReliableMessageChannel &, RpcRole, std::span<const RpcMethod>, RpcOptions,
                    std::span<const RpcAdmissionRule>);
  ~RpcDispatchStream();
  RpcDispatchStream(const RpcDispatchStream &) = delete;
  RpcDispatchStream &operator=(const RpcDispatchStream &) = delete;
  // Stages canonical arguments/envelope before existing reliable-event queue admission.
  // Caller supplies RegistryHash in the owning call; mismatched captured calls refuse.
  // Strictly increasing IDs (gaps allowed); exact pending TX charges persist until remote Commit.
  RpcSubmitResult Submit(const RpcCall &);
  // Trusted host supplies current authenticated sender-owns-target decision; default denies
  // owner-required methods. Noalloc envelope/registry/direction/ownership/argument-TLV preflight
  // precedes decoding; stages arguments before reliable-event admission, then no-throw publishes.
  // Backpressure retains the same complete input for ordered retry. Other refusal/exception
  // preserves state; host explicitly resets/disconnects rejected outstanding TX obligations.
  // Opted quotas require both aggregate/method call+full-wire-byte credits after noalloc payload
  // preflight and before decoded allocation. RateLimited retains the same complete input for
  // caller-clock retry, changes no state/credit/counter and never ACKs. Debit once only after
  // reliable admission; ACK/stale/pending-commit paths do not charge. Host typed rejection does
  // not refund an already admitted call. A call larger than burst can never become eligible.
  RpcConsumeResult Consume(const ReliableMessage &, bool sender_owns_target = false);
  // No ACK/effects; caller owns complete parameters across reset/destruction. Host must typed-
  // decode and validate current target generation/ownership before effects, then Commit once
  // handled.
  [[nodiscard]] std::optional<RpcCall> TakeCall() noexcept;
  // Refuses before host Take. Retry failed ACK admission without repeating effects. Exact epoch
  // prevents old taken calls from committing the new session's same ID. Not durable exactly-once.
  EntityEventCommitResult Commit(std::uint64_t epoch, std::uint64_t id);
  bool Reset(std::uint64_t epoch) noexcept;
  // Caller-provided monotonic milliseconds only; no clock/IO/channel advancement. Backward
  // times refuse unchanged, equal times are no-ops. Integer fractional refill, saturating before
  // multiplication; no floating point or u64 elapsed overflow. Excess at full buckets is lost.
  bool AdvanceAdmissionClock(std::uint64_t milliseconds) noexcept;
  [[nodiscard]] std::uint64_t AdmissionClock() const noexcept;
  [[nodiscard]] std::span<const RpcAdmissionRule> AdmissionRules() const noexcept;
  // Owning scalar snapshot, absent for an unlimited scope. Valid across later activity/reset.
  [[nodiscard]] std::optional<RpcAdmissionState>
  AdmissionState(std::uint16_t method) const noexcept;
  [[nodiscard]] RpcRole Role() const noexcept;
  [[nodiscard]] std::uint64_t RegistryHash() const noexcept;
  // Sorted immutable borrowed registry/options, valid until destruction. Registry hash is a
  // canonical consistency fence, not authentication or automatic negotiation of host identities.
  [[nodiscard]] std::span<const RpcMethod> Methods() const noexcept;
  [[nodiscard]] const RpcMethod *FindMethod(std::uint16_t) const noexcept;
  [[nodiscard]] const RpcOptions &Options() const noexcept;
  [[nodiscard]] std::uint64_t Epoch() const noexcept;
  [[nodiscard]] std::uint64_t LastSubmitted() const noexcept;
  [[nodiscard]] std::uint64_t LastReceived() const noexcept;
  [[nodiscard]] std::uint64_t LastCommitted() const noexcept;
  [[nodiscard]] std::uint64_t LastAcknowledged() const noexcept;
  [[nodiscard]] std::uint64_t PendingCommit() const noexcept;
  [[nodiscard]] std::size_t PendingCalls() const noexcept;
  // Logical full event-wire charges only; RMC/transport/decoded outputs/temporary copies/RSS extra.
  [[nodiscard]] std::size_t TransmitBytes() const noexcept;
  [[nodiscard]] std::size_t ReceiveBytes() const noexcept;
  [[nodiscard]] bool HasCall() const noexcept;

private:
  struct Implementation;
  std::unique_ptr<Implementation> implementation_;
};
} // namespace nexora::network
