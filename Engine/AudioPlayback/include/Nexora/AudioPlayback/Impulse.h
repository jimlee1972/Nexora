#pragma once
#include "Nexora/AudioPlayback/Dsp.h"
#include "Nexora/Core/Vfs.h"
namespace nexora::runtime::audio {
inline constexpr std::size_t MaximumImpulseEncodedBytes = 4U * 1024U * 1024U;
enum class ImpulseReadError : std::uint8_t {
  None,
  InvalidInput,
  InvalidPath,
  NotFound,
  IoError,
  Capacity,
  UnsupportedRate,
  InvalidWave,
  Cancelled
};
struct ImpulseReadOptions final {
  std::uint32_t sample_rate{48000}, maximum_frames{65536}, maximum_channels{2};
  std::size_t maximum_encoded_bytes{1024U * 1024U};
  float wet{1};
};
struct ImpulseReadResult final {
  ImpulseReadError error{ImpulseReadError::None};
  std::optional<DspConvolution> response;
};
struct DspImpulseRequest final {
  std::string virtual_path;
  ImpulseReadOptions read;
  std::uint32_t node_id{1};
  DspGraphLimits graph_limits;
};
struct ImpulseRequestFootprint final {
  std::size_t input_bytes{}, prepared_bytes{};
};
// Bounded shared-WAV decode. Read uses one owning VFS range snapshot, at most limit+1 bytes.
// Cancellation is cooperative around read/decode; neither function opens an output device.
[[nodiscard]] NEXORA_AUDIO_PLAYBACK_API ImpulseReadResult
DecodeImpulseWave(std::span<const std::byte> bytes, ImpulseReadOptions options = {},
                  const core::CancellationToken &token = {});
[[nodiscard]] NEXORA_AUDIO_PLAYBACK_API ImpulseReadResult
ReadImpulseWave(const core::VirtualFileSystem &files, std::string_view virtual_path,
                ImpulseReadOptions options = {}, const core::CancellationToken &token = {});
// Pure worst-case reservation for SubmitImpulse; no file IO, allocation or FFT.
[[nodiscard]] NEXORA_AUDIO_PLAYBACK_API std::optional<ImpulseRequestFootprint>
InspectImpulseRequest(const DspImpulseRequest &request) noexcept;
} // namespace nexora::runtime::audio
