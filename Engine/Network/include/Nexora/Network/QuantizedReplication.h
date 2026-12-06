#pragma once
#include "Nexora/Network/Replication.h"
namespace nexora::network {
enum class QuantizedFieldError : std::uint8_t {
  None,
  InvalidSchema,
  InvalidField,
  OutOfRange,
  Malformed
};
// Opt-in integer scalar codec; synchronous borrowed immutable schema, caller-serialized outputs.
// Known Signed/Unsigned numeric field with quantization bits1..63, ordered int64 bounds;
// Unsigned requires nonnegative minimum. Values outside bounds refuse, never clamp.
// code=nearest((value-min)*(2^bits-1)/(max-min)); ties go toward the greater value.
// Reconstruction uses the same nearest rule. Constant intervals encode/decode only code0.
// Exact ceil(bits/8) little-endian bytes, unused high bits zero; no implicit PRSN/NDLT changes.
// No floating point, compiler-specific128-bit arithmetic, retained state, I/O, callbacks or World.
// Encode allocates at most8 payload bytes; error/exception preserves output, identical inputs
// retry.
[[nodiscard]] NEXORA_NETWORK_API QuantizedFieldError EncodeQuantizedField(const ReplicationSchema &,
                                                                          std::uint16_t field,
                                                                          std::int64_t value,
                                                                          SnapshotField &output);
// Decode performs no allocation; wrong ID/type/length/padding/noncanonical constant refuses and
// leaves output untouched. Matching schema/session identity is established by the enclosing wire.
[[nodiscard]] NEXORA_NETWORK_API QuantizedFieldError DecodeQuantizedField(const ReplicationSchema &,
                                                                          const SnapshotField &,
                                                                          std::int64_t &output);
} // namespace nexora::network
