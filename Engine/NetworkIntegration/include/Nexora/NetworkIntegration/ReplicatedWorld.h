#pragma once
#include "Nexora/Network/EntityView.h"
#include "Nexora/NetworkIntegration/Api.h"
#include "Nexora/Runtime/Runtime.h"
namespace nexora::network::integration {
// Exact schema0x3152544e/version1: required Bytes field1 holds80 little-endian IEEE754 TRS bytes.
[[nodiscard]] NEXORA_NETWORK_INTEGRATION_API ReplicationSchema ReplicatedTransformSchema();
[[nodiscard]] NEXORA_NETWORK_INTEGRATION_API std::vector<std::byte>
EncodeReplicatedTransform(const runtime::Transform &);
// Validates bounds and normalizes quaternion through Runtime. Failure preserves old output.
NEXORA_NETWORK_INTEGRATION_API bool DecodeReplicatedTransform(std::span<const std::byte>,
                                                              runtime::Transform &) noexcept;
struct ReplicatedEntityBinding final {
  NetworkEntityID network;
  runtime::Id local{};
  friend bool operator==(const ReplicatedEntityBinding &,
                         const ReplicatedEntityBinding &) = default;
};
enum class ReplicatedWorldError : std::uint8_t {
  None,
  ViewRejected,
  InvalidTransform,
  WorldRejected
};
struct ReplicatedWorldChanges final {
  ReplicatedWorldError error{ReplicatedWorldError::None};
  EntityViewError view_error{EntityViewError::None};
  std::vector<ReplicatedEntityBinding> spawned, updated, departed;
};
// Owns a dedicated active Play scene with transform-only root entities, bounded by
// EntityViewLimits. No external World, component resource, callback or worker is retained.
// Calls/destruction are externally serialized. Unknown fields remain in Current() but are not
// applied as components.
class NEXORA_NETWORK_INTEGRATION_API ReplicatedTransformWorld final {
public:
  explicit ReplicatedTransformWorld(std::uint64_t epoch, EntityViewLimits = {});
  ~ReplicatedTransformWorld();
  ReplicatedTransformWorld(const ReplicatedTransformWorld &) = delete;
  ReplicatedTransformWorld &operator=(const ReplicatedTransformWorld &) = delete;
  // Stage complete typed fields, World copy, local bindings and changes before receiver admission;
  // after admission only noexcept moves publish. Refusal/exception consumes no live IDs/fences.
  [[nodiscard]] ReplicatedWorldChanges Apply(std::span<const std::byte>);
  // Explicit newer epoch clears entities/bindings/view/history while retaining local ID watermark.
  // Can allocate while staging; refusal/exception preserves all live state.
  bool ResetEpoch(std::uint64_t);
  [[nodiscard]] std::optional<runtime::Id> Resolve(NetworkEntityID) const noexcept;
  [[nodiscard]] std::optional<NetworkEntityID> Resolve(runtime::Id) const noexcept;
  // Borrowed observations expire on successful Apply/ResetEpoch or destruction.
  [[nodiscard]] const runtime::World &World() const noexcept;
  [[nodiscard]] runtime::Id Scene() const noexcept;
  [[nodiscard]] std::span<const ReplicatedEntityBinding> Bindings() const noexcept;
  [[nodiscard]] const EntityViewFrame &Current() const noexcept;
  [[nodiscard]] std::size_t HistoryIndices() const noexcept;

private:
  struct Implementation;
  std::unique_ptr<Implementation> implementation_;
};
} // namespace nexora::network::integration
