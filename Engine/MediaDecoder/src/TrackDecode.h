#pragma once
#include "Nexora/MediaDecoder/Audio.h"
#include "SegmentInput.h"

namespace nexora::media::detail {
struct TrackTimestamp final {
  std::int64_t pts{};
  int numerator{}, denominator{};
};
inline int SelectTrack(const AVFormatContext &format, bool video, bool multiplexed) {
  if (!multiplexed)
    return format.nb_streams == 1 ? 0 : -1;
  if (format.nb_streams != 2)
    return -1;
  int picture = -1, sound = -1;
  for (unsigned i = 0; i < 2; ++i) {
    if (!format.streams[i] || !format.streams[i]->codecpar)
      return -1;
    if (format.streams[i]->disposition & AV_DISPOSITION_ATTACHED_PIC)
      return -1;
    const auto &p = *format.streams[i]->codecpar;
    if (p.codec_type == AVMEDIA_TYPE_VIDEO && p.codec_id == AV_CODEC_ID_H264 && picture < 0)
      picture = static_cast<int>(i);
    else if (p.codec_type == AVMEDIA_TYPE_AUDIO && p.codec_id == AV_CODEC_ID_AAC && sound < 0)
      sound = static_cast<int>(i);
    else
      return -1;
  }
  return picture >= 0 && sound >= 0 ? (video ? picture : sound) : -1;
}
// Private explicit multiplexed selection; public single-track adapters remain strict.
VideoDecodeResult DecodeVideoTrack(const EncodedSegment &, VideoDecodeLimits,
                                   const core::CancellationToken &, bool, TrackTimestamp *);
AudioDecodeResult DecodeAudioTrack(const EncodedSegment &, AudioDecodeLimits,
                                   const core::CancellationToken &, bool, TrackTimestamp *);
} // namespace nexora::media::detail
