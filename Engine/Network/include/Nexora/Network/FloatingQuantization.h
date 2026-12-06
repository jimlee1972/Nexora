#pragma once
#include "Nexora/Network/QuantizedReplication.h"
#include <array>
namespace nexora::network {
// Explicit host metadata, not part of the ordinary Bytes schema hash or wire negotiation.
// Endpoints are integers in [-2^24,2^24] for float/float3 and [-2^53,2^53] for double;
// bits1..24/1..53 respectively. The host binds identical options and migrates schema IDs/versions.
struct FloatingQuantization final {
  std::int64_t minimum{}, maximum{};
  std::uint8_t bits{};
  friend bool operator==(const FloatingQuantization &, const FloatingQuantization &) = default;
};
// Allocation-free source/schema/options preflight, sharing the encoder's exact integer checks.
// No output or retained state. Generated codecs use this before allocating any field payload.
[[nodiscard]] NEXORA_NETWORK_API QuantizedFieldError ValidateFloatingQuantizedField(
    const ReplicationSchema &, std::uint16_t, const FloatingQuantization &, const float &) noexcept;
[[nodiscard]] NEXORA_NETWORK_API QuantizedFieldError
ValidateFloatingQuantizedField(const ReplicationSchema &, std::uint16_t,
                               const FloatingQuantization &, const double &) noexcept;
[[nodiscard]] NEXORA_NETWORK_API QuantizedFieldError
ValidateFloatingQuantizedField(const ReplicationSchema &, std::uint16_t,
                               const FloatingQuantization &, const std::array<float, 3> &) noexcept;
// Known Bytes field only. Finite in-range input: nearest((value-min)*levels/(max-min)),
// levels=2^bits-1, ties greater. No clamp. Exact integer rational arithmetic, no FP environment
// dependency or compiler-specific wide integers. Constants accept only their endpoint/code0.
// Payload: ceil(bits/8) canonical LE bytes per component, zero padding, XYZ order for float3.
// Reconstruction rounds the exact rational min+code*(max-min)/levels to IEEE nearest-even;
// quantized zero is canonical positive zero. Quantization is lossy; subnormal source inputs work.
// Invalid schema/options => InvalidSchema; missing/non-Bytes field => InvalidField;
// nonfinite/out-of-range source => OutOfRange; wrong wire/length/padding/code => Malformed.
// Synchronous borrowed inputs, caller-serialized outputs; no cache/worker/callback/IO/World.
// Encode stages one owning payload allocation (max7 scalar/9 vector bytes) before nonthrowing move;
// failures/exceptions preserve old output. Decode allocates nothing and stages the whole output.
[[nodiscard]] NEXORA_NETWORK_API QuantizedFieldError
EncodeFloatingQuantizedField(const ReplicationSchema &, std::uint16_t, const FloatingQuantization &,
                             const float &, SnapshotField &);
[[nodiscard]] NEXORA_NETWORK_API QuantizedFieldError
EncodeFloatingQuantizedField(const ReplicationSchema &, std::uint16_t, const FloatingQuantization &,
                             const double &, SnapshotField &);
[[nodiscard]] NEXORA_NETWORK_API QuantizedFieldError
EncodeFloatingQuantizedField(const ReplicationSchema &, std::uint16_t, const FloatingQuantization &,
                             const std::array<float, 3> &, SnapshotField &);
[[nodiscard]] NEXORA_NETWORK_API QuantizedFieldError DecodeFloatingQuantizedField(
    const ReplicationSchema &, const SnapshotField &, const FloatingQuantization &, float &);
[[nodiscard]] NEXORA_NETWORK_API QuantizedFieldError DecodeFloatingQuantizedField(
    const ReplicationSchema &, const SnapshotField &, const FloatingQuantization &, double &);
[[nodiscard]] NEXORA_NETWORK_API QuantizedFieldError
DecodeFloatingQuantizedField(const ReplicationSchema &, const SnapshotField &,
                             const FloatingQuantization &, std::array<float, 3> &);
} // namespace nexora::network
