#pragma once
#include "Nexora/Core/JobSystem.h"
#include "Nexora/Runtime/PresentationV2.h"

#if defined(NEXORA_MEDIA_STREAMING_STATIC)
#define NEXORA_MEDIA_STREAMING_API
#elif defined(_WIN32)
#if defined(NEXORA_MEDIA_STREAMING_EXPORTS)
#define NEXORA_MEDIA_STREAMING_API __declspec(dllexport)
#else
#define NEXORA_MEDIA_STREAMING_API __declspec(dllimport)
#endif
#else
#define NEXORA_MEDIA_STREAMING_API __attribute__((visibility("default")))
#endif

namespace nexora::media {
using Protocol = runtime::presentation_v2::MediaProtocol;
inline constexpr std::size_t MaximumManifestBytes = 256 * 1024;
inline constexpr std::size_t MaximumSegmentBytes = 8 * 1024 * 1024;
inline constexpr std::size_t MaximumInitializationBytes = 1024 * 1024;
struct Transfer final {
  std::vector<std::byte> bytes;
  double seconds{};
};
class NEXORA_MEDIA_STREAMING_API HttpClient final {
public:
  ~HttpClient();
  HttpClient(const HttpClient &) = delete;
  HttpClient &operator=(const HttpClient &) = delete;
  [[nodiscard]] static std::shared_ptr<const HttpClient> Create(bool allow_loopback_http = false);
  // Synchronous worker API; fresh bounded handle, verified TLS, no redirect or ambient proxy.
  [[nodiscard]] std::optional<Transfer> Get(const std::string &url, std::size_t limit,
                                            const core::CancellationToken &token) const;
  // Relative references stay on base origin. Empty base admits a new explicit bootstrap origin.
  [[nodiscard]] std::optional<std::string> Resolve(const std::string &base,
                                                   const std::string &reference) const;

private:
  explicit HttpClient(bool loopback);
  bool loopback_{};
};
struct Segment final {
  std::uint64_t sequence{};
  double start{}, duration{};
  std::string url;
};
struct Variant final {
  std::string id;
  std::uint64_t bandwidth{};
  std::string initialization_url;
  std::vector<Segment> segments;
};
struct Catalog final {
  Protocol protocol{Protocol::Hls};
  std::string source_url;
  std::vector<Variant> variants;
};
// Bounded VOD profiles only. Synchronous: invoke on a worker, never a render/gameplay tick.
[[nodiscard]] NEXORA_MEDIA_STREAMING_API std::optional<Catalog>
LoadCatalog(const HttpClient &client, const std::string &url, Protocol protocol,
            const core::CancellationToken &token);
[[nodiscard]] NEXORA_MEDIA_STREAMING_API bool ValidateCatalog(const HttpClient &client,
                                                              const Catalog &catalog);
enum class ManifestStatus : std::uint8_t { Idle, Loading, Ready, Failed, Cancelled };
class NEXORA_MEDIA_STREAMING_API ManifestLoader final {
public:
  explicit ManifestLoader(std::shared_ptr<const HttpClient> client);
  ~ManifestLoader();
  ManifestLoader(const ManifestLoader &) = delete;
  ManifestLoader &operator=(const ManifestLoader &) = delete;
  bool Begin(core::JobSystem &jobs, std::string url, Protocol protocol);
  void Cancel();
  bool Collect();
  [[nodiscard]] std::optional<Catalog> Take();
  [[nodiscard]] ManifestStatus Status() const noexcept { return status_; }

private:
  std::shared_ptr<const HttpClient> client_;
  std::shared_ptr<std::optional<Catalog>> result_;
  core::CancellationSource cancellation_;
  core::JobHandle job_;
  ManifestStatus status_{ManifestStatus::Idle};
};
class NEXORA_MEDIA_STREAMING_API AdaptiveBitrate final {
public:
  bool Observe(std::size_t bytes, double seconds);
  [[nodiscard]] std::size_t Select(std::span<const Variant> variants, double buffered_seconds);
  void Reset() noexcept;
  [[nodiscard]] double EstimateBitsPerSecond() const noexcept { return estimate_; }

private:
  double estimate_{};
  unsigned samples_{};
  std::size_t current_{};
};
struct SegmentTicket final {
  std::uint64_t id{}, epoch{};
  std::size_t variant{}, segment{};
  double start{}, duration{};
};
struct EncodedSegment final {
  SegmentTicket ticket;
  std::vector<std::byte> initialization, media;
};
enum class StreamingState : std::uint8_t { Active, Retrying, Failed, Closed };
class NEXORA_MEDIA_STREAMING_API StreamingSession final {
public:
  ~StreamingSession();
  StreamingSession(const StreamingSession &) = delete;
  StreamingSession &operator=(const StreamingSession &) = delete;
  [[nodiscard]] static std::unique_ptr<StreamingSession>
  Create(std::shared_ptr<const HttpClient> client, Catalog catalog);
  // One active worker; two total ready/issued decoder handoffs. Both methods use one clamped clock.
  bool Dispatch(core::JobSystem &jobs, std::uint64_t now_milliseconds, double buffered_seconds);
  bool Collect(std::uint64_t now_milliseconds);
  [[nodiscard]] std::optional<EncodedSegment> TakeReady();
  // Decoder owns native textures. A ticket may publish multiple frames before Finish.
  bool SubmitDecoded(std::uint64_t ticket, runtime::presentation::VideoPlayer &player,
                     runtime::presentation::DecodedVideoFrame frame);
  bool Finish(std::uint64_t ticket);
  bool Seek(double time, runtime::presentation::VideoPlayer &player);
  void Close();
  [[nodiscard]] bool Ended() const noexcept;
  [[nodiscard]] StreamingState State() const noexcept;
  [[nodiscard]] std::uint64_t Epoch() const noexcept;
  [[nodiscard]] double Throughput() const noexcept;
  [[nodiscard]] const Catalog &Description() const noexcept;

private:
  struct Impl;
  explicit StreamingSession(std::unique_ptr<Impl> impl);
  std::unique_ptr<Impl> impl_;
};
} // namespace nexora::media
