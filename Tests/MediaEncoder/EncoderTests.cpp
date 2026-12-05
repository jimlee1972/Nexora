#include "Nexora/MediaEncoder/Capture.h"
#include <bit>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <future>
#include <iostream>
#include <limits>
#include <numbers>
#include <stdexcept>
#include <string_view>
#include <tuple>
using namespace nexora;
using namespace nexora::media;
using namespace std::chrono_literals;
namespace {
void Require(bool ok, const char *message) {
  if (!ok)
    throw std::runtime_error(message);
}
CpuCaptureInput Input(unsigned rate = 0, unsigned channels = 0, unsigned width = 64,
                      unsigned height = 48) {
  CpuCaptureInput v;
  v.clip = 71;
  v.width = width;
  v.height = height;
  v.frames_per_second = 8;
  for (unsigned frame = 0; frame < 8; ++frame) {
    std::vector<std::byte> rgba(width * height * 4);
    for (unsigned y = 0; y < height; ++y)
      for (unsigned x = 0; x < width; ++x) {
        const bool marker = y >= 16 && y < 32 && x >= 8 + 4 * frame && x < 24 + 4 * frame;
        const auto at = (y * width + x) * 4;
        rgba[at] = std::byte(marker ? 0 : 255);
        rgba[at + 1] = std::byte(marker ? 255 : 0);
        rgba[at + 2] = std::byte{0};
        rgba[at + 3] = std::byte{255};
      }
    v.rgba.push_back(std::move(rgba));
  }
  v.audio_rate = rate;
  v.audio_channels = channels;
  for (unsigned i = 0; i < rate; ++i)
    for (unsigned c = 0; c < channels; ++c)
      v.pcm.push_back(static_cast<float>(
          (c ? .15 : .2) * std::sin(2 * std::numbers::pi * (c ? 660 : 440) * i / rate)));
  return v;
}
void Complete(const EncodedCaptureClip &out, unsigned rate = 0, unsigned channels = 0,
              unsigned width = 64, unsigned height = 48) {
  Require(out.clip == 71 && out.width == width && out.height == height &&
              out.frames_per_second == 8 && out.video_frames == 8 &&
              out.video_encoder == "libx264" && out.audio_rate == rate &&
              out.audio_channels == channels && out.audio_sample_frames == rate &&
              out.audio_encoder == (rate ? "aac" : "") && out.mp4.size() > 128 &&
              out.mp4.size() <= 16U * 1024U * 1024U,
          "actual complete native capture metadata");
  Require(out.mp4[4] == std::byte{'f'} && out.mp4[5] == std::byte{'t'} &&
              out.mp4[6] == std::byte{'y'} && out.mp4[7] == std::byte{'p'},
          "actual owning ISO MP4 header");
}
void Versions() {
  std::cout << "CAPTURE_FFMPEG_RUNTIME";
  for (auto v : EncoderLibraryVersions())
    std::cout << ' ' << (v >> 16) << '.' << ((v >> 8) & 255) << '.' << (v & 255);
  std::cout << '\n';
}
void Cpu() {
  Versions();
  for (const auto [rate, channels] :
       {std::pair{0U, 0U}, std::pair{44100U, 1U}, std::pair{48000U, 2U}}) {
    auto v = Input(rate, channels);
    auto result = EncodeCaptureClip(v);
    Require(result.error == CaptureEncodeError::None && result.output,
            "actual libx264/AAC mux/drain");
    v.rgba.clear();
    v.pcm.clear();
    Complete(*result.output, rate, channels);
  }
  const auto v = Input();
  auto small = EncodeCaptureClip(v, {64});
  Require(small.error == CaptureEncodeError::Capacity && !small.output,
          "bounded native AVIO refuses partial header/trailer output");
  const auto refuse = [](const CpuCaptureInput &bad) {
    const auto r = EncodeCaptureClip(bad);
    Require(r.error == CaptureEncodeError::InvalidInput && !r.output,
            "strict capture input no partial publication");
  };
  auto bad = v;
  bad.clip = 0;
  refuse(bad);
  bad = v;
  bad.epoch = 0;
  refuse(bad);
  bad = v;
  bad.width = 63;
  refuse(bad);
  bad = v;
  bad.frames_per_second = 0;
  refuse(bad);
  bad = v;
  bad.rgba.resize(121);
  refuse(bad);
  bad = v;
  bad.rgba[0].pop_back();
  refuse(bad);
  bad = v;
  bad.rgba[0][3] = std::byte{0};
  refuse(bad);
  bad = v;
  bad.audio_rate = 48000;
  refuse(bad);
  bad = Input(44100, 1);
  bad.pcm.pop_back();
  refuse(bad);
  bad = Input(48000, 2);
  bad.pcm[0] = std::numeric_limits<float>::quiet_NaN();
  refuse(bad);
  bad = Input(48000, 2);
  bad.pcm[0] = 1.01F;
  refuse(bad);
  auto invalid_limit = EncodeCaptureClip(v, {0});
  Require(invalid_limit.error == CaptureEncodeError::InvalidInput && !invalid_limit.output,
          "invalid output quota");
  core::CancellationSource cancellation;
  cancellation.Cancel();
  auto cancelled = EncodeCaptureClip(v, {}, cancellation.Token());
  Require(cancelled.error == CaptureEncodeError::Cancelled && !cancelled.output,
          "pre-cancelled native clip publishes nothing");
  std::cout
      << "CAPTURE_ENCODER_CPU rgba=1 h264_aac=1 native_mux=1 drain=1 quota=1 reject=1 owning=1\n";
}
struct Gate final {
  struct Shared {
    std::promise<void> entered, release;
  };
  std::shared_ptr<Shared> state{std::make_shared<Shared>()};
  core::JobHandle handle;
  bool sent{};
  explicit Gate(core::JobSystem &jobs) {
    const auto ready = state->release.get_future().share();
    core::JobDescriptor d;
    d.function = [state = state, ready](const auto &) {
      state->entered.set_value();
      Require(ready.wait_for(10s) == std::future_status::ready,
              "actual encoder worker gate deadline");
    };
    handle = jobs.Submit(std::move(d));
    Require(state->entered.get_future().wait_for(5s) == std::future_status::ready,
            "actual encoder gate entered");
  }
  void Send() {
    if (!sent) {
      state->release.set_value();
      sent = true;
    }
  }
  ~Gate() { Send(); }
};
void Jobs() {
  auto v = Input(48000, 2);
  core::JobSystem jobs(1);
  CaptureClipEncoder encoder;
  Require(!encoder.Begin(jobs, v) && !encoder.Active() &&
              encoder.State() == CaptureEncoderState::Idle && v.rgba.size() == 8,
          "stopped pool preserves caller input and live owner");
  jobs.Start();
  {
    Gate gate(jobs);
    Require(encoder.Begin(jobs, v) && encoder.Active() && !encoder.Collect() &&
                !encoder.Begin(jobs, v) && gate.handle.Status() == core::JobStatus::Running,
            "one real queued encoder; collection never waits");
    v.rgba.clear();
    v.pcm.clear();
    gate.Send();
    jobs.Stop();
  }
  Require(encoder.Collect() && encoder.State() == CaptureEncoderState::Ready,
          "actual native output ready");
  jobs.Start();
  Require(!encoder.Begin(jobs, Input()), "unconsumed ready clip owns slot with a running pool");
  auto output = encoder.Take();
  Require(output.has_value(), "owning async native result");
  Complete(*output, 48000, 2);
  v = Input();
  {
    Gate gate(jobs);
    Require(encoder.Begin(jobs, v) && encoder.Reset(2) && encoder.Active() && !encoder.Reset(2),
            "strict newer epoch cancels actual queued work");
    auto fresh = v;
    fresh.epoch = 2;
    Require(!encoder.Begin(jobs, fresh) && !encoder.Collect(),
            "cancelled slot cannot be reused before actual terminal collect");
    gate.Send();
    jobs.Stop();
  }
  Require(encoder.Collect() && encoder.State() == CaptureEncoderState::Cancelled && !encoder.Take(),
          "old queued epoch cannot publish");
  v.epoch = 2;
  jobs.Start();
  Require(encoder.Begin(jobs, v), "fresh real encoder request");
  jobs.Stop();
  Require(encoder.Reset(3) && encoder.Collect() &&
              encoder.Error() == CaptureEncodeError::Cancelled && !encoder.Take(),
          "reset wins even after native completion before collection");
  v.epoch = 3;
  jobs.Start();
  Require(encoder.Begin(jobs, v), "current epoch native encode");
  jobs.Stop();
  Require(encoder.Collect() && encoder.State() == CaptureEncoderState::Ready, "new epoch ready");
  encoder.Cancel();
  Require(!encoder.Take(), "ready clip cancellation");
  jobs.Start();
  CaptureClipEncoder limited({64});
  v.epoch = 1;
  Require(limited.Begin(jobs, v), "real worker memory-writer quota");
  jobs.Stop();
  Require(limited.Collect() && limited.State() == CaptureEncoderState::Failed &&
              limited.Error() == CaptureEncodeError::Capacity && !limited.Take(),
          "native worker failure has no partial clip");
  jobs.Start();
  {
    Gate gate(jobs);
    {
      CaptureClipEncoder retired;
      Require(retired.Begin(jobs, v), "owner retirement with actual queued native work");
    }
    Require(gate.handle.Status() == core::JobStatus::Running,
            "owner teardown does not join the borrowed worker");
    gate.Send();
    jobs.Stop();
  }
  Complete(*output, 48000, 2);
  std::cout << "CAPTURE_ENCODER_JOBS actual_core=1 copied=1 epochs=1 cancelled_slot=1 "
               "late_reject=1 quota_failure=1 teardown=1\n";
}
void Write(const std::filesystem::path &path, const std::vector<std::byte> &bytes) {
  std::ofstream out(path, std::ios::binary);
  if (!bytes.empty())
    out.write(reinterpret_cast<const char *>(bytes.data()),
              static_cast<std::streamsize>(bytes.size()));
  Require(bool(out), "write actual native encoder evidence");
}
void Export(const std::filesystem::path &root) {
  Versions();
  std::filesystem::create_directories(root);
  std::ofstream facts(root / "authored.json");
  facts << "{\"cases\":[";
  bool comma = false;
  for (const auto [rate, channels, width, height] :
       {std::tuple{0U, 0U, 64U, 48U}, std::tuple{44100U, 1U, 64U, 48U},
        std::tuple{48000U, 2U, 64U, 48U}, std::tuple{0U, 0U, 66U, 50U}}) {
    const auto v = Input(rate, channels, width, height);
    auto result = EncodeCaptureClip(v);
    Require(result.error == CaptureEncodeError::None && result.output, "actual native clip export");
    Complete(*result.output, rate, channels, width, height);
    const auto name = rate ? "av-" + std::to_string(rate) : width == 64 ? "video" : "stride";
    Write(root / (name + ".mp4"), result.output->mp4);
    std::vector<std::byte> pixels;
    for (const auto &frame : v.rgba)
      pixels.insert(pixels.end(), frame.begin(), frame.end());
    Write(root / (name + "-authored.rgba"), pixels);
    std::vector<std::byte> pcm;
    for (float f : v.pcm) {
      const auto bits = std::bit_cast<std::uint32_t>(f);
      for (unsigned b = 0; b < 4; ++b)
        pcm.push_back(static_cast<std::byte>((bits >> (8 * b)) & 255U));
    }
    Write(root / (name + "-authored.f32"), pcm);
    if (comma)
      facts << ',';
    comma = true;
    facts << "{\"name\":\"" << name << "\",\"width\":" << width << ",\"height\":" << height
          << ",\"fps\":8,\"frames\":8,\"rate\":" << rate << ",\"channels\":" << channels
          << ",\"samples\":" << rate << ",\"video_encoder\":\"" << result.output->video_encoder
          << "\",\"audio_encoder\":\"" << result.output->audio_encoder << "\"}";
  }
  facts << "]}\n";
  Require(bool(facts), "authored independent oracle facts");
}
} // namespace
int main(int argc, char **argv) {
  try {
    if (argc == 2 && std::string_view(argv[1]) == "--jobs")
      Jobs();
    else if (argc == 3 && std::string_view(argv[1]) == "--export")
      Export(argv[2]);
    else
      Cpu();
  } catch (const std::exception &e) {
    std::cerr << e.what() << '\n';
    return 1;
  }
}
