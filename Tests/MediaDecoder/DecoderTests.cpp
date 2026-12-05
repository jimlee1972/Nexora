#include "Nexora/MediaDecoder/Decoder.h"
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <future>
#include <iostream>
#include <limits>
#include <map>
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
  Require(f.good(), "real native fixture exists");
  const auto n = f.tellg();
  Require(n > 0 && n < 1024 * 1024, "bounded real fixture");
  std::vector<std::byte> bytes(static_cast<std::size_t>(n));
  f.seekg(0);
  f.read(reinterpret_cast<char *>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
  Require(f.good(), "read complete fixture");
  return bytes;
}
EncodedSegment Input(const std::filesystem::path &root, unsigned index = 0) {
  return {{index + 1, 1, 0, index, double(index), 1},
          Read(root / "init.mp4"),
          Read(root / ("video-" + std::to_string(index) + ".m4s"))};
}
void Pixels(const CpuVideoFrame &frame, std::size_t index) {
  Require(frame.width == 64 && frame.height == 48 && frame.row_bytes == 256 &&
              frame.rgba.size() == 64 * 48 * 4,
          "actual decoded resolution and tight owned RGBA");
  Require(std::to_integer<unsigned>(frame.rgba[0]) >= 240 &&
              std::to_integer<unsigned>(frame.rgba[1]) <= 10 &&
              std::to_integer<unsigned>(frame.rgba[2]) <= 10,
          "independent red background pixel");
  const auto marker = (20 * 64 + (index * 3) % 48 + 3) * 4;
  Require(std::to_integer<unsigned>(frame.rgba[marker]) <= 30 &&
              std::to_integer<unsigned>(frame.rgba[marker + 1]) >= 230 &&
              std::to_integer<unsigned>(frame.rgba[marker + 2]) <= 30,
          "independent moving marker preserves B-frame temporal order");
  for (std::size_t i = 3; i < frame.rgba.size(); i += 4)
    Require(frame.rgba[i] == std::byte{255}, "every decoded alpha opaque");
}
void Frames(const CpuVideoSegment &segment, double start) {
  Require(segment.frames.size() == 8, "B-frame flush retains all eight actual frames");
  for (std::size_t i = 0; i < segment.frames.size(); ++i) {
    Require(std::abs(segment.frames[i].presentation_time - (start + double(i) / 8)) < 1e-9,
            "independent expected normalized eighth-second PTS");
    Pixels(segment.frames[i], segment.ticket.segment * 8 + i);
  }
}
void Cpu(const std::filesystem::path &root) {
  const auto versions = DecoderLibraryVersions();
  const std::array<unsigned, 4> minimum{59, 59, 57, 6};
  std::cout << "FFMPEG_RUNTIME";
  for (std::size_t i = 0; i < versions.size(); ++i) {
    Require((versions[i] >> 16) >= minimum[i], "actual linked FFmpeg5+ libraries");
    std::cout << ' ' << (versions[i] >> 16) << '.' << ((versions[i] >> 8) & 255) << '.'
              << (versions[i] & 255);
  }
  std::cout << '\n';
  for (unsigned i = 0; i < 2; ++i) {
    auto input = Input(root, i);
    auto decoded = DecodeVideoSegment(input);
    Require(decoded.error == VideoDecodeError::None && decoded.segment.has_value(),
            "actual memory-only CPU H264 decode");
    Frames(*decoded.segment, double(i));
    const auto reference = Read(root / ("reference-" + std::to_string(i) + ".rgba"));
    for (std::size_t frame = 0; frame < 8; ++frame)
      for (std::size_t byte = 0; byte < decoded.segment->frames[frame].rgba.size(); ++byte)
        Require(std::abs(
                    int(std::to_integer<unsigned>(reference[frame * 64 * 48 * 4 + byte])) -
                    int(std::to_integer<unsigned>(decoded.segment->frames[frame].rgba[byte]))) <= 2,
                "separate CLI decode RGBA reference");
    input.initialization.clear();
    input.media.clear();
    Frames(*decoded.segment, double(i));
  }
  auto unsupported = Input(root);
  unsupported.initialization = Read(root / "unsupported-init.mp4");
  unsupported.media = Read(root / "unsupported-0.m4s");
  auto refused = DecodeVideoSegment(unsupported);
  Require(refused.error == VideoDecodeError::Unsupported && !refused.segment,
          "actual software H264 YUV444P refuses unsupported pixel profile without partial output");
  auto input = Input(root);
  input.ticket.start = 21.5;
  auto result = DecodeVideoSegment(input);
  Require(result.segment.has_value(), "caller catalog origin");
  Frames(*result.segment, 21.5);
  auto refuse = [&](const EncodedSegment &bad, VideoDecodeError error) {
    auto r = DecodeVideoSegment(bad);
    Require(!r.segment && r.error == error, "invalid segment returns no partial frames");
  };
  auto invalid = input;
  invalid.ticket.id = 0;
  refuse(invalid, VideoDecodeError::InvalidInput);
  invalid = input;
  invalid.ticket.duration = std::numeric_limits<double>::quiet_NaN();
  refuse(invalid, VideoDecodeError::InvalidInput);
  invalid = input;
  invalid.initialization.pop_back();
  refuse(invalid, VideoDecodeError::Container);
  invalid = input;
  invalid.media.pop_back();
  refuse(invalid, VideoDecodeError::Container);
  invalid = input;
  invalid.media[0] = std::byte{0xff};
  refuse(invalid, VideoDecodeError::Container);
  invalid = input;
  invalid.ticket.duration = .1;
  refuse(invalid, VideoDecodeError::Codec);
  VideoDecodeLimits limits;
  limits.maximum_frames = 4;
  result = DecodeVideoSegment(input, limits);
  Require(result.error == VideoDecodeError::Capacity && !result.segment,
          "frame quota is transactional");
  limits = {};
  limits.maximum_output_bytes = 64 * 48 * 4;
  result = DecodeVideoSegment(input, limits);
  Require(result.error == VideoDecodeError::Capacity && !result.segment, "aggregate RGBA quota");
  limits = {};
  limits.maximum_width = 32;
  result = DecodeVideoSegment(input, limits);
  Require(result.error == VideoDecodeError::Unsupported && !result.segment, "resolution admission");
  limits = {};
  limits.maximum_frames = 0;
  Require(DecodeVideoSegment(input, limits).error == VideoDecodeError::InvalidInput,
          "invalid decoder bounds");
  nexora::core::CancellationSource cancellation;
  cancellation.Cancel();
  Require(DecodeVideoSegment(input, {}, cancellation.Token()).error == VideoDecodeError::Cancelled,
          "cancel before native work");
  Require(DecodeVideoSegment(input).segment.has_value(), "native recovery after errors");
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
  VideoSegmentDecoder decoder;
  auto input = Input(root);
  Require(!decoder.Begin(pool, input) && decoder.State() == VideoDecoderState::Idle,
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
              decoder.Error() == VideoDecodeError::Cancelled,
          "old epoch never publishes");
  input.ticket.epoch = 2;
  pool.Start();
  Require(decoder.Begin(pool, input), "same input can retry after old job retires");
  input.initialization.clear();
  input.media.clear();
  pool.Stop();
  Require(decoder.Collect() && decoder.State() == VideoDecoderState::Ready,
          "owned native input survives caller mutation");
  auto another = Input(root);
  another.ticket.epoch = 2;
  Require(!decoder.Begin(pool, another), "ready output applies backpressure");
  auto result = decoder.Take();
  Require(result.has_value(), "take owning decoded frames");
  Frames(*result, 0);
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
    auto owner = std::make_unique<VideoSegmentDecoder>();
    auto borrowed = Input(root);
    Require(owner->Begin(pool, borrowed), "separate worker lifetime");
    owner.reset();
    Require(!gate.open, "owner destruction does not wait on blocked worker");
  }
  pool.Stop();
  Frames(*result, 0);
  Require(decoder.Reset(3) && !decoder.Begin(pool, another), "old ticket refused at new epoch");
}
void Http(const std::string &base) {
  for (const auto protocol : {Protocol::Hls, Protocol::Dash}) {
    auto client = HttpClient::Create(true);
    Require(client != nullptr, "actual native curl");
    nexora::core::JobSystem pool{1};
    ManifestLoader loader(client);
    pool.Start();
    Require(loader.Begin(pool, base + (protocol == Protocol::Hls ? "master.m3u8" : "video.mpd"),
                         protocol),
            "real catalog job");
    pool.Stop();
    Require(loader.Collect(), "collect actual HTTP catalog");
    auto catalog = loader.Take();
    Require(catalog.has_value(), "validated HLS/DASH catalog");
    auto session = StreamingSession::Create(client, std::move(*catalog));
    Require(session != nullptr, "transport owner");
    VideoSegmentDecoder decoder;
    nexora::runtime::presentation::VideoPlayer player(1);
    std::map<std::uint64_t, std::vector<std::byte>> cpu_textures;
    std::uint64_t sequence = 0, texture = 100;
    double previous_pts = 0;
    std::optional<CpuVideoSegment> old;
    for (unsigned segment = 0; segment < 2; ++segment) {
      pool.Start();
      Require(session->Dispatch(pool, segment * 1000, 0), "real media download");
      pool.Stop();
      Require(session->Collect(segment * 1000), "collect downloaded bytes");
      auto encoded = session->TakeReady();
      Require(encoded.has_value(), "real initialized fragment ticket");
      pool.Start();
      Require(decoder.Begin(pool, *encoded), "transport -> actual codec job");
      pool.Stop();
      Require(decoder.Collect(), "collect native decoded output");
      auto decoded = decoder.Take();
      Require(decoded.has_value(), "actual HTTP bytes decoded");
      Frames(*decoded, double(segment));
      if (!old)
        old = *decoded;
      for (const auto &frame : decoded->frames) {
        const auto id = ++texture;
        cpu_textures.emplace(id, frame.rgba);
        const nexora::runtime::presentation::DecodedVideoFrame packet{sequence + 1,
                                                                      frame.presentation_time, id};
        if (player.QueuedFrames()) {
          Require(!session->SubmitDecoded(decoded->ticket.id, player, packet),
                  "full VideoPlayer queue preserves caller CPU texture");
          auto shown = player.Tick(previous_pts);
          Require(shown && cpu_textures.contains(shown->texture),
                  "caller clock presents actual owning CPU resource");
        }
        Require(session->SubmitDecoded(decoded->ticket.id, player, packet),
                "in-range decoder ticket submits existing V1 frame contract");
        ++sequence;
        previous_pts = frame.presentation_time;
      }
      Require(session->Finish(decoded->ticket.id), "release issued decoder handoff");
    }
    auto last = player.Tick(previous_pts);
    Require(sequence == 16 && last && player.VideoTexture() == texture &&
                cpu_textures.at(texture).size() == 64 * 48 * 4,
            "both real decoded segments reach timing/resource queue");
    Require(session->Ended(), "bounded pipeline drains");
    Require(session->Seek(.5, player) && decoder.Reset(session->Epoch()),
            "coordinate real seek epoch");
    Require(!session->SubmitDecoded(old->ticket.id, player, {++sequence, 1.5, texture}),
            "old decoder ticket rejected after seek despite future PTS");
    pool.Start();
    Require(session->Dispatch(pool, 2000, 0), "seek re-downloads independent fragment");
    pool.Stop();
    Require(session->Collect(2000), "seek media bytes");
    auto encoded = session->TakeReady();
    Require(encoded.has_value(), "new seek ticket");
    pool.Start();
    Require(decoder.Begin(pool, *encoded), "new epoch decoder");
    pool.Stop();
    Require(decoder.Collect(), "new decode complete");
    auto decoded = decoder.Take();
    Require(decoded.has_value(), "new epoch owns frames");
    for (const auto &frame : decoded->frames) {
      const auto id = ++texture;
      cpu_textures.emplace(id, frame.rgba);
      const bool accepted = session->SubmitDecoded(decoded->ticket.id, player,
                                                   {sequence + 1, frame.presentation_time, id});
      Require(accepted == (frame.presentation_time >= .5), "seek gates pre-seek decoded PTS");
      if (accepted) {
        ++sequence;
        Require(player.Tick(frame.presentation_time).has_value(),
                "seek resumes at real normalized PTS");
      }
    }
    Require(session->Finish(decoded->ticket.id), "finish seek handoff");
  }
}
} // namespace
int main(int argc, char **argv) {
  try {
    Require(argc == 3, "mode and fixtures/origin required");
    const std::string mode = argv[1];
    if (mode == "--cpu")
      Cpu(argv[2]);
    else if (mode == "--jobs")
      Jobs(argv[2]);
    else if (mode == "--http")
      Http(argv[2]);
    else
      Require(false, "unknown mode");
    return 0;
  } catch (const std::exception &e) {
    std::cerr << e.what() << '\n';
    return 1;
  }
}
