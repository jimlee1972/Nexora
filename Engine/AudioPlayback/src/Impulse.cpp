#include "Nexora/AudioPlayback/Impulse.h"
#include "Nexora/Runtime/Wave.h"
#include <algorithm>
#include <array>
#include <cmath>
namespace nexora::runtime::audio {
namespace {
bool Options(const ImpulseReadOptions &o) noexcept {
  return o.sample_rate >= 8000 && o.sample_rate <= 192000 && o.maximum_frames &&
         o.maximum_frames <= MaximumDspImpulseFrames && o.maximum_channels >= 1 &&
         o.maximum_channels <= 2 && o.maximum_encoded_bytes >= 44 &&
         o.maximum_encoded_bytes <= MaximumImpulseEncodedBytes && std::isfinite(o.wet) &&
         o.wet >= 0 && o.wet <= 1;
}
bool Path(std::string_view path) noexcept {
  return !path.empty() && path.size() <= 1024 &&
         std::ranges::all_of(path, [](unsigned char c) { return c >= 32 && c != 127; });
}
ImpulseReadError ReadError(core::ReadResult::Status status) noexcept {
  switch (status) {
  case core::ReadResult::Status::InvalidPath:
    return ImpulseReadError::InvalidPath;
  case core::ReadResult::Status::NotFound:
    return ImpulseReadError::NotFound;
  case core::ReadResult::Status::Cancelled:
    return ImpulseReadError::Cancelled;
  default:
    return ImpulseReadError::IoError;
  }
}
} // namespace
std::optional<ImpulseRequestFootprint>
InspectImpulseRequest(const DspImpulseRequest &request) noexcept {
  if (!Options(request.read) || !Path(request.virtual_path))
    return {};
  const auto convolution =
      DspConvolutionPayloadBytes(request.read.maximum_frames, request.read.maximum_channels);
  const std::array<DspGraphNode, 1> nodes{{{request.node_id, DspGain{}}}};
  const std::array<DspGraphEdge, 2> edges{
      {{0, request.node_id}, {request.node_id, DspGraphOutput}}};
  const auto graph =
      DspGraph::Inspect(request.read.sample_rate, nodes, edges, request.graph_limits);
  if (!graph || !convolution || *convolution > request.graph_limits.maximum_convolution_bytes)
    return {};
  return ImpulseRequestFootprint{
      sizeof(DspGraphNode) + 2 * sizeof(DspGraphEdge) + request.virtual_path.size() +
          request.read.maximum_encoded_bytes + 1 +
          std::size_t(request.read.maximum_frames) * request.read.maximum_channels * sizeof(float),
      graph->scratch_bytes + *convolution};
}
ImpulseReadResult DecodeImpulseWave(std::span<const std::byte> bytes, ImpulseReadOptions options,
                                    const core::CancellationToken &token) {
  if (token.IsCancellationRequested())
    return {ImpulseReadError::Cancelled, {}};
  if (!Options(options))
    return {ImpulseReadError::InvalidInput, {}};
  if (bytes.size() > options.maximum_encoded_bytes)
    return {ImpulseReadError::Capacity, {}};
  const auto view = InspectWave(bytes, options.maximum_encoded_bytes);
  if (!view)
    return {ImpulseReadError::InvalidWave, {}};
  if (view->SampleRate() != options.sample_rate)
    return {ImpulseReadError::UnsupportedRate, {}};
  if (view->Frames() > options.maximum_frames || view->Channels() > options.maximum_channels)
    return {ImpulseReadError::Capacity, {}};
  auto samples = view->CopySamples(16);
  if (token.IsCancellationRequested())
    return {ImpulseReadError::Cancelled, {}};
  if (!samples)
    return {ImpulseReadError::InvalidWave, {}};
  return {ImpulseReadError::None,
          DspConvolution{view->SampleRate(), view->Channels(), std::move(*samples), options.wet}};
}
ImpulseReadResult ReadImpulseWave(const core::VirtualFileSystem &files, std::string_view path,
                                  ImpulseReadOptions options,
                                  const core::CancellationToken &token) {
  if (token.IsCancellationRequested())
    return {ImpulseReadError::Cancelled, {}};
  if (!Options(options) || !Path(path))
    return {ImpulseReadError::InvalidInput, {}};
  auto read = files.ReadRange(path, 0, options.maximum_encoded_bytes + 1);
  if (token.IsCancellationRequested())
    return {ImpulseReadError::Cancelled, {}};
  if (read.status != core::ReadResult::Status::Completed)
    return {ReadError(read.status), {}};
  return DecodeImpulseWave(read.bytes, options, token);
}
} // namespace nexora::runtime::audio
