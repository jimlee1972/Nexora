#pragma once
#include "Nexora/AudioPlayback/Dsp.h"
#include <array>
#include <complex>
#include <vector>
namespace nexora::runtime::audio::detail {
// Private owning zero-latency direct-head/uniform partitioned-tail kernel. No external FFT SDK.
class Convolution final {
public:
  static constexpr std::size_t Block = 64, Transform = Block * 2;
  static std::size_t PayloadBytes(const DspConvolution &config) noexcept;
  static std::size_t PayloadBytes(std::size_t frames, std::uint32_t channels) noexcept;
  explicit Convolution(const DspConvolution &config);
  std::array<double, 2> Tick(double left, double right) noexcept;
  void Reset() noexcept;

private:
  using Complex = std::complex<double>;
  std::size_t channels_{}, head_size_{}, partitions_{}, position_{}, block_head_{};
  std::array<double, Block * 2> coefficients_{}, ring_{}, input_{}, output_{}, overlap_{};
  std::array<Complex, Transform> buffer_{}, sum_{};
  std::array<Complex, Block> roots_{};
  std::array<std::uint8_t, Transform> reversed_{};
  std::vector<Complex> spectra_, history_;
  void Fft(std::array<Complex, Transform> &values, bool inverse) noexcept;
  void Complete() noexcept;
};
} // namespace nexora::runtime::audio::detail
