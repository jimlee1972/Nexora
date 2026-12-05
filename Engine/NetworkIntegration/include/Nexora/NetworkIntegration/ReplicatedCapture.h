#pragma once
#include "Nexora/NetworkIntegration/ReplicatedWorld.h"
namespace nexora::network::integration {
enum class ReplicatedCaptureError : std::uint8_t {
  None,
  InvalidSource,
  InvalidTransform,
  ViewRejected
};
struct ReplicatedCaptureResult final {
  ReplicatedCaptureError error{ReplicatedCaptureError::None};
  EntityViewError view_error{EntityViewError::None};
};
// Synchronous borrowed inputs; serialize with World/map/provider mutation and output access.
// Requires one active Play scene<=4096 entities and<=4096 unique nonzero candidate local IDs,
// each in that scene and bidirectionally bound by ServerEntityMap. Map ownership stays with host.
// Captures actual composed World TRS (exact affine origin; existing lossy scale under shear),
// encodes every explicit candidate, then reuses complete bounded interest selection. Host supplies
// stable interest positions/rules, epoch/frame/viewer; no inferred clock, freshness or admission.
// All candidates must satisfy the typed TRS bounds, even when not selected. At most64 selected,
// no truncation/global fallback. No resources/components/hierarchy or unknown fields are copied.
// Owning canonical output replaces only after success; refusal/allocation exception preserves
// output, source and mapping. No callbacks, workers, I/O, scene writes or identity allocation.
[[nodiscard]] NEXORA_NETWORK_INTEGRATION_API ReplicatedCaptureResult CaptureReplicatedTransformView(
    const runtime::World &, runtime::Id scene, const ServerEntityMap &,
    std::span<const runtime::Id> candidates, const IInterestProvider &, ConnectionID viewer,
    std::uint64_t epoch, std::uint64_t frame, EntityViewFrame &output, EntityViewLimits = {});
} // namespace nexora::network::integration
