#include "Nexora/MediaStreaming/Streaming.h"
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <stdexcept>
using namespace nexora::media;
namespace {
void Require(bool ok, const char *message) {
  if (!ok)
    throw std::runtime_error(message);
}
void Policy() {
  AdaptiveBitrate bitrate;
  std::vector<Variant> variants{{"low", 64000, {}, {}}, {"high", 256000, {}, {}}};
  Require(bitrate.Select(variants, 4) == 0, "cold start lowest bitrate");
  Require(bitrate.Observe(100000, 1) && bitrate.Select(variants, 4) == 0,
          "one sample cannot upgrade");
  Require(bitrate.Observe(100000, 1) && bitrate.Select(variants, 1) == 0, "buffer gates upgrade");
  Require(bitrate.Select(variants, 4) == 1 && bitrate.Select(variants, 0.2) == 0,
          "healthy upgrade and urgent downgrade");
  Require(!bitrate.Observe(0, 1) && !bitrate.Observe(1, 0) &&
              !bitrate.Observe(1, std::numeric_limits<double>::quiet_NaN()),
          "invalid throughput ignored");
  for (unsigned i = 0; i < 32; ++i)
    Require(bitrate.Observe(100, 1), "valid slow samples");
  Require(bitrate.Select(variants, 4) == 0, "measured slowdown lowers quality");
  auto client = HttpClient::Create();
  Require(client != nullptr, "actual curl backend");
  Require(client->Resolve("https://example.test/a/list.m3u8", "../clip.m4s") ==
              "https://example.test/clip.m4s",
          "relative canonical same-origin resolution");
  for (const auto &url : {"http://127.0.0.1/x", "file:///tmp/x", "https://user:pass@example.test/x",
                          "https://example.test/x#fragment"})
    Require(!client->Resolve({}, url), "unsafe URL rejected");
  Require(!client->Resolve("https://example.test/a", "https://other.test/a") &&
              !client->Resolve("https://example.test/a", "https://example.test:444/a"),
          "origin port isolation");
  nexora::core::CancellationSource cancelled;
  cancelled.Cancel();
  Require(!client->Get("https://example.test/a", 1, cancelled.Token()),
          "cancel before native request");
}
Catalog Load(const std::shared_ptr<const HttpClient> &client, nexora::core::JobSystem &jobs,
             const std::string &url, Protocol protocol) {
  ManifestLoader loader(client);
  bool stopped = false;
  try {
    (void)loader.Begin(jobs, url, protocol);
  } catch (const std::logic_error &) {
    stopped = true;
  }
  Require(stopped && loader.Status() == ManifestStatus::Idle,
          "stopped pool preserves manifest state");
  jobs.Start();
  Require(loader.Begin(jobs, url, protocol), "actual manifest job");
  jobs.Stop();
  Require(loader.Collect() && loader.Status() == ManifestStatus::Ready,
          "real catalog worker collected");
  auto catalog = loader.Take();
  Require(catalog && catalog->variants.size() == 2 && ValidateCatalog(*client, *catalog),
          "aligned variant catalog");
  return std::move(*catalog);
}
void Write(const EncodedSegment &segment, const std::filesystem::path &directory,
           const std::string &prefix) {
  const auto name = prefix + "-v" + std::to_string(segment.ticket.variant) + "-s" +
                    std::to_string(segment.ticket.segment) + ".mp4";
  std::ofstream output(directory / name, std::ios::binary);
  output.write(reinterpret_cast<const char *>(segment.initialization.data()),
               static_cast<std::streamsize>(segment.initialization.size()));
  output.write(reinterpret_cast<const char *>(segment.media.data()),
               static_cast<std::streamsize>(segment.media.size()));
  Require(static_cast<bool>(output), "actual encoded media bytes retained for independent ffprobe");
}
void ProtocolFlow(const std::shared_ptr<const HttpClient> &client, const std::string &origin,
                  const std::filesystem::path &output, Protocol protocol) {
  nexora::core::JobSystem jobs(2);
  auto catalog =
      Load(client, jobs, origin + (protocol == Protocol::Hls ? "/master.m3u8" : "/stream.mpd"),
           protocol);
  Require(catalog.variants[0].segments.size() == 4, "four aligned actual segments");
  auto session = StreamingSession::Create(client, catalog);
  Require(session != nullptr, "session owns validated catalog");
  nexora::runtime::presentation::VideoPlayer player(8);
  std::uint64_t clock = 0, sequence = 0;
  const auto download = [&] {
    for (unsigned attempt = 0; attempt < 4; ++attempt) {
      clock += 500;
      jobs.Start();
      Require(session->Dispatch(jobs, clock, 4), "bounded segment dispatch");
      jobs.Stop();
      Require(session->Collect(clock) && session->State() != StreamingState::Failed,
              "download/retry collected");
      if (session->State() != StreamingState::Retrying)
        return;
      Require(!session->Dispatch(jobs, clock, 4), "backoff prevents immediate retry");
    }
    throw std::runtime_error("retry budget exhausted");
  };
  download();
  auto old = session->TakeReady();
  Require(old.has_value(), "first encoded handoff");
  Require(session->SubmitDecoded(old->ticket.id, player, {++sequence, 0.1, 17}),
          "existing VideoPlayer publication contract");
  Require(player.Tick(0.1) && player.VideoTexture() == 17, "legacy audio-clock consumer");
  const auto epoch = session->Epoch();
  Require(session->Seek(0.5, player) && session->Epoch() == epoch + 1 &&
              player.VideoTexture() == 0 &&
              !session->SubmitDecoded(old->ticket.id, player, {2, 0.75, 18}),
          "seek rejects future-looking old decoder ticket");
  Require(!session->Seek(99, player) && session->Epoch() == epoch + 1,
          "invalid seek preserves epoch");
  sequence = 0;
  std::size_t consumed = 0;
  while (consumed < 4) {
    download();
    auto first = session->TakeReady();
    Require(first.has_value(), "owning current encoded handoff");
    if (consumed == 0) {
      Require(!session->SubmitDecoded(first->ticket.id, player, {1, 0.1, 20}),
              "pre-seek PTS rejected even on new ticket");
      download();
      auto second = session->TakeReady();
      Require(second.has_value(), "second issued decoder slot");
      Require(!session->Dispatch(jobs, clock + 1, 4), "two decoder tickets bound backlog");
      for (auto *segment : {&*first, &*second}) {
        Write(*segment, output, protocol == Protocol::Hls ? "hls" : "dash");
        Require(session->SubmitDecoded(segment->ticket.id, player,
                                       {++sequence, segment->ticket.start + 0.75, 100 + sequence}),
                "current decoded frame admitted");
        Require(session->Finish(segment->ticket.id) && !session->Finish(segment->ticket.id),
                "explicit decoder retirement");
        ++consumed;
      }
    } else {
      Write(*first, output, protocol == Protocol::Hls ? "hls" : "dash");
      Require(session->SubmitDecoded(first->ticket.id, player,
                                     {++sequence, first->ticket.start + 0.75, 100 + sequence}) &&
                  session->Finish(first->ticket.id),
              "next decoded handoff");
      ++consumed;
    }
  }
  Require(session->Ended() && session->Throughput() > 0 && player.QueuedFrames() == 4,
          "measured delivery reaches bounded legacy queue");
  // Retire an actual download after seek/close/destruction without publishing its old result.
  Require(session->Seek(0, player), "new seek after end");
  jobs.Start();
  Require(session->Dispatch(jobs, clock + 1000, 0), "old-epoch native download submitted");
  Require(session->Seek(1, player), "seek while worker active or awaiting collection");
  jobs.Stop();
  Require(session->Collect(clock + 1000) && !session->TakeReady(),
          "old epoch cannot resurrect encoded data");
  session->Close();
  Require(!session->Dispatch(jobs, clock + 2000, 0), "terminal close");
  auto abandoned = StreamingSession::Create(client, catalog);
  jobs.Start();
  Require(abandoned->Dispatch(jobs, 0, 0), "destruction lifetime job");
  abandoned.reset();
  jobs.Stop();
  auto failed_catalog = catalog;
  failed_catalog.variants[0].segments[0].url = origin + "/always-fail";
  auto failed = StreamingSession::Create(client, std::move(failed_catalog));
  Require(failed != nullptr, "transport-failure fixture valid catalog");
  for (std::uint64_t attempt = 1; attempt <= 3; ++attempt) {
    jobs.Start();
    Require(failed->Dispatch(jobs, attempt * 1000, 0), "bounded failure attempt");
    jobs.Stop();
    Require(failed->Collect(attempt * 1000), "failed download collected");
  }
  Require(failed->State() == StreamingState::Failed && !failed->TakeReady() &&
              !failed->Dispatch(jobs, 9999, 4),
          "third transport failure is terminal until explicit seek");
}
void HttpFlow(const std::string &origin, const std::filesystem::path &output) {
  auto client = HttpClient::Create(true);
  Require(client != nullptr, "real loopback HTTP opt-in");
  nexora::core::CancellationSource token;
  Require(!client->Get(origin + "/redirect", 1024, token.Token()) &&
              !client->Get(origin + "/too-large", 1024, token.Token()) &&
              !client->Get(origin + "/gzip", 1024, token.Token()),
          "redirect/oversize/content-encoding failures publish no body");
  nexora::core::JobSystem jobs(1);
  for (const auto &[path, protocol] :
       {std::pair{"/foreign.m3u8", Protocol::Hls},
        std::pair{"/encrypted-master.m3u8", Protocol::Hls}, std::pair{"/evil.mpd", Protocol::Dash},
        std::pair{"/misaligned.mpd", Protocol::Dash}}) {
    ManifestLoader loader(client);
    jobs.Start();
    Require(loader.Begin(jobs, origin + path, protocol), "negative manifest scheduled");
    jobs.Stop();
    Require(loader.Collect() && loader.Status() == ManifestStatus::Failed && !loader.Take(),
            "unsupported/malicious manifest rejected");
  }
  ManifestLoader cancelled(client);
  jobs.Start();
  Require(cancelled.Begin(jobs, origin + "/master.m3u8", Protocol::Hls),
          "manifest cancellation submitted");
  cancelled.Cancel();
  jobs.Stop();
  Require(cancelled.Collect() && cancelled.Status() == ManifestStatus::Cancelled,
          "cancel wins publication");
  ProtocolFlow(client, origin, output, Protocol::Hls);
  ProtocolFlow(client, origin, output, Protocol::Dash);
}
} // namespace
int main(int argc, char **argv) {
  try {
    Policy();
    if (argc == 3)
      HttpFlow(argv[1], argv[2]);
    return 0;
  } catch (const std::exception &error) {
    std::cerr << "media streaming test failure: " << error.what() << '\n';
    return 1;
  }
}
