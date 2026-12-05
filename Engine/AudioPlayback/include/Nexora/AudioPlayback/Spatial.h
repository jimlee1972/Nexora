#pragma once
#include "Nexora/AudioPlayback/Dsp.h"
#include "Nexora/Math/Math.h"
namespace nexora::runtime::audio {
struct SpatialListener final {
  math::Vector3 position{}, velocity{}, forward{0, 0, 1}, up{0, 1, 0};
  float speed_of_sound{343}; // World units are meters and seconds.
};
struct SpatialEmitter final {
  math::Vector3 position{}, velocity{}, forward{0, 0, 1};
  float reference_distance{1}, maximum_distance{10000}, rolloff{1};
  float cone_inner_degrees{360}, cone_outer_degrees{360}, cone_outer_gain{1};
  float doppler_factor{1};
};
struct SpatialMix final {
  double distance{};
  float attenuation{1}, pan{}, left{}, right{};
  double rate{1};
};
// Pure finite/bounded coefficient resolution. +Z forward/+Y up gives +X right; coincident
// points center with unity distance/cone/Doppler. Does not retain pointers or access devices.
[[nodiscard]] NEXORA_AUDIO_PLAYBACK_API std::optional<SpatialMix>
ResolveSpatial(const SpatialListener &listener, const SpatialEmitter &emitter) noexcept;
} // namespace nexora::runtime::audio
