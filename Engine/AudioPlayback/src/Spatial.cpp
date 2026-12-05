#include "Nexora/AudioPlayback/Spatial.h"
#include <algorithm>
#include <cmath>
#include <numbers>
namespace nexora::runtime::audio {
namespace {
// Double intermediates preserve direction/distance for the bounded world-coordinate range.
struct D3 {
  double x{}, y{}, z{};
};
D3 Double(math::Vector3 v) noexcept { return {v.x, v.y, v.z}; }
D3 Subtract(D3 a, D3 b) noexcept { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
double Dot(D3 a, D3 b) noexcept { return a.x * b.x + a.y * b.y + a.z * b.z; }
double Length(D3 v) noexcept { return std::hypot(v.x, v.y, v.z); }
D3 Scale(D3 v, double s) noexcept { return {v.x * s, v.y * s, v.z * s}; }
D3 Cross(D3 a, D3 b) noexcept {
  return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
bool Bound(math::Vector3 v, double limit) noexcept {
  return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z) &&
         std::abs(double(v.x)) <= limit && std::abs(double(v.y)) <= limit &&
         std::abs(double(v.z)) <= limit;
}
bool Range(float v, float low, float high) noexcept {
  return std::isfinite(v) && v >= low && v <= high;
}
std::optional<D3> Unit(math::Vector3 v) noexcept {
  if (!Bound(v, 1e6))
    return {};
  const auto length = Length(Double(v));
  if (length < 1e-6)
    return {};
  return Scale(Double(v), 1 / length);
}
} // namespace
std::optional<SpatialMix> ResolveSpatial(const SpatialListener &listener,
                                         const SpatialEmitter &emitter) noexcept {
  if (!Bound(listener.position, 1e9) || !Bound(emitter.position, 1e9) ||
      !Bound(listener.velocity, 10000) || !Bound(emitter.velocity, 10000) ||
      !Range(listener.speed_of_sound, 1, 10000) ||
      !Range(emitter.reference_distance, .001F, 1e6F) ||
      !Range(emitter.maximum_distance, emitter.reference_distance, 1e9F) ||
      emitter.maximum_distance <= emitter.reference_distance || !Range(emitter.rolloff, 0, 16) ||
      !Range(emitter.cone_inner_degrees, 0, 360) ||
      !Range(emitter.cone_outer_degrees, emitter.cone_inner_degrees, 360) ||
      !Range(emitter.cone_outer_gain, 0, 1) || !Range(emitter.doppler_factor, 0, 8))
    return {};
  const auto forward = Unit(listener.forward), up = Unit(listener.up),
             source = Unit(emitter.forward);
  if (!forward || !up || !source)
    return {};
  auto right = Cross(*up, *forward);
  const auto right_length = Length(right);
  if (right_length < 1e-6)
    return {};
  right = Scale(right, 1 / right_length);
  const auto displacement = Subtract(Double(emitter.position), Double(listener.position));
  const auto distance = Length(displacement);
  double pan = 0, attenuation = 1, rate = 1;
  if (distance > 0) {
    const auto direction = Scale(displacement, 1 / distance);
    pan = std::clamp(Dot(direction, right), -1., 1.);
    const double d = std::max(distance, double(emitter.reference_distance));
    attenuation =
        distance >= emitter.maximum_distance
            ? 0
            : emitter.reference_distance /
                  (emitter.reference_distance + emitter.rolloff * (d - emitter.reference_distance));
    const double angle =
        std::acos(std::clamp(-Dot(*source, direction), -1., 1.)) * 180 / std::numbers::pi;
    const double inner = double(emitter.cone_inner_degrees) * .5,
                 outer = double(emitter.cone_outer_degrees) * .5;
    if (angle > inner) {
      const double blend =
          outer == inner ? 1 : std::clamp((angle - inner) / (outer - inner), 0., 1.);
      attenuation *= 1 + (double(emitter.cone_outer_gain) - 1) * blend;
    }
    const double c = listener.speed_of_sound;
    const double listener_radial = std::clamp(
        Dot(Double(listener.velocity), direction) * emitter.doppler_factor, -.9 * c, .9 * c);
    const double emitter_radial = std::clamp(
        Dot(Double(emitter.velocity), direction) * emitter.doppler_factor, -.9 * c, .9 * c);
    rate = std::clamp((c + listener_radial) / (c + emitter_radial), .25, 4.);
  }
  const double left = std::sqrt((1 - pan) * .5), right_gain = std::sqrt((1 + pan) * .5);
  return SpatialMix{distance,
                    static_cast<float>(attenuation),
                    static_cast<float>(pan),
                    static_cast<float>(left * attenuation),
                    static_cast<float>(right_gain * attenuation),
                    rate};
}
} // namespace nexora::runtime::audio
