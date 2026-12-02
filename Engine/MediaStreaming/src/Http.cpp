#include "Nexora/MediaStreaming/Streaming.h"
#include <algorithm>
#include <cmath>
#include <curl/curl.h>
#include <libxml/parser.h>
#include <limits>
#include <mutex>

namespace nexora::media {
namespace {
using Url = std::unique_ptr<CURLU, decltype(&curl_url_cleanup)>;
std::optional<std::string> Part(CURLU *url, CURLUPart part, unsigned flags = 0) {
  char *value = nullptr;
  if (curl_url_get(url, part, &value, flags) != CURLUE_OK)
    return {};
  std::unique_ptr<char, decltype(&curl_free)> owned(value, &curl_free);
  return std::string(value);
}
std::string Lower(std::string value) {
  for (auto &c : value)
    if (c >= 'A' && c <= 'Z')
      c = static_cast<char>(c - 'A' + 'a');
  return value;
}
bool Allowed(CURLU *url, bool loopback) {
  const auto scheme = Part(url, CURLUPART_SCHEME), host = Part(url, CURLUPART_HOST);
  if (!scheme || !host || host->empty() || Part(url, CURLUPART_USER) ||
      Part(url, CURLUPART_PASSWORD) || Part(url, CURLUPART_FRAGMENT) || Part(url, CURLUPART_ZONEID))
    return false;
  return *scheme == "https" || (*scheme == "http" && loopback &&
                                (*host == "127.0.0.1" || *host == "[::1]" || *host == "::1"));
}
bool Clean(const std::string &value) {
  return !value.empty() && value.size() <= 2048 &&
         std::ranges::all_of(value, [](unsigned char c) { return c > 32 && c < 127; });
}
struct Receive final {
  Transfer transfer;
  std::size_t limit{}, headers{};
  const core::CancellationToken &token;
};
std::size_t Body(char *data, std::size_t size, std::size_t count, void *user) noexcept {
  auto &state = *static_cast<Receive *>(user);
  if (size && count > (std::numeric_limits<std::size_t>::max)() / size)
    return 0;
  const auto bytes = size * count;
  if (!bytes)
    return 0;
  if (state.token.IsCancellationRequested() || bytes > state.limit - state.transfer.bytes.size())
    return 0;
  try {
    const auto *first = reinterpret_cast<const std::byte *>(data);
    state.transfer.bytes.insert(state.transfer.bytes.end(), first, first + bytes);
    return bytes;
  } catch (...) {
    return 0;
  }
}
std::size_t Header(char *data, std::size_t size, std::size_t count, void *user) noexcept {
  auto &state = *static_cast<Receive *>(user);
  if (size && count > (std::numeric_limits<std::size_t>::max)() / size)
    return 0;
  const auto bytes = size * count;
  if (bytes > 32768 - state.headers)
    return 0;
  state.headers += bytes;
  try {
    auto line = Lower(std::string(data, bytes));
    if (line.starts_with("content-encoding:")) {
      auto value = line.substr(17);
      value.erase(0, value.find_first_not_of(" \t"));
      const auto end = value.find_last_not_of(" \t\r\n");
      if (end != std::string::npos)
        value.resize(end + 1);
      if (value != "identity")
        return 0;
    }
    return bytes;
  } catch (...) {
    return 0;
  }
}
int Progress(void *user, curl_off_t, curl_off_t, curl_off_t, curl_off_t) noexcept {
  return static_cast<Receive *>(user)->token.IsCancellationRequested() ? 1 : 0;
}
} // namespace
HttpClient::HttpClient(bool loopback) : loopback_(loopback) {}
HttpClient::~HttpClient() { curl_global_cleanup(); }
std::shared_ptr<const HttpClient> HttpClient::Create(bool loopback) {
  static std::once_flag xml;
  std::call_once(xml, [] { xmlInitParser(); });
  if (curl_global_init(CURL_GLOBAL_DEFAULT) != CURLE_OK)
    return {};
  if (!(curl_version_info(CURLVERSION_NOW)->features & CURL_VERSION_THREADSAFE)) {
    curl_global_cleanup();
    return {};
  }
  HttpClient *owned = nullptr;
  try {
    owned = new HttpClient(loopback);
  } catch (...) {
    curl_global_cleanup();
    throw;
  }
  // shared_ptr deletes owned on control-block allocation failure; its destructor releases curl.
  return std::shared_ptr<const HttpClient>(owned);
}
std::optional<std::string> HttpClient::Resolve(const std::string &base,
                                               const std::string &reference) const {
  if (!Clean(reference) || (!base.empty() && !Clean(base)))
    return {};
  Url url(curl_url(), &curl_url_cleanup);
  if (!url)
    return {};
  std::optional<std::string> scheme, host, port;
  if (!base.empty()) {
    if (curl_url_set(url.get(), CURLUPART_URL, base.c_str(), 0) != CURLUE_OK ||
        !Allowed(url.get(), loopback_))
      return {};
    scheme = Part(url.get(), CURLUPART_SCHEME);
    host = Part(url.get(), CURLUPART_HOST);
    port = Part(url.get(), CURLUPART_PORT, CURLU_DEFAULT_PORT);
  }
  if (curl_url_set(url.get(), CURLUPART_URL, reference.c_str(), 0) != CURLUE_OK ||
      !Allowed(url.get(), loopback_))
    return {};
  if (scheme && (scheme != Part(url.get(), CURLUPART_SCHEME) ||
                 Lower(*host) != Lower(*Part(url.get(), CURLUPART_HOST)) ||
                 port != Part(url.get(), CURLUPART_PORT, CURLU_DEFAULT_PORT)))
    return {};
  return Part(url.get(), CURLUPART_URL);
}
std::optional<Transfer> HttpClient::Get(const std::string &url, std::size_t limit,
                                        const core::CancellationToken &token) const {
  const auto canonical = Resolve({}, url);
  if (!canonical || limit == 0 || limit > MaximumSegmentBytes || token.IsCancellationRequested())
    return {};
  std::unique_ptr<CURL, decltype(&curl_easy_cleanup)> handle(curl_easy_init(), &curl_easy_cleanup);
  if (!handle)
    return {};
  Receive receive{{}, limit, 0, token};
  // Each option is checked; callback failure/pressure/cancellation never publishes a partial body.
  if (curl_easy_setopt(handle.get(), CURLOPT_URL, canonical->c_str()) != CURLE_OK ||
      curl_easy_setopt(handle.get(), CURLOPT_PROTOCOLS_STR, "https,http") != CURLE_OK ||
      curl_easy_setopt(handle.get(), CURLOPT_PROXY, "") != CURLE_OK ||
      curl_easy_setopt(handle.get(), CURLOPT_FOLLOWLOCATION, 0L) != CURLE_OK ||
      curl_easy_setopt(handle.get(), CURLOPT_SSL_VERIFYPEER, 1L) != CURLE_OK ||
      curl_easy_setopt(handle.get(), CURLOPT_SSL_VERIFYHOST, 2L) != CURLE_OK ||
      curl_easy_setopt(handle.get(), CURLOPT_NOSIGNAL, 1L) != CURLE_OK ||
      curl_easy_setopt(handle.get(), CURLOPT_CONNECTTIMEOUT_MS, 3000L) != CURLE_OK ||
      curl_easy_setopt(handle.get(), CURLOPT_TIMEOUT_MS, 10000L) != CURLE_OK ||
      curl_easy_setopt(handle.get(), CURLOPT_ACCEPT_ENCODING, "identity") != CURLE_OK ||
      curl_easy_setopt(handle.get(), CURLOPT_HTTP_CONTENT_DECODING, 0L) != CURLE_OK ||
      curl_easy_setopt(handle.get(), CURLOPT_WRITEFUNCTION, &Body) != CURLE_OK ||
      curl_easy_setopt(handle.get(), CURLOPT_WRITEDATA, &receive) != CURLE_OK ||
      curl_easy_setopt(handle.get(), CURLOPT_HEADERFUNCTION, &Header) != CURLE_OK ||
      curl_easy_setopt(handle.get(), CURLOPT_HEADERDATA, &receive) != CURLE_OK ||
      curl_easy_setopt(handle.get(), CURLOPT_XFERINFOFUNCTION, &Progress) != CURLE_OK ||
      curl_easy_setopt(handle.get(), CURLOPT_XFERINFODATA, &receive) != CURLE_OK ||
      curl_easy_setopt(handle.get(), CURLOPT_NOPROGRESS, 0L) != CURLE_OK ||
      curl_easy_perform(handle.get()) != CURLE_OK)
    return {};
  long status{};
  curl_off_t elapsed{};
  if (curl_easy_getinfo(handle.get(), CURLINFO_RESPONSE_CODE, &status) != CURLE_OK ||
      status != 200 ||
      curl_easy_getinfo(handle.get(), CURLINFO_TOTAL_TIME_T, &elapsed) != CURLE_OK ||
      elapsed <= 0 || receive.transfer.bytes.empty() || token.IsCancellationRequested())
    return {};
  receive.transfer.seconds = static_cast<double>(elapsed) / 1000000.0;
  return std::move(receive.transfer);
}
} // namespace nexora::media
