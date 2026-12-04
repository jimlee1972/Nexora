#include "Nexora/MediaDecoder/Audio.h"
#include "Nexora/Runtime/GameplayAudio.h"
#include <algorithm>
#include <bit>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <future>
#include <iostream>
#include <limits>
#include <stdexcept>

using namespace nexora::media;
using namespace std::chrono_literals;
namespace {
void Require(bool value, const char *message) {
  if (!value)
    throw std::runtime_error(message);
}
std::vector<std::byte> Read(const std::filesystem::path &path) {
  std::ifstream f(path, std::ios::binary | std::ios::ate);
  Require(f.good(), "actual fixture exists");
  const auto n = f.tellg();
  Require(n > 0 && n < 1024 * 1024, "bounded fixture bytes");
  std::vector<std::byte> bytes(static_cast<std::size_t>(n));
  f.seekg(0);
  f.read(reinterpret_cast<char *>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
  Require(f.good(), "complete fixture read");
  return bytes;
}
EncodedSegment Input(const std::filesystem::path &root, const std::string &name = "stereo") {
  return {{1, 1, 0, 0, 7.25, 2}, Read(root / (name + "-init.mp4")), Read(root / (name + "-0.m4s"))};
}
std::vector<float> Reference(const std::filesystem::path &root, const std::string &name) {
  const auto bytes = Read(root / (name + "-reference.f32"));
  Require(bytes.size() % 4 == 0, "CLI float32 reference framing");
  std::vector<float> samples;
  for (std::size_t i = 0; i < bytes.size(); i += 4) {
    std::uint32_t bits = 0;
    for (unsigned byte = 0; byte < 4; ++byte)
      bits |= std::to_integer<std::uint32_t>(bytes[i + byte]) << (byte * 8);
    samples.push_back(std::bit_cast<float>(bits));
  }
  return samples;
}
void Compare(const CpuAudioSegment &segment, const std::vector<float> &reference) {
  Require(segment.samples.size() == reference.size() && !reference.empty(),
          "actual decoded sample count matches separate CLI reference");
  std::uint64_t clipped = 0;
  for (std::size_t i = 0; i < reference.size(); ++i) {
    Require(std::isfinite(reference[i]) && std::isfinite(segment.samples[i]), "finite native PCM");
    Require(std::abs(segment.samples[i] - std::clamp(reference[i], -1.F, 1.F)) <= 1e-6F,
            "every native normalized sample matches independent CLI decode");
    clipped += reference[i] < -1 || reference[i] > 1 ? 1 : 0;
  }
  Require(segment.clipped_samples == clipped, "explicit clipping count matches CLI samples");
}
double Tone(const CpuAudioSegment &segment, std::uint32_t channel, double frequency) {
  constexpr double pi = 3.14159265358979323846;
  double sine = 0, cosine = 0;
  const auto frames = segment.samples.size() / segment.channels;
  for (std::size_t i = 0; i < frames; ++i) {
    const auto angle = 2 * pi * frequency * static_cast<double>(i) / segment.sample_rate;
    const auto value = segment.samples[i * segment.channels + channel];
    sine += value * std::sin(angle);
    cosine += value * std::cos(angle);
  }
  return 2 * std::hypot(sine, cosine) / static_cast<double>(frames);
}
void Cpu(const std::filesystem::path &root) {
  for (const std::string name : {"mono", "stereo", "clipped"}) {
    auto input = Input(root, name);
    auto result = DecodeAudioSegment(input);
    if (result.error != AudioDecodeError::None)
      std::cerr << "AAC decode failed: " << name << " error=" << static_cast<int>(result.error)
                << '\n';
    Require(result.error == AudioDecodeError::None && result.segment.has_value(),
            "actual software AAC-LC memory decode");
    auto &segment = *result.segment;
    Require(segment.sample_rate == (name == "stereo" ? 44100U : 48000U) &&
                segment.channels == (name == "mono" ? 1U : 2U) &&
                segment.ticket.id == input.ticket.id && segment.ticket.start == 7.25 &&
                segment.ticket.epoch == input.ticket.epoch,
            "owning sample layout and exact caller ticket");
    const auto reference = Reference(root, name);
    Compare(segment, reference);
    const auto video = DecodeVideoSegment(input);
    Require(video.error == VideoDecodeError::Unsupported && !video.segment,
            "shared memory demux preserves video refusal of audio-only content");
    if (name != "clipped") {
      Require(Tone(segment, 0, 440) > .05 && Tone(segment, 0, 997) < .03,
              "independent authored left/mono tone");
      if (segment.channels == 2)
        Require(Tone(segment, 1, 997) > .05 && Tone(segment, 1, 440) < .03,
                "independent stereo tone/channel order");
    } else
      Require(segment.clipped_samples > 0, "actual encoded overshoot exercises clipping policy");
    input.initialization.clear();
    input.media.clear();
    Compare(segment, reference);
  }
  for (const std::string name : {"six", "highrate"}) {
    const auto result = DecodeAudioSegment(Input(root, name));
    Require(result.error == AudioDecodeError::Unsupported && !result.segment,
            "real unsupported channel/rate profile rejected before codec publication");
  }
  const EncodedSegment video{{1, 1, 0, 0, 0, 1},
                             Read(root.parent_path() / "video-fixtures/init.mp4"),
                             Read(root.parent_path() / "video-fixtures/video-0.m4s")};
  Require(DecodeAudioSegment(video).error == AudioDecodeError::Unsupported,
          "real H264 video-only stream refuses audio admission");
  auto input = Input(root);
  const auto reject = [&](const EncodedSegment &encoded, AudioDecodeError expected) {
    const auto r = DecodeAudioSegment(encoded);
    Require(r.error == expected && !r.segment, "transactional error has no partial PCM");
  };
  auto bad = input;
  bad.ticket.id = 0;
  reject(bad, AudioDecodeError::InvalidInput);
  bad = input;
  bad.ticket.duration = std::numeric_limits<double>::infinity();
  reject(bad, AudioDecodeError::InvalidInput);
  bad = input;
  bad.media.pop_back();
  reject(bad, AudioDecodeError::Container);
  bad = input;
  bad.initialization.push_back(std::byte{0});
  reject(bad, AudioDecodeError::Container);
  bad = input;
  bad.ticket.duration = .001;
  reject(bad, AudioDecodeError::Codec);
  AudioDecodeLimits limits;
  limits.maximum_sample_frames = 100;
  auto result = DecodeAudioSegment(input, limits);
  Require(result.error == AudioDecodeError::Capacity && !result.segment, "sample-frame quota");
  limits = {};
  limits.maximum_output_bytes = 4;
  result = DecodeAudioSegment(input, limits);
  Require(result.error == AudioDecodeError::Capacity && !result.segment, "PCM byte quota");
  limits = {};
  limits.maximum_channels = 1;
  Require(DecodeAudioSegment(input, limits).error == AudioDecodeError::Unsupported,
          "lower caller channel cap");
  limits = {};
  limits.maximum_sample_rate = 32000;
  Require(DecodeAudioSegment(input, limits).error == AudioDecodeError::Unsupported,
          "lower caller rate cap");
  limits = {};
  limits.maximum_sample_frames = 0;
  Require(DecodeAudioSegment(input, limits).error == AudioDecodeError::InvalidInput,
          "invalid decoder bounds");
  nexora::core::CancellationSource cancel;
  cancel.Cancel();
  Require(DecodeAudioSegment(input, {}, cancel.Token()).error == AudioDecodeError::Cancelled,
          "cancellation before native work");
  Require(DecodeAudioSegment(input).segment.has_value(), "reusable after native refusals");
  std::cout << "AAC_PCM_REFERENCE mono=1 stereo=1 clipping=1 rates=44100,48000\n";
}
struct Gate {
  nexora::core::JobSystem &jobs;
  std::promise<void> entered, release;
  std::shared_future<void> released{release.get_future().share()};
  nexora::core::JobHandle handle;
  bool open{};
  explicit Gate(nexora::core::JobSystem &pool) : jobs(pool) {
    nexora::core::JobDescriptor d;
    d.function = [this](const auto &) {
      entered.set_value();
      Require(released.wait_for(8s) == std::future_status::ready, "gate deadline");
    };
    handle = jobs.Submit(std::move(d));
    Require(entered.get_future().wait_for(3s) == std::future_status::ready,
            "actual worker gate entered");
  }
  void Open() {
    if (!open) {
      release.set_value();
      open = true;
    }
  }
  ~Gate() {
    Open();
    jobs.Wait(handle);
  }
};
void Jobs(const std::filesystem::path &root) {
  nexora::core::JobSystem pool{1};
  AudioSegmentDecoder decoder;
  auto input = Input(root);
  Require(!decoder.Begin(pool, input) && decoder.State() == AudioDecoderState::Idle,
          "stopped pool leaves retryable input/state");
  pool.Start();
  {
    Gate gate(pool);
    Require(decoder.Begin(pool, input) && decoder.Active() && !decoder.Collect(),
            "nonblocking real decode dispatch");
    Require(!decoder.Begin(pool, input) && !decoder.Take(),
            "one active slot and no partial publication");
    Require(decoder.Reset(2) && decoder.Active() && !decoder.Reset(2),
            "reset keeps cancelled slot and strict epoch");
    auto fresh = input;
    fresh.ticket.epoch = 2;
    Require(!decoder.Begin(pool, fresh), "new epoch cannot overtake cancelled work");
  }
  pool.Stop();
  Require(decoder.Collect() && !decoder.Active() && !decoder.Take() &&
              decoder.Error() == AudioDecodeError::Cancelled,
          "old epoch never publishes");
  input.ticket.epoch = 2;
  pool.Start();
  Require(decoder.Begin(pool, input), "same input can retry after old job retires");
  input.initialization.clear();
  input.media.clear();
  pool.Stop();
  Require(decoder.Collect() && decoder.State() == AudioDecoderState::Ready,
          "owned native input survives caller mutation");
  auto another = Input(root);
  another.ticket.epoch = 2;
  Require(!decoder.Begin(pool, another), "ready output applies backpressure");
  auto result = decoder.Take();
  Require(result.has_value(), "take owning decoded frames");
  Compare(*result, Reference(root, "stereo"));
  pool.Start();
  Require(decoder.Begin(pool, another), "next batch");
  pool.Stop();
  decoder.Cancel();
  Require(decoder.Collect() && !decoder.Take(),
          "cancel wins after native completion before publication");
  pool.Start();
  Require(decoder.Begin(pool, another), "recover after cancellation");
  pool.Stop();
  Require(decoder.Collect() && decoder.Take().has_value(), "real decoder remains reusable");
  pool.Start();
  {
    Gate gate(pool);
    auto owner = std::make_unique<AudioSegmentDecoder>();
    auto borrowed = Input(root);
    Require(owner->Begin(pool, borrowed), "separate worker lifetime");
    owner.reset();
    Require(!gate.open, "owner destruction does not wait on blocked worker");
  }
  pool.Stop();
  Compare(*result, Reference(root, "stereo"));
  Require(decoder.Reset(3) && !decoder.Begin(pool, another), "old ticket refused at new epoch");
  auto unsupported = Input(root, "six");
  unsupported.ticket.epoch = 3;
  pool.Start();
  Require(decoder.Begin(pool, unsupported), "admit immutable unsupported native content to worker");
  pool.Stop();
  Require(decoder.Collect() && decoder.State() == AudioDecoderState::Failed &&
              decoder.Error() == AudioDecodeError::Unsupported && !decoder.Take(),
          "terminal native worker error publishes no partial output");
}
struct Capture final {
  std::uint32_t rate{};
  std::vector<float> samples;
  static bool Write(void *context, const float *pcm, std::uint32_t frames, std::uint32_t rate) {
    auto &s = *static_cast<Capture *>(context);
    Require(rate == s.rate, "actual mixer output rate");
    s.samples.insert(s.samples.end(), pcm, pcm + frames * 2);
    return true;
  }
};
void Http(const std::string &base, const std::filesystem::path &root) {
  auto client = HttpClient::Create(true);
  Require(client != nullptr, "native HTTP transport");
  nexora::core::JobSystem pool(1);
  ManifestLoader loader(client);
  pool.Start();
  Require(loader.Begin(pool, base + "audio-master.m3u8", Protocol::Hls), "actual HLS catalog job");
  pool.Stop();
  Require(loader.Collect(), "collect audio-only byte catalog");
  auto catalog = loader.Take();
  Require(catalog.has_value(), "validated independent audio segment catalog");
  auto session = StreamingSession::Create(client, std::move(*catalog));
  Require(session != nullptr, "real transfer owner");
  pool.Start();
  Require(session->Dispatch(pool, 0, 0), "actual HTTP initialization and media job");
  pool.Stop();
  Require(session->Collect(0), "collect transferred bytes");
  auto encoded = session->TakeReady();
  Require(encoded.has_value(), "owning transport ticket");
  auto decoder = std::make_unique<AudioSegmentDecoder>();
  pool.Start();
  Require(decoder->Begin(pool, *encoded), "HTTP -> real AAC worker");
  encoded->initialization.clear();
  encoded->media.clear();
  pool.Stop();
  Require(decoder->Collect(), "collect actual HTTP AAC output");
  auto segment = decoder->Take();
  Require(segment.has_value(), "owning PCM segment");
  decoder.reset();
  Compare(*segment, Reference(root, "stereo"));
  Require(session->Finish(segment->ticket.id) && session->Ended(), "retire issued byte handoff");
  Capture capture{segment->sample_rate, {}};
  nexora::runtime::GameplayAudio mixer(segment->sample_rate);
  mixer.SetOutput(Capture::Write, &capture);
  Require(mixer.RegisterPcm(77, segment->sample_rate, segment->channels, segment->samples),
          "real GameplayAudio accepts normalized decoded PCM");
  const auto expected = segment->samples;
  const auto frames = expected.size() / segment->channels;
  auto api = mixer.Api();
  const NexoraAudioPlayDesc desc{77, NEXORA_AUDIO_BUS_MUSIC, 0, .5F};
  std::uint64_t voice = 0;
  Require(api.play(api.context, &desc, &voice) == 0 && voice != 0, "actual existing mixer voice");
  segment.reset();
  Require(mixer.RemoveAsset(77), "active voice owns its copied sample generation");
  for (std::size_t at = 0; at < frames;) {
    const auto count = static_cast<std::uint32_t>((std::min)(std::size_t{4096}, frames - at));
    Require(mixer.Pump(count), "actual sink PCM submission");
    at += count;
  }
  Require(capture.samples.size() == expected.size(), "stereo mixer frame count");
  for (std::size_t i = 0; i < expected.size(); ++i)
    Require(std::abs(capture.samples[i] - expected[i] * .5F) < 1e-6F,
            "every captured mixer sample retains channel order and voice gain");
  capture.samples.clear();
  Require(mixer.Pump(17) && std::ranges::all_of(capture.samples, [](float v) { return v == 0; }),
          "completed audio does not replay stale PCM");
  std::cout << "AAC_HTTP_MIXER actual_transport=1 actual_codec=1 actual_pcm_sink=1 physical=0\n";
}
} // namespace
int main(int argc, char **argv) {
  try {
    if (argc == 3 && std::string(argv[1]) == "--cpu")
      Cpu(argv[2]);
    else if (argc == 3 && std::string(argv[1]) == "--jobs")
      Jobs(argv[2]);
    else if (argc == 4 && std::string(argv[1]) == "--http")
      Http(argv[2], argv[3]);
    else
      throw std::runtime_error("expected --cpu/--jobs fixtures or --http base fixtures");
    return 0;
  } catch (const std::exception &e) {
    std::cerr << e.what() << '\n';
    return 1;
  }
}
