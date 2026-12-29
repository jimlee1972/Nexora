#pragma once
#include "ControlVisuals.h"
#include "Nexora/Runtime/GameSceneSession.h"
#include "Nexora/Runtime/Wave.h"
#include <charconv>
#include <cmath>
#include <iomanip>

namespace nexora::player::control {
class PlayerTools {
  bool restoringMixer_{};
  std::map<Id, Id> sources_;
  // Change token for the WAVE payload. A UUID alone survives reimport.
  std::map<Id, Id> waveRevisions_;
  Id nextSource_ = 0x6e78000000000000ULL, lastRequest_{};
  bool Audio(const std::string &op, std::istream &in, std::ostream &out,
             runtime::GameplayAudio &audio, const std::vector<std::byte> &payload) {
    auto api = audio.Api();
    auto ctx = api.context;
    if (op == "audio_status") {
      std::uint32_t available{};
      if (api.output_available(ctx, &available))
        return false;
      out << R"(,"available":)" << (available ? "true" : "false") << R"(,"mixedFrames":)"
          << audio.MixedFrames();
      return End(in);
    }
    std::string bus;
    float gain{};
    if (op == "audio_mix") {
      if (!(in >> bus >> gain) || !End(in))
        return false;
      auto index = bus == "master" ? 0u : bus == "music" ? 1u : bus == "sfx" ? 2u : 3u;
      if (restoringMixer_)
        return index < 3 && std::isfinite(gain) && gain >= 0 && gain <= 16;
      return api.set_bus_gain(ctx, index, gain) == 0;
    }
    Id id{};
    if (!(in >> id) || !id)
      return false;
    if (op == "audio_source") {
      if (!End(in) || (!sources_.contains(id) && sources_.size() >= 64))
        return false;
      auto target = sources_.contains(id) ? sources_.at(id) : nextSource_ + 1;
      // Direct restore has already published exactly the generations seen by the module.
      // Replay media validation and rebuild CLI handles without registering a new generation.
      if (restoringMixer_ ? !runtime::audio::InspectWave(payload)
                          : !audio.RegisterWave(target, payload))
        return false;
      Id revision = 14695981039346656037ULL;
      for (auto value : payload)
        revision = (revision ^ std::to_integer<unsigned>(value)) * 1099511628211ULL;
      if (!sources_.contains(id))
        nextSource_ = target;
      waveRevisions_[target] = revision;
      sources_[id] = target;
      return true;
    }
    if (op == "audio_play") {
      bool loop{};
      if (!sources_.contains(id) || !(in >> bus >> loop >> gain) || !End(in) ||
          (bus != "music" && bus != "sfx"))
        return false;
      NexoraAudioPlayDesc desc{sources_.at(id), bus == "music" ? 1u : 2u, loop, gain};
      Id voice{};
      if (api.play(ctx, &desc, &voice))
        return false;
      out << R"(,"voice":")" << voice << '"';
      return true;
    }
    std::string action;
    if (op != "audio_voice" || !(in >> action >> gain) || !End(in))
      return false;
    if (action == "status") {
      std::uint32_t playing{};
      if (api.is_playing(ctx, id, &playing))
        return false;
      out << R"(,"playing":)" << (playing ? "true" : "false");
      if (auto cursor = audio.VoiceCursor(id))
        out << R"(,"cursor":)" << *cursor;
      return true;
    }
    if (action == "stop")
      return !api.stop(ctx, id);
    if (action == "gain")
      return !api.set_gain(ctx, id, gain);
    return (action == "pause" || action == "resume") && !api.set_paused(ctx, id, action == "pause");
  }
  bool Scene(const std::string &op, std::istream &in, std::ostream &out, PlayerGameplay &gameplay,
             runtime::GameSceneSession *session, const runtime::LoadedGameProject *project) {
    if (op == "player_scenes") {
      unsigned offset{}, limit{};
      if (!(in >> offset >> limit) || !limit || limit > 128 || !End(in))
        return false;
      out << R"(,"primary":")" << (session ? session->View().primary : gameplay.scene)
          << R"(","catalog":[)";
#if NEXORA_GAMEPLAY_SIMULATION_ENABLED
      constexpr auto ray = "true";
#else
      constexpr auto ray = "false";
#endif
#if NEXORA_PRESENTATION_ENABLED
      constexpr auto animation = "true";
#else
      constexpr auto animation = "false";
#endif
      bool comma = false;
      if (project)
        for (auto &entry : project->Scenes()) {
          // Game catalog validation excludes controls, quotes and backslashes.
          out << (comma ? "," : "") << R"({"asset":")" << entry.id.ToString() << R"(","path":)"
              << std::quoted(entry.path) << "}";
          comma = true;
        }
      out << R"(],"raycast3d":)" << ray << R"(,"animation":)" << animation << R"(,"instances":[)";
      comma = false;
      auto instance = [&](Id id, std::string asset) {
        auto scene = gameplay.world.InternalWorld().FindScene(id);
        if (!scene)
          return;
        out << (comma ? "," : "") << R"({"id":")" << id << R"(","asset":")" << asset
            << R"(","total":)" << scene->entities.size() << R"(,"entities":[)";
        unsigned n = 0;
        for (std::size_t index = offset; index < scene->entities.size() && n < limit; ++index) {
          const auto &e = scene->entities[index];
          out << (n++ ? ",\"" : "\"") << e.id << '"';
        }
        out << "]}";
        comma = true;
      };
      if (session)
        for (auto &item : session->View().instances)
          instance(item.scene, item.asset.ToString());
      else
        instance(gameplay.scene, "");
      out << ']';
      NexoraSceneTransitionV1 status{sizeof(NexoraSceneTransitionV1), 0, 0, 0, 0, 0};
      if (session && lastRequest_ &&
          session->Status(lastRequest_, status) == runtime::GameSceneError::None)
        out << R"(,"transition":{"request":")" << status.request << R"(","state":)" << status.state
            << R"(,"result":)" << status.result << '}';
      return true;
    }
    if (!session)
      return false;
    Id request{};
    if (op == "player_scene_load") {
      std::string asset, mode;
      bool persistent{};
      if (!(in >> asset >> mode >> persistent) || !End(in) ||
          (mode != "additive" && mode != "replace"))
        return false;
      auto uuid = runtime::AssetUuid::Parse(asset);
      if (!uuid || session->RequestLoad(*uuid,
                                        mode == "additive" ? runtime::GameSceneLoadMode::Additive
                                                           : runtime::GameSceneLoadMode::Replace,
                                        persistent, request) != runtime::GameSceneError::None)
        return false;
    } else {
      Id scene{};
      if (op != "player_scene_unload" || !(in >> scene) || !End(in) ||
          session->RequestUnload(scene, request) != runtime::GameSceneError::None)
        return false;
    }
    lastRequest_ = request;
    out << R"(,"request":")" << request << '"';
    return true;
  }

