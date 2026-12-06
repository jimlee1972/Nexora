#pragma once
#include <cstdint>
namespace nexora::network {
struct RpcAdmissionRate final {
  std::uint32_t per_second{}, burst{};
  friend bool operator==(const RpcAdmissionRate &, const RpcAdmissionRate &) = default;
};
struct RpcAdmissionRule final {
  std::uint16_t method{}; // Zero is the per-stream aggregate; others must be registered methods.
  RpcAdmissionRate calls, bytes;
  friend bool operator==(const RpcAdmissionRule &, const RpcAdmissionRule &) = default;
};
struct RpcAdmissionState final {
  std::uint16_t method{};
  std::uint32_t call_credits{}, byte_credits{};
  std::uint16_t call_fraction{}, byte_fraction{};   // Thousandths,0..999; zero when full.
  std::uint64_t admitted_calls{}, admitted_bytes{}; // Saturating epoch-local admission counters.
  friend bool operator==(const RpcAdmissionState &, const RpcAdmissionState &) = default;
};
} // namespace nexora::network
