#include "Nexora/MediaDecoder/Av.h"
#include "Nexora/Runtime/GameplayAudio.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <semaphore>
#include <stdexcept>
#include <string_view>
using namespace nexora;
using namespace nexora::media;
namespace {
void Require(bool value, const char *message) {
  if (!value)
    throw std::runtime_error(message);
}
void Near(double a, double b, double tolerance = 3e-6) {
  Require(std::isfinite(a) && std::abs(a - b) <= tolerance, "independent AV PTS/PCM reference");
}
std::vector<std::byte> Read(const std::filesystem::path &p) {
  std::ifstream f(p, std::ios::binary | std::ios::ate);
  Require(bool(f), "fixture open");
  auto size = f.tellg();
  Require(size > 0 && size < 16 * 1024 * 1024, "bounded real fixture");
  std::vector<std::byte> b(static_cast<std::size_t>(size));
  f.seekg(0);
  f.read(reinterpret_cast<char *>(b.data()), size);
  Require(bool(f), "fixture read");
  return b;
}
struct Meta {
  std::size_t video_frames{}, width{}, height{}, rate{}, channels{}, audio_frames{};
  double audio_start{}, duration{};
};
Meta Info(const std::filesystem::path &root, const std::string &name) {
  Meta m;
  std::ifstream f(root / (name + ".meta"));
  f >> m.video_frames >> m.width >> m.height >> m.rate >> m.channels >> m.audio_frames >>
      m.audio_start >> m.duration;
  Require(bool(f), "independent native CLI metadata");
  return m;
}
EncodedSegment Input(const std::filesystem::path &root, const std::string &name = "video-late",
                     double start = 5.25) {
  double duration = 4;
  if (name == "video-late" || name == "audio-late")
    duration = Info(root, name).duration;
  return {{7, 1, 0, 0, start, duration},
          Read(root / (name + "-init.mp4")),
          Read(root / (name + "-0.m4s"))};
}
void Compare(const CpuAvSegment &s, const std::filesystem::path &root, const std::string &name,
             double start, std::uint64_t expected_id = 7) {
  const auto m = Info(root, name);
  Require(s.video.ticket.id == expected_id && s.audio.ticket.id == expected_id &&
              s.video.ticket.epoch == s.audio.ticket.epoch && s.video.ticket.start == start &&
              s.audio.ticket.start == start,
          "original owning common ticket identities");
  Require(s.video.frames.size() == m.video_frames && s.audio.sample_rate == m.rate &&
              s.audio.channels == m.channels &&
              s.audio.samples.size() == m.audio_frames * m.channels,
          "complete native track counts");
  auto rgba = Read(root / (name + "-reference.rgba"));
  auto raw = Read(root / (name + "-reference.f32"));
  Require(raw.size() == s.audio.samples.size() * sizeof(float), "independent CLI PCM extent");
  std::ifstream pts(root / (name + ".pts"));
  std::size_t at = 0;
  for (const auto &frame : s.video.frames) {
    double time{};
    pts >> time;
    Require(bool(pts) && frame.width == m.width && frame.height == m.height &&
                frame.row_bytes == m.width * 4,
            "native frames and reference PTS");
    Near(frame.presentation_time, start + time);
    Require(frame.rgba.size() == m.width * m.height * 4 && at + frame.rgba.size() <= rgba.size(),
            "owning RGBA bounds");
    for (std::size_t i = 0; i < frame.rgba.size(); ++i)
      Require(std::abs(int(std::to_integer<unsigned char>(frame.rgba[i])) -
                       int(std::to_integer<unsigned char>(rgba[at + i]))) <= 1,
              "independent CLI RGBA including B frame drain");
    at += frame.rgba.size();
  }
  Require(at == rgba.size(), "all CLI video frames compared");
  std::uint64_t clipped = 0;
  for (std::size_t i = 0; i < s.audio.samples.size(); ++i) {
    float expected;
    std::memcpy(&expected, raw.data() + i * sizeof(float), sizeof(float));
    Require(std::isfinite(expected), "finite independent CLI sample");
    clipped += expected < -1 || expected > 1 ? 1 : 0;
    Near(s.audio.samples[i], std::clamp(expected, -1.F, 1.F), 2e-6);
  }
  Require(s.audio.clipped_samples == clipped, "exact clipping metadata");
  Near(s.audio_presentation_time, start + m.audio_start);
}
void Cpu(const std::filesystem::path &root) {
  for (const std::string name : {"video-late", "audio-late"}) {
    auto bytes = Input(root, name);
    Require(DecodeVideoSegment(bytes).error == VideoDecodeError::Unsupported &&
                DecodeAudioSegment(bytes).error == AudioDecodeError::Unsupported,
            "legacy single-track adapters remain strict");
    auto result = DecodeAvSegment(bytes);
    Require(result.error == AvDecodeError::None && result.segment, "actual paired native decode");
    bytes.initialization.clear();
    bytes.media.clear();
    Compare(*result.segment, root, name, 5.25);
    if (name == "video-late")
      Require(result.segment->video.frames[0].presentation_time >
                  result.segment->audio_presentation_time + .1,
              "native video leading gap preserved");
    else
      Require(result.segment->audio_presentation_time >
                  result.segment->video.frames[0].presentation_time + .1,
              "native audio leading gap preserved");
    const auto total = result.segment->audio.samples.size() * sizeof(float) +
                       result.segment->video.frames.size() * 64 * 48 * 4;
    AvDecodeLimits exact;
    exact.maximum_output_bytes = total;
    Require(DecodeAvSegment(Input(root, name), exact).segment.has_value(),
            "exact combined logical output bound");
  }
  const auto large = DecodeAvSegment(Input(root, "audio-late", 1e9));
  Require(large.segment && large.segment->audio_presentation_time >= 1e9,
          "bounded large ticket clock remains representable");
  std::cout << "MEDIA_AV_CPU actual_mux=1 orders2=1 offsets2=1 native_pts=1 rgba_cli=1 pcm_cli=1 "
               "b_drain=1 tickets=1 ownership=1 legacy_strict=1 combined_exact=1 large_clock=1\n";
}
void Limits(const std::filesystem::path &root) {
  const auto encoded = Input(root);
  auto refused = [&](const EncodedSegment &bytes, AvDecodeLimits limits, AvDecodeError expected) {
    const auto result = DecodeAvSegment(bytes, limits);
    Require(result.error == expected && !result.segment, "atomic AV refusal with no partial track");
  };
  AvDecodeLimits limits;
  limits.video.maximum_width = 0;
  refused(encoded, limits, AvDecodeError::InvalidInput);
  limits = {};
  limits.audio.maximum_channels = 3;
  refused(encoded, limits, AvDecodeError::InvalidInput);
  limits = {};
  limits.maximum_output_bytes = 0;
  refused(encoded, limits, AvDecodeError::InvalidInput);
  limits.maximum_output_bytes = 88U * 1024U * 1024U + 1;
  refused(encoded, limits, AvDecodeError::InvalidInput);
  auto invalid = encoded;
  invalid.ticket.epoch = 0;
  refused(invalid, {}, AvDecodeError::InvalidInput);
  invalid = encoded;
  invalid.ticket.start = std::numeric_limits<double>::quiet_NaN();
  refused(invalid, {}, AvDecodeError::InvalidInput);
  invalid = encoded;
  invalid.initialization[0] = std::byte{};
  invalid.initialization[1] = std::byte{};
  invalid.initialization[2] = std::byte{};
  invalid.initialization[3] = std::byte{};
  refused(invalid, {}, AvDecodeError::Container);
  invalid = encoded;
  invalid.media.pop_back();
  refused(invalid, {}, AvDecodeError::Container);
  limits = {};
  limits.video.maximum_frames = 1;
  refused(encoded, limits, AvDecodeError::Capacity);
  limits = {};
  limits.audio.maximum_output_bytes = 4;
  refused(encoded, limits, AvDecodeError::Capacity);
  limits = {};
  limits.maximum_output_bytes = 1;
  refused(encoded, limits, AvDecodeError::Capacity);
  auto valid = DecodeAvSegment(encoded);
  Require(valid.segment.has_value(), "actual byte extent for combined bound");
  limits = {};
  limits.maximum_output_bytes = valid.segment->video.frames.size() * 64 * 48 * 4;
  refused(encoded, limits, AvDecodeError::Capacity);
  refused(Input(root, "highrate"), {}, AvDecodeError::Unsupported);
  refused(Input(root, "wrong-pixel"), {}, AvDecodeError::Unsupported);
  auto late = Input(root, "audio-late");
  const auto m = Info(root, "audio-late");
  Require(m.audio_start > .1, "actual positive audio delay");
  late.ticket.duration = (double(m.audio_frames) / m.rate + m.duration) / 2;
  refused(late, {}, AvDecodeError::Timing);
  core::CancellationSource cancellation;
  cancellation.Cancel();
  const auto cancelled = DecodeAvSegment(encoded, {}, cancellation.Token());
  Require(cancelled.error == AvDecodeError::Cancelled && !cancelled.segment,
          "cancelled pair never publishes video only");
  bool threw = false;
  try {
    AvDecodeLimits bad;
    bad.audio.maximum_sample_rate = 7999;
    AvSegmentDecoder owner(bad);
  } catch (const std::invalid_argument &) {
    threw = true;
  }
  Require(threw, "owner constructor validates complete bounds");
  std::cout << "MEDIA_AV_LIMITS metadata=1 framing=1 video_capacity=1 audio_capacity=1 combined=1 "
               "late_audio_failure=1 pixel_profile=1 shared_timing=1 cancellation=1 no_partial=1 "
               "constructor=1\n";
}
struct Gate {
  struct Signal {
    std::binary_semaphore entered{0}, open{0};
  };
  core::JobSystem &jobs;
  std::shared_ptr<Signal> signal = std::make_shared<Signal>();
  core::JobHandle job;
  bool opened{};
  explicit Gate(core::JobSystem &pool) : jobs(pool) {
    core::JobDescriptor d;
    d.function = [s = signal](const core::CancellationToken &) {
      s->entered.release();
      s->open.acquire();
    };
    job = jobs.Submit(std::move(d));
    signal->entered.acquire();
  }
  void Open() {
    if (!opened) {
      opened = true;
      signal->open.release();
    }
  }
  ~Gate() {
    Open();
    try {
      jobs.Wait(job);
    } catch (...) {
    }
  }
};
void Jobs(const std::filesystem::path &root) {
  core::JobSystem pool(1);
  AvSegmentDecoder owner;
  auto input = Input(root);
  Require(!owner.Begin(pool, input) && owner.State() == AvDecoderState::Idle && !owner.Active(),
          "stopped pool preserves decoder");
  pool.Start();
  {
    Gate gate(pool);
    auto copied_input = Input(root);
    Require(owner.Begin(pool, copied_input), "gated immutable paired input");
    copied_input.initialization.clear();
    copied_input.media.clear();
    gate.Open();
  }
  pool.Stop();
  Require(owner.Collect(), "collect successful decode after caller input destruction");
  auto copied = owner.Take();
  Require(copied.has_value(), "worker owns complete initialized input independently");
  Compare(*copied, root, "video-late", 5.25);
  pool.Start();
  {
    Gate gate(pool);
    Require(owner.Begin(pool, input) && owner.Active() && !owner.Collect() &&
                !owner.Begin(pool, input),
            "one bounded copied-input job");
    input.initialization.clear();
    input.media.clear();
    Require(owner.Reset(2) && owner.Active() && !owner.Begin(pool, Input(root)) && !owner.Take(),
            "epoch cancellation keeps slot until real collection");
    gate.Open();
  }
  pool.Stop();
  Require(owner.Collect() && !owner.Active() && owner.State() == AvDecoderState::Cancelled &&
              !owner.Take(),
          "cancelled old pair retires without publication");
  auto current = Input(root);
  current.ticket.epoch = 2;
  pool.Start();
  Require(owner.Begin(pool, current), "new epoch request");
  pool.Stop();
  Require(owner.Reset(3) && owner.Collect() && !owner.Take(),
          "reset wins after native completion before collection");
  current.ticket.epoch = 3;
  pool.Start();
  Require(owner.Begin(pool, current), "recover paired decoder");
  pool.Stop();
  Require(owner.Collect() && owner.State() == AvDecoderState::Ready &&
              !owner.Begin(pool, current) && !owner.Reset(3) && !owner.Reset(0),
          "unconsumed Ready and failed reset preserve result");
  auto result = owner.Take();
  Require(result && owner.State() == AvDecoderState::Idle, "owning whole paired handoff");
  Compare(*result, root, "video-late", 5.25);
  pool.Start();
  {
    Gate gate(pool);
    auto temporary = std::make_unique<AvSegmentDecoder>();
    Require(temporary->Begin(pool, Input(root)), "independent worker input lifetime");
    temporary.reset();
    Require(!gate.opened, "destruction requests cancellation without waiting");
  }
  pool.Stop();
  Compare(*result, root, "video-late", 5.25);
  Require(owner.Reset(4), "fresh worker failure epoch");
  auto bad = Input(root, "highrate");
  bad.ticket.epoch = 4;
  pool.Start();
  Require(owner.Begin(pool, bad), "native audio failure admitted asynchronously");
  pool.Stop();
  Require(owner.Collect() && owner.State() == AvDecoderState::Failed &&
              owner.Error() == AvDecodeError::Unsupported && !owner.Take(),
          "late native audio error publishes neither track");
  std::cout << "MEDIA_AV_JOBS actual_core=1 copied_input=1 work1=1 epoch=1 charged_cancel=1 "
               "complete_cancel=1 ready=1 reset_fence=1 ownership=1 teardown=1 atomic_failure=1 "
               "stopped_retry=1\n";
}
struct Capture {
  std::uint32_t rate{};
  std::vector<float> samples;
  static bool Write(void *p, const float *v, std::uint32_t frames, std::uint32_t rate) {
    auto &s = *static_cast<Capture *>(p);
    Require(rate == s.rate, "actual PCM output clock rate");
    s.samples.insert(s.samples.end(), v, v + frames * 2);
    return true;
  }
};
void Http(const std::string &base, const std::filesystem::path &root) {
  for (const std::string name : {"video-late", "audio-late"}) {
    auto client = HttpClient::Create(true);
    Require(bool(client), "actual curl provider");
    core::JobSystem pool(1);
    ManifestLoader loader(client);
    pool.Start();
    Require(loader.Begin(pool, base + name + "-master.m3u8", Protocol::Hls), "actual HLS manifest");
    pool.Stop();
    Require(loader.Collect(), "collect HTTP catalog");
    auto catalog = loader.Take();
    Require(catalog.has_value(), "validated muxed byte catalog");
    auto session = StreamingSession::Create(client, std::move(*catalog));
    Require(bool(session), "actual transport owner");
    pool.Start();
    Require(session->Dispatch(pool, 0, 0), "actual initialization/media HTTP");
    pool.Stop();
    Require(session->Collect(0), "collect HTTP bytes");
    auto encoded = session->TakeReady();
    Require(encoded.has_value(), "real initialized ticket");
    const auto ticket = encoded->ticket;
    AvSegmentDecoder decoder;
    pool.Start();
    Require(decoder.Begin(pool, *encoded), "actual paired codec job");
    encoded->initialization.clear();
    encoded->media.clear();
    pool.Stop();
    Require(decoder.Collect(), "collect paired HTTP result");
    auto result = decoder.Take();
    Require(result.has_value(), "whole owning A/V result");
    Compare(*result, root, name, 0, ticket.id);
    const auto m = Info(root, name);
    Near(result->audio_presentation_time, m.audio_start);
    Require(result->video.frames.size() == m.video_frames &&
                result->audio.samples.size() == m.audio_frames * m.channels,
            "actual HTTP paired counts");
    Capture capture{result->audio.sample_rate, {}};
    runtime::GameplayAudio mixer(result->audio.sample_rate);
    mixer.SetOutput(Capture::Write, &capture);
    Require(mixer.RegisterPcm(77, result->audio.sample_rate, result->audio.channels,
                              result->audio.samples),
            "owning real mixer PCM");
    auto api = mixer.Api();
    const NexoraAudioPlayDesc desc{77, NEXORA_AUDIO_BUS_MUSIC, 0, 1};
    std::uint64_t voice = 0;
    const auto delay = static_cast<std::uint64_t>(
        std::ceil(result->audio_presentation_time * result->audio.sample_rate));
    const auto last_video_sample = static_cast<std::uint64_t>(
        std::ceil(result->video.frames.back().presentation_time * result->audio.sample_rate));
    const auto end = std::max(delay + m.audio_frames, last_video_sample) + 64;
    runtime::presentation::VideoPlayer player(1);
    std::size_t queued = 0, shown = 0;
    bool started = false;
    unsigned full_refusals = 0;
    for (std::uint64_t clock = 0; clock <= end;) {
      if (!started && clock == delay) {
        Require(api.play(api.context, &desc, &voice) == 0 && voice,
                "host schedules actual PCM at native audio offset");
        started = true;
      }
      if (queued < result->video.frames.size()) {
        const auto &frame = result->video.frames[queued];
        if (session->SubmitDecoded(ticket.id, player,
                                   {queued + 1, frame.presentation_time, 100 + queued}))
          ++queued;
        else
          ++full_refusals;
      }
      Require(mixer.MixedFrames() == clock, "actual mixed-sample clock authority");
      auto visible = player.Tick(double(mixer.MixedFrames()) / result->audio.sample_rate);
      if (visible) {
        Require(shown < result->video.frames.size() && visible->texture == 100 + shown &&
                    visible->presentation_time == result->video.frames[shown].presentation_time,
                "actual CPU resource queue driven only by sample clock");
        ++shown;
      }
      auto count = static_cast<std::uint32_t>(std::min<std::uint64_t>(64, end + 1 - clock));
      if (!started && clock < delay)
        count = static_cast<std::uint32_t>(std::min<std::uint64_t>(count, delay - clock));
      Require(count && mixer.Pump(count), "actual PCM consumer interval");
      clock += count;
    }
    Require(started && queued == m.video_frames && shown == m.video_frames && full_refusals > 0,
            "both delayed tracks reach real PCM and bounded frame consumers");
    for (std::size_t f = 0; f < capture.samples.size() / 2; ++f)
      for (std::size_t channel = 0; channel < 2; ++channel) {
        const float expected =
            f < delay || f - delay >= m.audio_frames
                ? 0
                : result->audio.samples[(f - delay) * m.channels + (m.channels == 1 ? 0 : channel)];
        Near(capture.samples[f * 2 + channel], expected, 2e-6);
      }
    Require(session->Finish(ticket.id) && session->Ended() && session->Seek(.1, player) &&
                decoder.Reset(session->Epoch()) &&
                !session->SubmitDecoded(ticket.id, player, {999, 1, 100}),
            "seek rejects old paired output ticket");
  }
  std::cout << "MEDIA_AV_HTTP actual_http=1 paired_worker=1 offsets2=1 pcm_clock=1 actual_mixer=1 "
               "actual_player=1 backpressure=1 sample_reference=1 seek_epoch=1 no_device=1\n";
}
} // namespace
int main(int argc, char **argv) {
  try {
    Require(argc >= 3, "mode and fixtures/origin required");
    const std::string_view mode = argv[1];
    if (mode == "--cpu")
      Cpu(argv[2]);
    else if (mode == "--limits")
      Limits(argv[2]);
    else if (mode == "--jobs")
      Jobs(argv[2]);
    else if (mode == "--http") {
      Require(argc == 4, "HTTP needs reference directory");
      Http(argv[2], argv[3]);
    } else
      Require(false, "unknown AV mode");
    return 0;
  } catch (const std::exception &e) {
    std::cerr << e.what() << '\n';
    return 1;
  }
}