public:
  Id LastRequest() const { return lastRequest_; }
  void RestoreRequest(Id request) { lastRequest_ = request; }
  void SaveBindings(std::ostream &out) const {
    out << ' ' << lastRequest_ << ' ' << nextSource_ << ' ' << sources_.size();
    for (auto [source, asset] : sources_)
      out << ' ' << source << ' ' << asset << ' ' << waveRevisions_.at(asset);
  }
  bool SaveAudio(std::ostream &out, const runtime::GameplayAudio &audio,
                 bool legacy = false) const {
    auto state = audio.CapturePlayback();
    if (!state)
      return false;
    out << (legacy ? " 2 " : " 3 ") << state->next_id << ' ' << state->rate << ' '
        << state->voices.size();
    if (!legacy)
      for (auto gain : *state->gains)
        out << ' ' << gain;
    for (auto &v : state->voices) {
      if (!waveRevisions_.contains(v.asset))
        return false;
      out << ' ' << v.id << ' ' << v.asset << ' ' << waveRevisions_.at(v.asset) << ' ' << v.slot
          << ' ' << v.bus << ' ' << v.loop << ' ' << v.paused << ' ' << v.gain << ' ' << v.cursor;
    }
    return true;
  }
  bool PrepareAudio(runtime::GameplayAudio &audio, std::span<const std::byte> bytes) {
    if (restoringMixer_ || !audio.RestoreCheckpoint(bytes))
      return false;
    restoringMixer_ = true;
    return true;
  }
  bool RestoreAudio(std::istream &in, runtime::GameplayAudio &audio) {
    // Original checkpoints end immediately after skin bindings.
    if (End(in))
      return !restoringMixer_;
    unsigned version{}, count{};
    if (restoringMixer_) {
      Id request{}, next{};
      if (!(in >> version >> request >> next >> count) || version != 4 || request != lastRequest_ ||
          next != nextSource_ || count != sources_.size())
        return false;
      for (const auto &[source, asset] : sources_) {
        Id key{}, target{}, revision{};
        if (!(in >> key >> target >> revision) || key != source || target != asset ||
            revision != waveRevisions_.at(asset))
          return false;
      }
      if (!End(in))
        return false;
      restoringMixer_ = false;
      return true;
    }
    runtime::GameplayAudio::Playback state;
    if (!(in >> version >> state.next_id >> state.rate >> count) ||
        (version != 2 && version != 3) || count > 64)
      return false;
    if (version == 3)
      for (auto &gain : state.gains.emplace())
        if (!(in >> gain))
          return false;
    state.voices.resize(count);
    for (auto &v : state.voices) {
      Id revision{};
      if (!(in >> v.id >> v.asset >> revision >> v.slot >> v.bus >> v.loop >> v.paused >> v.gain >>
            v.cursor) ||
          !waveRevisions_.contains(v.asset) || waveRevisions_.at(v.asset) != revision)
        return false;
    }
    return End(in) && audio.RestorePlayback(state);
  }
  std::span<const runtime::StaticRenderItem> staticItems;
  // A media frame must be consumed even when a running player rejects the request.
  static bool Payload(std::istream &in, std::vector<std::byte> &bytes) {
    std::size_t count{};
    if (!(in >> count) || !count || count > (16u << 20))
      return false;
    std::string hex(2 * count, '\0');
    if (!std::cin.read(hex.data(), static_cast<std::streamsize>(hex.size())) ||
        std::cin.get() != '\n')
      return false;
    bytes.resize(count);
    for (std::size_t i = 0; i < count; ++i) {
      unsigned v{};
      auto begin = hex.data() + 2 * i;
      auto result = std::from_chars(begin, begin + 2, v, 16);
      if (result.ec != std::errc{} || result.ptr != begin + 2)
        return false;
      bytes[i] = std::byte(v);
    }
    return true;
  }

  Simulation simulation;
  Visuals visuals;
  bool Handle(std::istream &in, bool blob, bool running, PlayerGameplay &gameplay,
              gfx::RenderSurface &surface, runtime::GameSceneSession *session,
              const runtime::LoadedGameProject *project, bool restoringBindings) {
    std::vector<std::byte> bytes;
    if (blob && !Payload(in, bytes))
      return false;
    std::ostringstream out;
    out << std::setprecision(17);
    std::string op;
    in >> op;
    bool ok = false;
    std::string_view code = "invalid_argument";
    if (running)
      code = "invalid_state";
    else if (restoringBindings) {
      if (blob && op == "audio_source")
        ok = Audio(op, in, out, gameplay.audio, bytes);
      else if (blob && op == "material_texture")
        ok = visuals.RestoreTexture(in, std::move(bytes));
      else
        code = "invalid_checkpoint";
    }
#if !defined(NEXORA_PLAYER_TEXT)
    else if (op == "ui_font" || op == "ui_label")
      code = "unsupported";
#endif
    else if (op.starts_with("player_scene"))
      ok = Scene(op, in, out, gameplay, session, project);
    else if (op.starts_with("audio_")) {
      ok = Audio(op, in, out, gameplay.audio, bytes);
      if (op == "audio_play" && !ok)
        code = "playback_unavailable";
    }
#if !NEXORA_PRESENTATION_ENABLED
    else if (op.starts_with("animation_"))
      code = "unsupported";
#endif
#if !NEXORA_GAMEPLAY_SIMULATION_ENABLED
    else if (op == "physics3d_raycast")
      code = "unsupported";
#endif
    else if (op == "animation_skin" || op == "animation_skin_status" || op == "animation_unskin") {
      if (session && op == "animation_skin") {
        auto items = runtime::CaptureGameSceneRenderItems(session->View());
        ok = items && simulation.SkinCommand(op, in, out, gameplay.world.InternalWorld(), *items);
      } else
        ok = simulation.SkinCommand(op, in, out, gameplay.world.InternalWorld(), staticItems);
    } else if (op.starts_with("physics3d_") || op.starts_with("animation_"))
      ok = simulation.Command(op, in, out, gameplay.world.InternalWorld());
    else
      ok = visuals.Command(op, in, out, gameplay.world, surface, std::move(bytes));
    if (ok)
      std::cout << R"({"ok":true)" << out.str() << "}\n" << std::flush;
    else
      std::cout << R"({"ok":false,"code":")" << code << "\"}\n" << std::flush;
    return true;
  }
};
} // namespace nexora::player::control
