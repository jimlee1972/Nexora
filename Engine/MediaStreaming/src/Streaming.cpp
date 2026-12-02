#include "Nexora/MediaStreaming/Streaming.h"
#include <algorithm>
#include <cmath>
#include <deque>
#include <limits>
#include <map>
#include <stdexcept>

namespace nexora::media {
namespace {
bool Terminal(const core::JobHandle &job) {
  return job.IsValid() && job.Status() != core::JobStatus::Queued &&
         job.Status() != core::JobStatus::Running;
}
} // namespace
ManifestLoader::ManifestLoader(std::shared_ptr<const HttpClient> client)
    : client_(std::move(client)) {
  if (!client_)
    throw std::invalid_argument("media HTTP client required");
}
ManifestLoader::~ManifestLoader() { cancellation_.Cancel(); }
bool ManifestLoader::Begin(core::JobSystem &jobs, std::string url, Protocol protocol) {
  if (job_.IsValid() || status_ == ManifestStatus::Ready || !client_->Resolve({}, url) ||
      (protocol != Protocol::Hls && protocol != Protocol::Dash))
    return false;
  auto result = std::make_shared<std::optional<Catalog>>();
  core::CancellationSource cancellation;
  core::JobDescriptor descriptor;
  descriptor.cancellation = cancellation.Token();
  descriptor.debug_name = "Media.Manifest";
  descriptor.function = [client = client_, result, url = std::move(url),
                         protocol](const auto &token) {
    *result = LoadCatalog(*client, url, protocol, token);
  };
  auto job =
      jobs.Submit(std::move(descriptor)); // A stopped-pool exception preserves the old state.
  cancellation_ = std::move(cancellation);
  result_ = std::move(result);
  job_ = std::move(job);
  status_ = ManifestStatus::Loading;
  return true;
}
void ManifestLoader::Cancel() {
  cancellation_.Cancel();
  if (!job_.IsValid()) {
    result_.reset();
    status_ = ManifestStatus::Cancelled;
  }
}
bool ManifestLoader::Collect() {
  if (!Terminal(job_))
    return false;
  const auto status = job_.Status();
  status_ = cancellation_.Token().IsCancellationRequested() || status == core::JobStatus::Cancelled
                ? ManifestStatus::Cancelled
            : status == core::JobStatus::Completed && *result_ ? ManifestStatus::Ready
                                                               : ManifestStatus::Failed;
  if (status_ != ManifestStatus::Ready)
    result_.reset();
  job_ = {};
  return true;
}
std::optional<Catalog> ManifestLoader::Take() {
  if (status_ != ManifestStatus::Ready)
    return {};
  auto result = std::move(*result_);
  result_.reset();
  status_ = ManifestStatus::Idle;
  return result;
}
bool AdaptiveBitrate::Observe(std::size_t bytes, double seconds) {
  if (bytes == 0 || !std::isfinite(seconds) || seconds <= 0)
    return false;
  const auto rate = static_cast<double>(bytes) * 8 / seconds;
  if (!std::isfinite(rate) || rate <= 0 || rate > 10000000000.0)
    return false;
  estimate_ = estimate_ == 0 ? rate : estimate_ * 0.75 + rate * 0.25;
  if (samples_ < 2)
    ++samples_;
  return true;
}
std::size_t AdaptiveBitrate::Select(std::span<const Variant> variants, double buffered) {
  if (variants.empty()) {
    current_ = 0;
    return 0;
  }
  current_ = (std::min)(current_, variants.size() - 1);
  if (!std::isfinite(buffered) || buffered < 0.5 || !estimate_) {
    current_ = 0;
    return 0;
  }
  std::size_t desired = 0;
  for (std::size_t i = 0; i < variants.size(); ++i)
    if (static_cast<double>(variants[i].bandwidth) <= estimate_ * 0.7)
      desired = i;
  if (desired <= current_ || (samples_ >= 2 && buffered >= 2))
    current_ = desired;
  return current_;
}
void AdaptiveBitrate::Reset() noexcept {
  estimate_ = 0;
  samples_ = 0;
  current_ = 0;
}
struct StreamingSession::Impl final {
  struct Download final {
    EncodedSegment segment;
    double seconds{};
  };
  struct Work final {
    SegmentTicket ticket;
    core::CancellationSource cancellation;
    core::JobHandle job;
    std::shared_ptr<std::optional<Download>> result;
  };
  std::shared_ptr<const HttpClient> client;
  Catalog catalog;
  runtime::presentation_v2::AdaptiveMediaStream timeline;
  AdaptiveBitrate bitrate;
  std::unique_ptr<Work> work;
  std::deque<EncodedSegment> ready;
  std::map<std::uint64_t, SegmentTicket> issued;
  StreamingState state{StreamingState::Active};
  std::uint64_t epoch{1}, next_id{1}, now{}, retry_after{};
  std::size_t next_segment{};
  unsigned attempts{};
  double seek_time{};
  Impl(std::shared_ptr<const HttpClient> http, Catalog description)
      : client(std::move(http)), catalog(std::move(description)) {}
};
StreamingSession::StreamingSession(std::unique_ptr<Impl> impl) : impl_(std::move(impl)) {}
StreamingSession::~StreamingSession() { Close(); }
std::unique_ptr<StreamingSession> StreamingSession::Create(std::shared_ptr<const HttpClient> client,
                                                           Catalog catalog) {
  if (!client || !ValidateCatalog(*client, catalog))
    return {};
  auto impl = std::make_unique<Impl>(std::move(client), std::move(catalog));
  std::vector<runtime::presentation_v2::MediaSegment> segments;
  for (const auto &segment : impl->catalog.variants.front().segments)
    segments.push_back({segments.size() + 1, segment.start, segment.duration, segment.url});
  if (!impl->timeline.Configure(impl->catalog.protocol, std::move(segments)))
    return {};
  return std::unique_ptr<StreamingSession>(new StreamingSession(std::move(impl)));
}
bool StreamingSession::Dispatch(core::JobSystem &jobs, std::uint64_t now, double buffered) {
  auto &s = *impl_;
  s.now = (std::max)(s.now, now);
  if ((s.state != StreamingState::Active && s.state != StreamingState::Retrying) || s.work ||
      s.ready.size() + s.issued.size() >= 2 ||
      s.next_segment >= s.catalog.variants.front().segments.size() || s.now < s.retry_after ||
      !std::isfinite(buffered) || buffered < 0 || buffered > 60 || s.next_id == UINT64_MAX)
    return false;
  const auto quality =
      s.state == StreamingState::Retrying ? 0 : s.bitrate.Select(s.catalog.variants, buffered);
  const auto &variant = s.catalog.variants[quality];
  const auto &segment = variant.segments[s.next_segment];
  auto work = std::make_unique<Impl::Work>();
  work->ticket = {s.next_id, s.epoch, quality, s.next_segment, segment.start, segment.duration};
  work->result = std::make_shared<std::optional<Impl::Download>>();
  core::JobDescriptor descriptor;
  descriptor.cancellation = work->cancellation.Token();
  descriptor.debug_name = "Media.Segment";
  descriptor.function = [client = s.client, url = segment.url, init = variant.initialization_url,
                         ticket = work->ticket, result = work->result](const auto &token) {
    auto initialization = client->Get(init, MaximumInitializationBytes, token);
    if (!initialization || token.IsCancellationRequested())
      return;
    auto media = client->Get(url, MaximumSegmentBytes, token);
    if (!media || token.IsCancellationRequested())
      return;
    *result = Impl::Download{
        EncodedSegment{ticket, std::move(initialization->bytes), std::move(media->bytes)},
        initialization->seconds + media->seconds};
  };
  work->job = jobs.Submit(std::move(descriptor));
  s.work = std::move(work);
  ++s.next_id;
  ++s.attempts;
  return true;
}
bool StreamingSession::Collect(std::uint64_t now) {
  auto &s = *impl_;
  s.now = (std::max)(s.now, now);
  if (!s.work || !Terminal(s.work->job))
    return false;
  const auto status = s.work->job.Status();
  if (s.state == StreamingState::Closed || s.work->ticket.epoch != s.epoch ||
      s.work->cancellation.Token().IsCancellationRequested() ||
      status == core::JobStatus::Cancelled) {
    s.work.reset();
    return true;
  }
  if (status == core::JobStatus::Completed && *s.work->result) {
    auto &result = **s.work->result;
    // Allocate the caller-owned admission slot before consuming the worker result.
    s.ready.emplace_back();
    (void)s.bitrate.Observe(result.segment.initialization.size() + result.segment.media.size(),
                            result.seconds);
    s.ready.back() = std::move(result.segment);
    ++s.next_segment;
    s.attempts = 0;
    s.retry_after = 0;
    s.state = StreamingState::Active;
  } else if (s.attempts < 3) {
    const auto delay = std::uint64_t{200} << (s.attempts - 1);
    s.retry_after = s.now > UINT64_MAX - delay ? UINT64_MAX : s.now + delay;
    s.state = StreamingState::Retrying;
  } else
    s.state = StreamingState::Failed;
  s.work.reset();
  return true;
}
std::optional<EncodedSegment> StreamingSession::TakeReady() {
  auto &s = *impl_;
  if (s.ready.empty() || s.state == StreamingState::Closed)
    return {};
  s.issued.emplace(s.ready.front().ticket.id, s.ready.front().ticket);
  auto result = std::move(s.ready.front());
  s.ready.pop_front();
  return result;
}
bool StreamingSession::SubmitDecoded(std::uint64_t id, runtime::presentation::VideoPlayer &player,
                                     runtime::presentation::DecodedVideoFrame frame) {
  const auto &s = *impl_;
  const auto found = s.issued.find(id);
  if (s.state == StreamingState::Closed || found == s.issued.end() ||
      found->second.epoch != s.epoch || !std::isfinite(frame.presentation_time) ||
      frame.presentation_time < s.seek_time || frame.presentation_time < found->second.start ||
      frame.presentation_time >= found->second.start + found->second.duration)
    return false;
  return s.timeline.SubmitDecoded(player, frame);
}
bool StreamingSession::Finish(std::uint64_t id) { return impl_->issued.erase(id) != 0; }
bool StreamingSession::Seek(double time, runtime::presentation::VideoPlayer &player) {
  auto &s = *impl_;
  if (s.state == StreamingState::Closed || s.epoch == UINT64_MAX || !std::isfinite(time) ||
      time < 0)
    return false;
  const auto &segments = s.catalog.variants.front().segments;
  const auto at = std::ranges::find_if(segments, [&](const auto &segment) {
    return segment.start <= time && time < segment.start + segment.duration;
  });
  if (at == segments.end() || !s.timeline.Seek(time, player))
    return false;
  if (s.work)
    s.work->cancellation.Cancel();
  ++s.epoch;
  s.ready.clear();
  s.issued.clear();
  s.next_segment = static_cast<std::size_t>(at - segments.begin());
  s.attempts = 0;
  s.retry_after = 0;
  s.seek_time = time;
  s.bitrate.Reset();
  s.state = StreamingState::Active;
  return true;
}
void StreamingSession::Close() {
  auto &s = *impl_;
  if (s.work)
    s.work->cancellation.Cancel();
  s.ready.clear();
  s.issued.clear();
  s.state = StreamingState::Closed;
}
bool StreamingSession::Ended() const noexcept {
  const auto &s = *impl_;
  return s.state == StreamingState::Active && !s.work && s.ready.empty() && s.issued.empty() &&
         s.next_segment == s.catalog.variants.front().segments.size();
}
StreamingState StreamingSession::State() const noexcept { return impl_->state; }
std::uint64_t StreamingSession::Epoch() const noexcept { return impl_->epoch; }
double StreamingSession::Throughput() const noexcept {
  return impl_->bitrate.EstimateBitsPerSecond();
}
const Catalog &StreamingSession::Description() const noexcept { return impl_->catalog; }
} // namespace nexora::media
