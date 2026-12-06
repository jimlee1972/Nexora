#pragma once
#include "GeneratedTextFixtureCodecs.h"
#include "Nexora/Network/PeerEntityViewStream.h"
#include "ReliableEntityEventTestData.h"
#include <string>
#include <string_view>
namespace generated_text_test {
using namespace stream_test;
using event_test::EventOptions;
using ActionCodec = nexora::network::generated::TextActionCodec;
using AvatarCodec = nexora::network::generated::TextAvatarCodec;
using EmptyCodec = nexora::network::generated::EmptyTextCodec;
inline const ReplicationSchema &EventSchema() { return ActionCodec::Schema(); }
inline std::string Text(std::uint64_t id, bool server = true) {
  using namespace std::string_view_literals;
  static constexpr std::array<std::string_view, 8> texts{""sv,
                                                         "ASCII"sv,
                                                         "\0A"sv,
                                                         "\xc2\x80\xdf\xbf"sv,
                                                         "\xe0\xa0\x80\xed\x9f\xbf"sv,
                                                         "\xee\x80\x80\xef\xbb\xbf\xef\xbf\xbf"sv,
                                                         "\xf0\x90\x80\x80\xf4\x8f\xbf\xbf"sv,
                                                         "e\xcc\x81\xe4\xb8\xad\xf0\x9f\x8e\xae"sv};
  return std::string(texts[(id + (server ? 0U : 3U)) % texts.size()]);
}
// Separate raw field writer: never calls generated_detail encoding helpers.
inline std::vector<std::byte> TextBytes(std::string_view text) {
  std::vector<std::byte> bytes;
  for (const char c : text)
    bytes.push_back(static_cast<std::byte>(static_cast<unsigned char>(c)));
  return bytes;
}
inline ActionCodec::Value Action(std::uint64_t id, std::size_t size = 4, bool server = true) {
  ActionCodec::Value result;
  result.id = id;
  result.value.body = Pattern(size, (server ? 17U : 71U) + static_cast<unsigned>(id));
  result.value.sequence = id;
  result.value.enabled = id % 2 == 1;
  result.value.text = Text(id, server);
  result.unknown = {{999, WireType::Bytes, {std::byte{0xab}, std::byte{0xcd}}}};
  return result;
}
inline ReliableEntityEvent Event(std::uint64_t id, std::uint64_t epoch = 1, std::size_t size = 4,
                                 bool server = true) {
  Snapshot payload;
  Require(ActionCodec::Encode(Action(id, size, server), payload) == GeneratedCodecResult::None,
          "actual generated bool and UTF8 event encode");
  return {epoch, id, {7, static_cast<std::uint32_t>(epoch)}, std::move(payload)};
}
inline ReliableEntityEvent ReferenceEvent(std::uint64_t id, std::uint64_t epoch = 1,
                                          std::size_t size = 4, bool server = true) {
  return {epoch,
          id,
          {7, static_cast<std::uint32_t>(epoch)},
          {id,
           {{1, WireType::Bytes, Pattern(size, (server ? 17U : 71U) + static_cast<unsigned>(id))},
            {2, WireType::Unsigned, Integer(id)},
            {3, WireType::Bytes, {id % 2 == 1 ? std::byte{1} : std::byte{0}}},
            {4, WireType::Bytes, TextBytes(Text(id, server))}},
           {{999, WireType::Bytes, {std::byte{0xab}, std::byte{0xcd}}}}}};
}
inline bool Same(const ActionCodec::Value &a, const ActionCodec::Value &b) {
  return a.id == b.id && a.present == b.present && a.unknown == b.unknown &&
         a.value.body == b.value.body && a.value.sequence == b.value.sequence &&
         a.value.enabled == b.value.enabled && a.value.text == b.value.text;
}
inline void ValidateGeneratedEvent(const ReliableEntityEvent &event, bool server) {
  ActionCodec::Value decoded;
  Require(ActionCodec::Decode(event.payload, decoded) == GeneratedCodecResult::None &&
              Same(decoded, Action(event.id, event.payload.fields[0].payload.size(), server)),
          "independent complete generated bool/string typed native event values");
}
inline AvatarCodec::Value Avatar(std::uint64_t id) {
  AvatarCodec::Value result;
  result.id = id;
  result.value.active = id % 2 == 1;
  result.value.private_label = Text(id + 3);
  result.value.initial_label = Text(id + 4);
  result.value.label = Text(id + 5);
  result.unknown = {{999, WireType::Bytes, {std::byte{5}}}};
  return result;
}
inline bool Same(const AvatarCodec::Value &a, const AvatarCodec::Value &b) {
  return a.id == b.id && a.present == b.present && a.unknown == b.unknown &&
         a.value.active == b.value.active && a.value.private_label == b.value.private_label &&
         a.value.initial_label == b.value.initial_label && a.value.label == b.value.label;
}
} // namespace generated_text_test
