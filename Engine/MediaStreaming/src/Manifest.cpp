#include "Nexora/MediaStreaming/Streaming.h"
#include <algorithm>
#include <charconv>
#include <cmath>
#include <libxml/parser.h>
#include <libxml/tree.h>
#include <map>
#include <set>

namespace nexora::media {
namespace {
std::string Trim(std::string text) {
  const auto start = text.find_first_not_of(" \t\r\n");
  if (start == std::string::npos)
    return {};
  return text.substr(start, text.find_last_not_of(" \t\r\n") - start + 1);
}
std::optional<std::uint64_t> Integer(const std::string &value) {
  std::uint64_t number{};
  const auto result = std::from_chars(value.data(), value.data() + value.size(), number);
  return !value.empty() && result.ec == std::errc{} && result.ptr == value.data() + value.size()
             ? std::optional<std::uint64_t>{number}
             : std::nullopt;
}
std::optional<double> Decimal(const std::string &value) {
  double number{};
  const auto result = std::from_chars(value.data(), value.data() + value.size(), number);
  return !value.empty() && result.ec == std::errc{} && result.ptr == value.data() + value.size() &&
                 std::isfinite(number)
             ? std::optional<double>{number}
             : std::nullopt;
}
std::optional<std::map<std::string, std::string>> Attributes(std::string_view value) {
  std::map<std::string, std::string> result;
  while (!value.empty()) {
    const auto equals = value.find('=');
    if (equals == std::string_view::npos || equals == 0)
      return {};
    std::string key(value.substr(0, equals));
    value.remove_prefix(equals + 1);
    if (!std::ranges::all_of(key,
                             [](unsigned char c) { return (c >= 'A' && c <= 'Z') || c == '-'; }))
      return {};
    std::string item;
    if (value.starts_with('"')) {
      value.remove_prefix(1);
      const auto end = value.find('"');
      if (end == std::string_view::npos)
        return {};
      item = value.substr(0, end);
      value.remove_prefix(end + 1);
      if (!value.empty() && !value.starts_with(','))
        return {};
    } else {
      const auto end = value.find(',');
      item = value.substr(0, end);
      value = end == std::string_view::npos ? std::string_view{} : value.substr(end);
    }
    if (item.empty() || !result.emplace(std::move(key), std::move(item)).second)
      return {};
    if (!value.empty()) {
      value.remove_prefix(1);
      if (value.empty())
        return {};
    }
  }
  return result;
}
std::optional<std::vector<std::string>> Lines(const Transfer &transfer) {
  if (transfer.bytes.empty() || transfer.bytes.size() > MaximumManifestBytes)
    return {};
  const std::string text(reinterpret_cast<const char *>(transfer.bytes.data()),
                         transfer.bytes.size());
  if (text.find('\0') != std::string::npos)
    return {};
  std::vector<std::string> lines;
  for (std::size_t start = 0; start < text.size();) {
    const auto end = text.find('\n', start);
    auto line = Trim(text.substr(start, end == std::string::npos ? end : end - start));
    if (line.size() > 4096 || lines.size() >= 1024)
      return {};
    if (!line.empty())
      lines.push_back(std::move(line));
    if (end == std::string::npos)
      break;
    start = end + 1;
  }
  return !lines.empty() && lines[0] == "#EXTM3U" ? std::optional{std::move(lines)} : std::nullopt;
}
std::optional<Variant> Playlist(const HttpClient &client, const std::string &url,
                                std::uint64_t bandwidth, std::string id,
                                const core::CancellationToken &token) {
  const auto response = client.Get(url, MaximumManifestBytes, token);
  if (!response)
    return {};
  const auto lines = Lines(*response);
  if (!lines)
    return {};
  Variant variant{std::move(id), bandwidth, {}, {}};
  std::optional<double> pending;
  std::uint64_t sequence = 0, target = 0;
  bool end = false, media_seen = false, version = false, sequence_seen = false;
  double start = 0;
  for (std::size_t i = 1; i < lines->size(); ++i) {
    const auto &line = (*lines)[i];
    if (end)
      return {};
    if (line.starts_with("#EXTINF:")) {
      if (pending)
        return {};
      const auto comma = line.find(',');
      pending = Decimal(line.substr(8, comma == std::string::npos ? comma : comma - 8));
      if (!pending || *pending <= 0 || *pending > 60)
        return {};
    } else if (line.starts_with("#EXT-X-MAP:")) {
      if (media_seen || !variant.initialization_url.empty())
        return {};
      auto attributes = Attributes(std::string_view(line).substr(11));
      if (!attributes || attributes->size() != 1 || !attributes->contains("URI"))
        return {};
      const auto resolved = client.Resolve(url, attributes->at("URI"));
      if (!resolved)
        return {};
      variant.initialization_url = *resolved;
    } else if (line.starts_with("#EXT-X-TARGETDURATION:")) {
      if (target)
        return {};
      const auto value = Integer(line.substr(22));
      if (!value || *value == 0 || *value > 60)
        return {};
      target = *value;
    } else if (line.starts_with("#EXT-X-MEDIA-SEQUENCE:")) {
      if (sequence_seen || media_seen)
        return {};
      const auto value = Integer(line.substr(22));
      if (!value || *value > UINT64_MAX - 128)
        return {};
      sequence = *value;
      sequence_seen = true;
    } else if (line.starts_with("#EXT-X-VERSION:")) {
      const auto value = Integer(line.substr(15));
      if (version || !value || *value < 7 || *value > 10)
        return {};
      version = true;
    } else if (line == "#EXT-X-ENDLIST") {
      if (pending)
        return {};
      end = true;
    } else if (line == "#EXT-X-PLAYLIST-TYPE:VOD" || line == "#EXT-X-INDEPENDENT-SEGMENTS") {
      if (media_seen)
        return {};
    } else if (line.starts_with("#EXT"))
      return {};
    else if (line.starts_with('#'))
      continue;
    else {
      if (!pending || !version || !target || *pending > static_cast<double>(target) + 0.000001 ||
          variant.initialization_url.empty() || variant.segments.size() >= 128)
        return {};
      const auto resolved = client.Resolve(url, line);
      if (!resolved)
        return {};
      variant.segments.push_back({sequence++, start, *pending, *resolved});
      start += *pending;
      pending.reset();
      media_seen = true;
    }
  }
  return end && !pending && !variant.segments.empty() ? std::optional{std::move(variant)}
                                                      : std::nullopt;
}
std::optional<Catalog> Hls(const HttpClient &client, const std::string &url,
                           const Transfer &response, const core::CancellationToken &token) {
  const auto lines = Lines(response);
  if (!lines)
    return {};
  Catalog catalog{Protocol::Hls, url, {}};
  std::optional<std::uint64_t> pending;
  for (std::size_t i = 1; i < lines->size(); ++i) {
    const auto &line = (*lines)[i];
    if (line.starts_with("#EXT-X-STREAM-INF:")) {
      if (pending || catalog.variants.size() >= 4)
        return {};
      const auto attributes = Attributes(std::string_view(line).substr(18));
      if (!attributes || !attributes->contains("BANDWIDTH"))
        return {};
      for (const auto &[key, value] : *attributes) {
        (void)value;
        if (key != "BANDWIDTH" && key != "AVERAGE-BANDWIDTH" && key != "CODECS" &&
            key != "RESOLUTION" && key != "FRAME-RATE")
          return {};
      }
      pending = Integer(attributes->at("BANDWIDTH"));
      if (!pending || *pending == 0 || *pending > 1000000000)
        return {};
    } else if (line.starts_with("#EXT-X-VERSION:") || line == "#EXT-X-INDEPENDENT-SEGMENTS") {
      if (pending)
        return {};
    } else if (line.starts_with("#EXT"))
      return {};
    else if (line.starts_with('#')) {
      if (pending)
        return {};
    } else {
      if (!pending)
        return {};
      const auto child = client.Resolve(url, line);
      if (!child)
        return {};
      auto variant = Playlist(client, *child, *pending,
                              "hls-" + std::to_string(catalog.variants.size()), token);
      if (!variant)
        return {};
      catalog.variants.push_back(std::move(*variant));
      pending.reset();
    }
  }
  return !pending && !catalog.variants.empty() ? std::optional{std::move(catalog)} : std::nullopt;
}
std::optional<std::string> Property(xmlNode *node, const char *name) {
  xmlChar *value = xmlGetProp(node, reinterpret_cast<const xmlChar *>(name));
  if (!value)
    return {};
  const auto release = [](xmlChar *memory) { xmlFree(memory); };
  std::unique_ptr<xmlChar, decltype(release)> owner(value, release);
  return std::string(reinterpret_cast<const char *>(value));
}
bool Named(xmlNode *node, const char *name) {
  return node && node->type == XML_ELEMENT_NODE &&
         !xmlHasNsProp(node, BAD_CAST "base", BAD_CAST "http://www.w3.org/XML/1998/namespace") &&
         xmlStrEqual(node->name, BAD_CAST name) && node->ns &&
         xmlStrEqual(node->ns->href, BAD_CAST "urn:mpeg:dash:schema:mpd:2011");
}
std::optional<std::vector<xmlNode *>> Children(xmlNode *node) {
  std::vector<xmlNode *> result;
  for (auto *child = node->children; child; child = child->next) {
    if (child->type == XML_COMMENT_NODE || (child->type == XML_TEXT_NODE && xmlIsBlankNode(child)))
      continue;
    if (child->type != XML_ELEMENT_NODE || result.size() >= 256)
      return {};
    result.push_back(child);
  }
  return result;
}
std::optional<Catalog> Dash(const HttpClient &client, const std::string &url,
                            const Transfer &response) {
  const std::string text(reinterpret_cast<const char *>(response.bytes.data()),
                         response.bytes.size());
  if (text.find("<!DOCTYPE") != std::string::npos || text.find("<!ENTITY") != std::string::npos ||
      text.find('\0') != std::string::npos)
    return {};
  std::unique_ptr<xmlDoc, decltype(&xmlFreeDoc)> doc(
      xmlReadMemory(text.data(), static_cast<int>(text.size()), nullptr, nullptr,
                    XML_PARSE_NONET | XML_PARSE_NOBLANKS | XML_PARSE_NOERROR | XML_PARSE_NOWARNING),
      &xmlFreeDoc);
  if (!doc || doc->intSubset || doc->extSubset)
    return {};
  auto *root = xmlDocGetRootElement(doc.get());
  if (!Named(root, "MPD") || Property(root, "type") != "static")
    return {};
  const auto periods = Children(root);
  if (!periods || periods->size() != 1 || !Named((*periods)[0], "Period"))
    return {};
  auto *period = (*periods)[0];
  if (const auto start = Property(period, "start"); start && *start != "PT0S")
    return {};
  const auto adaptations = Children(period);
  if (!adaptations || adaptations->size() != 1 || !Named((*adaptations)[0], "AdaptationSet"))
    return {};
  auto *adaptation = (*adaptations)[0];
  if (const auto mime = Property(adaptation, "mimeType"); mime && *mime != "video/mp4")
    return {};
  const auto representations = Children(adaptation);
  if (!representations || representations->empty() || representations->size() > 4)
    return {};
  Catalog catalog{Protocol::Dash, url, {}};
  for (auto *representation : *representations) {
    if (!Named(representation, "Representation"))
      return {};
    const auto id = Property(representation, "id"),
               bandwidth = Property(representation, "bandwidth");
    if (!id || !bandwidth || id->empty() || id->size() > 64)
      return {};
    const auto rate = Integer(*bandwidth);
    if (!rate || *rate == 0 || *rate > 1000000000)
      return {};
    if (const auto mime = Property(representation, "mimeType"); mime && *mime != "video/mp4")
      return {};
    const auto lists = Children(representation);
    if (!lists || lists->size() != 1 || !Named((*lists)[0], "SegmentList"))
      return {};
    auto *list = (*lists)[0];
    if (Property(list, "presentationTimeOffset"))
      return {};
    const auto timescale_text = Property(list, "timescale"),
               duration_text = Property(list, "duration");
    const auto timescale =
        timescale_text ? Integer(*timescale_text) : std::optional<std::uint64_t>{1};
    const auto duration = duration_text ? Integer(*duration_text) : std::nullopt;
    if (!timescale || *timescale == 0 || *timescale > 1000000 || !duration || *duration == 0)
      return {};
    const double seconds = static_cast<double>(*duration) / static_cast<double>(*timescale);
    if (!std::isfinite(seconds) || seconds <= 0 || seconds > 60)
      return {};
    const auto entries = Children(list);
    if (!entries || entries->empty())
      return {};
    Variant variant{*id, *rate, {}, {}};
    for (auto *entry : *entries) {
      const auto nested = Children(entry);
      if (!nested || !nested->empty())
        return {};
      if (Named(entry, "Initialization")) {
        if (!variant.initialization_url.empty() || !variant.segments.empty() ||
            Property(entry, "range"))
          return {};
        const auto source = Property(entry, "sourceURL");
        const auto resolved = source ? client.Resolve(url, *source) : std::nullopt;
        if (!resolved)
          return {};
        variant.initialization_url = *resolved;
      } else if (Named(entry, "SegmentURL")) {
        if (variant.initialization_url.empty() || Property(entry, "mediaRange") ||
            Property(entry, "indexRange") || Property(entry, "index") ||
            variant.segments.size() >= 128)
          return {};
        const auto source = Property(entry, "media");
        const auto resolved = source ? client.Resolve(url, *source) : std::nullopt;
        if (!resolved)
          return {};
        variant.segments.push_back({variant.segments.size() + 1,
                                    seconds * static_cast<double>(variant.segments.size()), seconds,
                                    *resolved});
      } else
        return {};
    }
    catalog.variants.push_back(std::move(variant));
  }
  // Timing metadata cannot silently change the zero-based complete SegmentList timeline.
  const auto expected = static_cast<double>(catalog.variants.front().segments.size()) *
                        (catalog.variants.front().segments.empty()
                             ? 0
                             : catalog.variants.front().segments.front().duration);
  for (const auto &[node, key] :
       {std::pair{root, "mediaPresentationDuration"}, std::pair{period, "duration"}}) {
    if (const auto value = Property(node, key)) {
      if (!value->starts_with("PT") || !value->ends_with('S'))
        return {};
      const auto seconds = Decimal(value->substr(2, value->size() - 3));
      if (!seconds || std::abs(*seconds - expected) > 0.000001)
        return {};
    }
  }
  return catalog;
}
} // namespace
bool ValidateCatalog(const HttpClient &client, const Catalog &catalog) {
  if ((catalog.protocol != Protocol::Hls && catalog.protocol != Protocol::Dash) ||
      catalog.variants.empty() || catalog.variants.size() > 4 ||
      client.Resolve({}, catalog.source_url) != std::optional<std::string>{catalog.source_url})
    return false;
  std::set<std::string> ids;
  std::uint64_t previous = 0;
  const auto &timeline = catalog.variants.front().segments;
  for (const auto &variant : catalog.variants) {
    if (variant.id.empty() || variant.id.size() > 64 || !ids.insert(variant.id).second ||
        variant.bandwidth <= previous || variant.bandwidth > 1000000000 ||
        variant.segments.empty() || variant.segments.size() > 128 ||
        variant.segments.size() != timeline.size() ||
        client.Resolve(catalog.source_url, variant.initialization_url) !=
            std::optional<std::string>{variant.initialization_url})
      return false;
    previous = variant.bandwidth;
    double end = 0;
    for (std::size_t i = 0; i < variant.segments.size(); ++i) {
      const auto &segment = variant.segments[i];
      if (!std::isfinite(segment.start) || !std::isfinite(segment.duration) ||
          segment.duration <= 0 || segment.duration > 60 ||
          std::abs(segment.start - end) > 0.000001 ||
          client.Resolve(catalog.source_url, segment.url) !=
              std::optional<std::string>{segment.url} ||
          (i && segment.sequence <= variant.segments[i - 1].sequence) ||
          segment.sequence != timeline[i].sequence ||
          std::abs(segment.start - timeline[i].start) > 0.000001 ||
          std::abs(segment.duration - timeline[i].duration) > 0.000001)
        return false;
      end += segment.duration;
    }
  }
  return true;
}
std::optional<Catalog> LoadCatalog(const HttpClient &client, const std::string &url,
                                   Protocol protocol, const core::CancellationToken &token) {
  const auto canonical = client.Resolve({}, url);
  if (!canonical || (protocol != Protocol::Hls && protocol != Protocol::Dash))
    return {};
  const auto response = client.Get(*canonical, MaximumManifestBytes, token);
  if (!response || token.IsCancellationRequested())
    return {};
  auto catalog = protocol == Protocol::Hls ? Hls(client, *canonical, *response, token)
                                           : Dash(client, *canonical, *response);
  if (!catalog || token.IsCancellationRequested())
    return {};
  std::ranges::sort(catalog->variants, {}, &Variant::bandwidth);
  return ValidateCatalog(client, *catalog) ? std::move(catalog) : std::nullopt;
}
} // namespace nexora::media
