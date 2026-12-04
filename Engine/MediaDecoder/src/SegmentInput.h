#pragma once
#include "Nexora/MediaDecoder/Decoder.h"
extern "C" {
#include <libavformat/avformat.h>
#include <libavutil/error.h>
#include <libavutil/mem.h>
}
#include <algorithm>
#include <cerrno>
#include <cmath>
#include <cstring>
#include <string_view>
namespace nexora::media::detail {
inline bool Input(const EncodedSegment &s) {
  return s.ticket.id && s.ticket.epoch && std::isfinite(s.ticket.start) && s.ticket.start >= 0 &&
         s.ticket.start <= 1e9 && std::isfinite(s.ticket.duration) && s.ticket.duration >= 1e-6 &&
         s.ticket.duration <= 60 && !s.initialization.empty() && !s.media.empty() &&
         s.initialization.size() <= MaximumInitializationBytes &&
         s.media.size() <= MaximumSegmentBytes;
}
inline std::uint64_t Big(std::span<const std::byte> bytes) {
  std::uint64_t value = 0;
  for (auto b : bytes)
    value = (value << 8) | std::to_integer<std::uint8_t>(b);
  return value;
}
// Require complete bounded top-level independent-fragment boxes before native parsing.
inline bool Boxes(std::span<const std::byte> bytes, bool initialization) {
  unsigned count = 0, ftyp = 0, moov = 0, moof = 0, mdat = 0;
  while (!bytes.empty()) {
    if (++count > 64 || bytes.size() < 8)
      return false;
    std::uint64_t size = Big(bytes.first(4));
    const std::string_view type(reinterpret_cast<const char *>(bytes.data() + 4), 4);
    std::size_t header = 8;
    if (size == 1) {
      if (bytes.size() < 16)
        return false;
      size = Big(bytes.subspan(8, 8));
      header = 16;
    }
    if (size < header || size > bytes.size())
      return false;
    if (initialization) {
      if (type == "ftyp") {
        if (count != 1 || ++ftyp != 1)
          return false;
      } else if (type == "moov") {
        if (++moov != 1)
          return false;
      } else if (type != "free")
        return false;
    } else {
      if (type == "moof") {
        if (++moof != 1 || mdat)
          return false;
      } else if (type == "mdat") {
        if (!moof || ++mdat != 1)
          return false;
      } else if (type != "styp" && type != "sidx" && type != "free")
        return false;
    }
    bytes = bytes.subspan(static_cast<std::size_t>(size));
  }
  return initialization ? ftyp == 1 && moov == 1 : moof == 1 && mdat == 1;
}
struct Reader final {
  std::vector<std::byte> bytes;
  std::size_t at{};
  core::CancellationToken token;
  static int Read(void *context, std::uint8_t *destination, int length) {
    auto &r = *static_cast<Reader *>(context);
    if (r.token.IsCancellationRequested())
      return AVERROR_EXIT;
    if (length <= 0)
      return AVERROR(EINVAL);
    if (r.at == r.bytes.size())
      return AVERROR_EOF;
    const auto amount =
        std::min<std::size_t>(static_cast<std::size_t>(length), r.bytes.size() - r.at);
    std::memcpy(destination, r.bytes.data() + r.at, amount);
    r.at += amount;
    return static_cast<int>(amount);
  }
  static std::int64_t Seek(void *context, std::int64_t offset, int whence) {
    auto &r = *static_cast<Reader *>(context);
    if (r.token.IsCancellationRequested())
      return AVERROR_EXIT;
    whence &= ~AVSEEK_FORCE;
    const auto size = static_cast<std::int64_t>(r.bytes.size());
    if (whence == AVSEEK_SIZE)
      return size;
    const auto base = whence == SEEK_SET   ? 0
                      : whence == SEEK_CUR ? static_cast<std::int64_t>(r.at)
                      : whence == SEEK_END ? size
                                           : -1;
    if (base < 0 || offset < -base || offset > size - base)
      return AVERROR(EINVAL);
    r.at = static_cast<std::size_t>(base + offset);
    return static_cast<std::int64_t>(r.at);
  }
};

enum class OpenError { None, Container, Unavailable };
// Noncopyable memory-only custom AVIO lifetime shared by video and audio adapters.
struct MemorySegment {
  Reader reader;
  AVFormatContext *format{};
  AVIOContext *io{};
  MemorySegment(const EncodedSegment &encoded, const core::CancellationToken &token)
      : reader{{}, 0, token} {
    reader.bytes.reserve(encoded.initialization.size() + encoded.media.size());
    reader.bytes.insert(reader.bytes.end(), encoded.initialization.begin(),
                        encoded.initialization.end());
    reader.bytes.insert(reader.bytes.end(), encoded.media.begin(), encoded.media.end());
  }
  MemorySegment(const MemorySegment &) = delete;
  MemorySegment &operator=(const MemorySegment &) = delete;
  ~MemorySegment() {
    avformat_close_input(&format);
    if (io) {
      av_freep(&io->buffer);
      avio_context_free(&io);
    }
  }
  OpenError Open() {
    auto *buffer = static_cast<unsigned char *>(av_malloc(32768));
    if (!buffer)
      return OpenError::Unavailable;
    io = avio_alloc_context(buffer, 32768, 0, &reader, Reader::Read, nullptr, Reader::Seek);
    if (!io) {
      av_free(buffer);
      return OpenError::Unavailable;
    }
    format = avformat_alloc_context();
    if (!format)
      return OpenError::Unavailable;
    format->pb = io;
    format->flags |= AVFMT_FLAG_CUSTOM_IO;
    format->io_open = [](AVFormatContext *, AVIOContext **, const char *, int, AVDictionary **) {
      return AVERROR(EACCES);
    };
    format->interrupt_callback = {
        [](void *p) { return static_cast<Reader *>(p)->token.IsCancellationRequested() ? 1 : 0; },
        &reader};
    return avformat_open_input(&format, nullptr, av_find_input_format("mov"), nullptr) < 0
               ? OpenError::Container
               : OpenError::None;
  }
};
} // namespace nexora::media::detail
