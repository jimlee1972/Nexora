#include "Convolution.h"
#include <algorithm>
#include <cmath>
#include <numbers>
namespace nexora::runtime::audio::detail {
std::size_t Convolution::PayloadBytes(const DspConvolution &c) noexcept {
  return PayloadBytes(c.impulse.size() / c.channels, c.channels);
}
std::size_t Convolution::PayloadBytes(std::size_t frames, std::uint32_t channels) noexcept {
  const auto parts = frames > Block ? (frames - 1) / Block : 0;
  return parts * Transform * (channels + 2) * sizeof(Complex) + 5 * Block * 2 * sizeof(double) +
         2 * Transform * sizeof(Complex) + Block * sizeof(Complex) +
         Transform * sizeof(std::uint8_t);
}
Convolution::Convolution(const DspConvolution &c)
    : channels_(c.channels), head_size_(std::min(c.impulse.size() / c.channels, Block)),
      partitions_(
          c.impulse.size() / c.channels > Block ? (c.impulse.size() / c.channels - 1) / Block : 0),
      spectra_(channels_ * partitions_ * Transform), history_(2 * partitions_ * Transform) {
  for (std::size_t i = 0; i < Transform; ++i) {
    std::size_t n = i, reverse = 0;
    for (unsigned bit = 0; bit < 7; ++bit) {
      reverse = (reverse << 1) | (n & 1);
      n >>= 1;
    }
    reversed_[i] = static_cast<std::uint8_t>(reverse);
  }
  for (std::size_t k = 0; k < Block; ++k) {
    const double angle = -2 * std::numbers::pi * double(k) / Transform;
    roots_[k] = {std::cos(angle), std::sin(angle)};
  }
  for (std::size_t channel = 0; channel < 2; ++channel)
    for (std::size_t i = 0; i < head_size_; ++i)
      coefficients_[i * 2 + channel] = c.impulse[i * channels_ + (channels_ == 1 ? 0 : channel)];
  const auto frames = c.impulse.size() / channels_;
  for (std::size_t channel = 0; channel < channels_; ++channel)
    for (std::size_t part = 0; part < partitions_; ++part) {
      buffer_.fill({});
      for (std::size_t i = 0; i < Block; ++i) {
        const auto sample = (part + 1) * Block + i;
        if (sample < frames)
          buffer_[i] = c.impulse[sample * channels_ + channel];
      }
      Fft(buffer_, false);
      std::copy(buffer_.begin(), buffer_.end(),
                spectra_.begin() + (channel * partitions_ + part) * Transform);
    }
}
void Convolution::Fft(std::array<Complex, Transform> &values, bool inverse) noexcept {
  for (std::size_t i = 0; i < Transform; ++i)
    if (i < reversed_[i])
      std::swap(values[i], values[reversed_[i]]);
  for (std::size_t length = 2; length <= Transform; length *= 2)
    for (std::size_t first = 0; first < Transform; first += length)
      for (std::size_t k = 0; k < length / 2; ++k) {
        auto root = roots_[k * Transform / length];
        if (inverse)
          root = std::conj(root);
        const auto a = values[first + k], b = root * values[first + k + length / 2];
        values[first + k] = a + b;
        values[first + k + length / 2] = a - b;
      }
  if (inverse)
    for (auto &v : values)
      v /= double(Transform);
}
void Convolution::Complete() noexcept {
  for (std::size_t channel = 0; channel < 2; ++channel) {
    buffer_.fill({});
    for (std::size_t i = 0; i < Block; ++i)
      buffer_[i] = input_[i * 2 + channel];
    Fft(buffer_, false);
    std::copy(buffer_.begin(), buffer_.end(),
              history_.begin() + (channel * partitions_ + block_head_) * Transform);
    sum_.fill({});
    for (std::size_t part = 0; part < partitions_; ++part) {
      const auto past = (block_head_ + partitions_ - part) % partitions_;
      const auto history = (channel * partitions_ + past) * Transform;
      const auto impulse = ((channels_ == 1 ? 0 : channel) * partitions_ + part) * Transform;
      for (std::size_t k = 0; k < Transform; ++k)
        sum_[k] += history_[history + k] * spectra_[impulse + k];
    }
    Fft(sum_, true);
    for (std::size_t i = 0; i < Block; ++i) {
      output_[i * 2 + channel] = sum_[i].real() + overlap_[i * 2 + channel];
      overlap_[i * 2 + channel] = sum_[i + Block].real();
    }
  }
  block_head_ = (block_head_ + 1) % partitions_;
}
std::array<double, 2> Convolution::Tick(double left, double right) noexcept {
  input_[position_ * 2] = ring_[position_ * 2] = left;
  input_[position_ * 2 + 1] = ring_[position_ * 2 + 1] = right;
  std::array<double, 2> result{};
  for (std::size_t channel = 0; channel < 2; ++channel) {
    result[channel] = output_[position_ * 2 + channel];
    auto at = position_;
    for (std::size_t tap = 0; tap < head_size_; ++tap) {
      result[channel] += coefficients_[tap * 2 + channel] * ring_[at * 2 + channel];
      at = at ? at - 1 : Block - 1;
    }
  }
  if (++position_ == Block) {
    position_ = 0;
    if (partitions_)
      Complete();
  }
  return result;
}
void Convolution::Reset() noexcept {
  position_ = block_head_ = 0;
  ring_.fill(0);
  input_.fill(0);
  output_.fill(0);
  overlap_.fill(0);
  buffer_.fill({});
  sum_.fill({});
  std::ranges::fill(history_, Complex{});
}
} // namespace nexora::runtime::audio::detail
