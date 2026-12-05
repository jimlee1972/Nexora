#include "Nexora/MotionMatching/MotionFeatureBaker.h"
#include <algorithm>
#include <array>
#include <bit>
#include <fstream>
#include <iostream>
#include <iterator>
#include <limits>
#include <stdexcept>
#include <string>
#include <utility>
using namespace nexora;
using namespace nexora::animation;
namespace {
void Require(bool ok, const char *message) {
  if (!ok)
    throw std::runtime_error(message);
}
const std::array<std::int32_t, 1> Parents{-1};
MotionMatchingClip Clip(std::uint64_t id = 9, unsigned frames = 2) {
  MotionMatchingClip c;
  c.id = id;
  c.looping = false;
  std::vector<JointPose> poses(frames);
  for (unsigned i = 0; i < frames; ++i)
    poses[i].translation.x = float(i) / float(frames - 1);
  Require(c.poses.Build(1, poses) && c.root_translation.BuildFromPoseStorage(1, c.poses),
          "packet compressed source");
  return c;
}
MotionFeatureBaker Bake(std::span<const MotionMatchingClip> clips) {
  MotionFeatureBaker baker;
  const std::vector<std::uint64_t> tags(clips.size(), 0x1000000000000001ULL);
  Require(baker.Build(Parents, clips, {{0}, {.25F}, .125F}, {7, std::vector<float>(9, 1)}, tags),
          "packet fixture bake");
  return baker;
}
void Write(const std::string &path, std::span<const std::uint8_t> bytes) {
  std::ofstream file(path, std::ios::binary | std::ios::trunc);
  file.write(reinterpret_cast<const char *>(bytes.data()), std::streamsize(bytes.size()));
  file.close();
  Require(bool(file), "packet write failed");
}
void Model() {
  std::array clips{Clip(10), Clip(9)};
  auto baked = Bake(clips);
  const auto bytes = baked.Encode();
  Require(bytes && !baked.IsLoaded() && baked.MatchesSources(Parents, clips), "bake source stamp");
  MotionFeatureBaker loaded;
  Require(!loaded.Encode() && !loaded.IsLoaded() && !loaded.MatchesSources(Parents, clips),
          "empty packet owner");
  Require(loaded.Load(*bytes) && loaded.IsLoaded() && !loaded.JointEvaluations() &&
              loaded.Fingerprint() == baked.Fingerprint() &&
              std::ranges::equal(loaded.Samples(), baked.Samples()) && loaded.Encode() == bytes,
          "loaded owns canonical exact table and never claims bake work");
  std::swap(clips[0], clips[1]);
  Require(loaded.MatchesSources(Parents, clips) && Bake(clips).Encode() == bytes,
          "clip order independent source/canonical encoding");
  const std::array<math::Matrix4, 1> inverse{};
  MotionMatchingRuntime runtime;
  Require(runtime.BindBaked(1, 7, Parents, inverse, clips, loaded), "source-matched playback");
  const auto query_features = loaded.Samples()[0].features;
  const PoseQuery query{7, query_features};
  Require(bool(runtime.Update(query, 1, 0)), "loaded real playback bootstrap");
  auto wrong = clips;
  wrong[0].looping = true;
  Require(!loaded.MatchesSources(Parents, wrong) &&
              !runtime.BindBaked(2, 7, Parents, inverse, wrong, loaded) &&
              runtime.Generation() == 1 && runtime.LastTick() == 1,
          "loop refusal preserves live generation/tick");
  wrong = clips;
  wrong[1].id = wrong[0].id;
  Require(!loaded.MatchesSources(Parents, wrong), "duplicate sources refused");
  wrong = clips;
  wrong[0] = Clip(wrong[0].id, 3);
  Require(!loaded.MatchesSources(Parents, wrong), "different NPS1 bytes refused");
  wrong = clips;
  const std::array keys{RootTranslationKey{0, {}}, RootTranslationKey{1, {2, 0, 0}}};
  Require(wrong[0].root_translation.Build(1, keys) && !loaded.MatchesSources(Parents, wrong),
          "different root curve refused");
  const std::array longer{RootTranslationKey{0, {}}, RootTranslationKey{2, {1, 0, 0}}};
  Require(wrong[0].root_translation.Build(2, longer) && !loaded.MatchesSources(Parents, wrong),
          "different duration refused");
  const std::array<std::int32_t, 1> wrong_rig{0};
  Require(!loaded.MatchesSources(wrong_rig, clips), "rig metadata mismatch refused");
  // Events do not contribute features; the existing playback Bind remains their validation gate.
  ClipEventTrack events;
  const std::array event{ClipEventKey{.5, 1, 0}};
  Require(events.Build(1, false, event), "packet event fixture");
  clips[0].events = events;
  Require(loaded.MatchesSources(Parents, clips) &&
              runtime.BindBaked(2, 7, Parents, inverse, clips, loaded),
          "events retain their independent admission");
  baked = {};
  loaded = {};
  clips = {};
  Require(bool(runtime.Update(query, 2, 0)), "playback owns data after packet/source teardown");
  std::cout << "MOTION_FEATURE_PACKET codec=1 canonical=1 source_order=1 rig=1 poses=1 root=1 "
               "duration=1 loops=1 events=1 bind_rollback=1 ownership=1 loaded_work0=1\n";
}
void Set(std::vector<std::uint8_t> &bytes, std::size_t at, std::uint64_t value,
         unsigned count = 4) {
  for (unsigned i = 0; i < count; ++i)
    bytes[at + i] = std::uint8_t(value >> (8 * i));
}
void Crc(std::vector<std::uint8_t> &bytes) {
  Set(bytes, 16, 0);
  std::uint32_t crc = ~0U;
  for (const auto byte : bytes) {
    crc ^= byte;
    for (unsigned i = 0; i < 8; ++i)
      crc = (crc >> 1) ^ (0xedb88320U & (0U - (crc & 1U)));
  }
  Set(bytes, 16, crc ^ 0xffffffffU);
}
void Limits() {
  const std::array clips{Clip()};
  auto owner = Bake(clips);
  const auto encoded = owner.Encode();
  Require(encoded && encoded->size() == 264, "golden packet dimensions");
  const auto original = owner.Samples().data();
  const auto fingerprint = owner.Fingerprint();
  auto refuse = [&](std::span<const std::uint8_t> bytes, MotionFeaturePacketLimits limits = {}) {
    Require(!owner.Load(bytes, limits) && owner.Samples().data() == original &&
                owner.Fingerprint() == fingerprint && !owner.IsLoaded() &&
                owner.JointEvaluations() == 4,
            "bad decode preserves previous owner and views/work provenance");
  };
  for (std::size_t size = 0; size < encoded->size(); ++size)
    refuse(std::span(*encoded).first(size));
  auto bad = *encoded;
  bad.push_back(0);
  refuse(bad);
  for (std::size_t i = 0; i < encoded->size(); ++i) {
    bad = *encoded;
    bad[i] ^= 1;
    refuse(bad);
  }
  // Recomputed CRC reaches semantic checks, rather than relying on corruption detection alone.
  for (const auto [at, value] : std::array<std::pair<std::size_t, std::uint32_t>, 23>{
           {{4, 2},    {20, 1},           {24, 513},        {28, 33},         {32, 33},
            {36, 17},  {40, 0},           {44, 65537},      {48, 0x7fc00000}, {52, 256},
            {56, 123}, {64, 0},           {68, 0},          {84, 123},        {92, 123},
            {100, 2},  {104, 1},          {108, 1},         {112, 0},         {116, 0xbf800000},
            {152, 0},  {160, 0x7f800000}, {172, 0x7fc00000}}}) {
    bad = *encoded;
    Set(bad, at, value);
    Crc(bad);
    // Source hashes are opaque compatibility identities, validated against actual sources at Bind.
    if (at == 84 || at == 92) {
      MotionFeatureBaker altered;
      Require(altered.Load(bad) && !altered.MatchesSources(Parents, clips),
              "source hash changes rejected at actual source admission");
    } else
      refuse(bad);
  }
  bad = *encoded;
  Set(bad, 80, 0x7ff00000); // Duration infinity, high word.
  Crc(bad);
  refuse(bad);
  bad = *encoded;
  Set(bad, 216, 0); // Second sample time duplicates first.
  Crc(bad);
  refuse(bad);
  refuse(*encoded, {263, 2});
  refuse(*encoded, {264, 1});
  refuse(*encoded, {MotionFeatureBaker::MaximumPacketBytes + 1, 2});
  Require(!owner.Encode({263, 2}) && !owner.Encode({264, 1}) && !owner.Encode({0, 2}) &&
              !owner.Encode({264, 65537}),
          "encode lowered/hard limits");
  std::vector<std::uint8_t> oversized(MotionFeatureBaker::MaximumPacketBytes + 1);
  refuse(oversized);
  std::vector<MotionMatchingClip> maximum;
  // BuildFromPoseStorage caps4096 keys; 16 clips of4096 nonloop samples reaches65536.
  for (unsigned i = 0; i < 16; ++i)
    maximum.push_back(Clip(i + 1, 4096));
  auto full = Bake(maximum);
  auto bytes = full.Encode();
  Require(bytes && full.Samples().size() == 65536 && owner.Load(*bytes) && owner.IsLoaded() &&
              !owner.JointEvaluations() && owner.MatchesSources(Parents, maximum) &&
              owner.Encode() == bytes,
          "maximum sample packet roundtrip");
  MotionFeatureBaker moved(std::move(owner));
  Require(!owner.Schema() && !owner.IsLoaded() && moved.IsLoaded() && moved.Encode() == bytes,
          "packet move provenance");
  Require(moved.Build(Parents, clips, {{0}, {.25F}, .125F}, {7, std::vector<float>(9, 1)}) &&
              !moved.IsLoaded() && moved.JointEvaluations() == 4,
          "fresh bake resets load provenance");
  std::cout << "MOTION_FEATURE_PACKET_LIMITS truncated=1 crc=1 header=1 semantic=1 quotas=1 "
               "samples65536=1 source_admission=1 rollback=1 move=1 provenance=1\n";
}
} // namespace
int main(int argc, char **argv) {
  try {
    const std::string mode = argc > 1 ? argv[1] : "model";
    if (mode == "--write" && argc == 3) {
      const std::array clips{Clip()};
      const auto packet = Bake(clips).Encode();
      Require(bool(packet), "write golden encode");
      Write(argv[2], *packet);
      Write(std::string(argv[2]) + ".nps", clips[0].poses.Bytes());
      std::cout << "PACKET_WRITTEN\n";
    } else if (mode == "--read" && argc == 3) {
      std::ifstream file(argv[2], std::ios::binary);
      Require(bool(file), "packet input missing");
      const std::vector<std::uint8_t> bytes{std::istreambuf_iterator<char>(file), {}};
      MotionFeatureBaker loaded;
      Require(loaded.Load(bytes), "process packet refused");
      const std::array clips{Clip()};
      Require(loaded.IsLoaded() && loaded.MatchesSources(Parents, clips) &&
                  loaded.Encode() == Bake(clips).Encode(),
              "independent process owns exact table");
      std::cout << "PACKET_READ loaded_work0=1 source_match=1 canonical=1\n";
    } else if (mode == "limits")
      Limits();
    else
      Model();
  } catch (const std::exception &e) {
    std::cerr << e.what() << '\n';
    return 1;
  }
}
