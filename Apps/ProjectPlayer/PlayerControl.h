#pragma once
#include "../Common/PlayerScript.h"
#include "GameplayPlayer.h"
#include "GpuInspection.h"
#include "PlayerTools.h"
#include "SessionWire.h"

#include <chrono>
#include <sstream>
#include <thread>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <poll.h>
#endif

namespace nexora::player {
// Private, serialized stdio transport. Only the render thread touches gameplay, the
// surface or the module. No acquisition is held while waiting for the next command.
class PlayerControl {
  using Surface = Nexora::Presentation::RenderSurface;
  bool started_{}, running_{}, capture_{};
  unsigned remaining_{}, scriptGeneration_{};
  std::uint64_t tick_{};
  PlayerScript script_;
  struct Input {
    unsigned device{}, control{};
    double value{}, y{}, wheelX{}, wheelY{};
  };
  std::vector<Input> pending_;
  std::array<std::array<float, 256>, 4> held_{};

  static bool HasMessage() {
#ifdef _WIN32
    DWORD bytes{};
    return !PeekNamedPipe(GetStdHandle(STD_INPUT_HANDLE), nullptr, 0, nullptr, &bytes, nullptr) ||
           bytes;
#else
    pollfd fd{0, POLLIN, 0};
    return poll(&fd, 1, 0) > 0;
#endif
  }

  static bool End(std::istream &input) { return (input >> std::ws).eof(); }
  bool Queue(std::istream &input, bool standalone = true) {
    Input event;
    if (pending_.size() >= 256 || !(input >> event.device))
      return false;
    if (event.device == 4) {
      if (!(input >> event.value >> event.y >> event.wheelX >> event.wheelY))
        return false;
      for (auto v : {event.value, event.y, event.wheelX, event.wheelY})
        if (!std::isfinite(v) || std::abs(v) > 1000000)
          return false;
    } else if (!event.device || !(input >> event.control >> event.value) ||
               !PlayerScript::Valid(event.device, event.control) || !std::isfinite(event.value) ||
               std::abs(event.value) > 1 ||
               ((event.device != 3 || event.control < 32) && event.value != 0 && event.value != 1))
      return false;
    if (standalone && !End(input))
      return false;
    pending_.push_back(event);
    return true;
  }
  bool prepared_{}, hasInputCheckpoint_{}, resumeReplacement_{}, nativeBindings_{};
  std::vector<std::byte> handoff_;
  static NexoraInputSnapshot LegacyInput(std::uint64_t tick, auto key) {
    return {tick, key(NEXORA_INPUT_KEY_D) - key(NEXORA_INPUT_KEY_A),
            key(NEXORA_INPUT_KEY_W) - key(NEXORA_INPUT_KEY_S),
            key(NEXORA_INPUT_KEY_SPACE) ? 1U : 0U, 0};
  }
  bool PrepareSession(PlayerGameplay &gameplay, runtime::GameplayModuleHost &module,
                      runtime::GameSceneSession *session, std::string bytes,
                      std::span<const std::filesystem::path> library) {
    if (prepared_ || tick_ || running_ || !pending_.empty())
      return false;
    if (bytes.size() > session_wire::kMaxBytes)
      return false;
    std::istringstream in(std::move(bytes));
    std::uint64_t replacementGeneration = 2;
    const bool replacement = in.peek() == 'R';
    if (replacement != (resumeReplacement_ || module.GetReloadStats().successful_reloads == 1))
      return false;
    if (replacement) {
      std::string tag;
      if (!(in >> tag) || (resumeReplacement_ ? (tag != "R2" && tag != "R3") : tag != "R1"))
        return false;
      if (resumeReplacement_) {
        std::size_t length{};
        if (tag == "R3" &&
            (!(in >> replacementGeneration) || replacementGeneration < 3 ||
             replacementGeneration > 1 + runtime::GameplayModuleHost::kMaximumCheckpointReloads))
          return false;
        if (replacementGeneration - 1 > library.size() || module.Generation() || !(in >> length) ||
            !length || length > module.kMaximumStateBytes || in.get() != ' ')
          return false;
        handoff_.resize(length);
        if (!in.read(reinterpret_cast<char *>(handoff_.data()), length) || in.get() != ' ')
          return false;
      }
    }
    std::size_t size{};
    runtime::Id scene{}, request{};
    if (!(in >> scene >> gameplay.updates >> gameplay.fixed_updates >> request >> size) ||
        scene != gameplay.scene || size > module.kMaximumStateBytes ||
        bool(size) != (resumeReplacement_ || module.IsLoaded()) || in.get() != ' ')
      return false;
    std::vector<std::byte> state(size);
    if (size && !in.read(reinterpret_cast<char *>(state.data()), size))
      return false;
    // Reproduce the replacement's original pre-start import. The retired
    // binary is never opened on this path. Its launch identity is still pinned.
    if (resumeReplacement_ && !module.LoadReplacement(library[replacementGeneration - 2], handoff_,
                                                      replacementGeneration))
      return false;
    auto &world = gameplay.world.InternalWorld();
    if (!runtime::GameSceneSession::RestoreCheckpoint(in, world, session) ||
        (!session && !world.FindScene(scene)))
      return false;
    // Older World blocks either end here or continue directly with SP1.
    in >> std::ws;
    hasInputCheckpoint_ = !in.eof() && in.peek() == 'I';
    if (hasInputCheckpoint_) {
      if (!gameplay.actions.RestoreCheckpoint(in))
        return false;
      NexoraGameplayDeviceStateV1 device{};
      device.struct_size = sizeof(device);
      device.abi_version = 1;
      const auto api = gameplay.actions.Api();
      if (api.read_device(api.context, 0, &device) || !device.focused ||
          device.sequence > (1ULL << 53))
        return false;
      gameplay.input = LegacyInput(device.sequence, [&](unsigned key) {
        return gameplay.actions.ControlValue(0, NEXORA_INPUT_DEVICE_KEYBOARD, 0, key);
      });
    }
    // CT1 replaces setup replay with the configuration that survived all edits
    // and unloads. Only digest-pinned external media are supplied between phases.
    if (!in.eof())
      in >> std::ws;
    nativeBindings_ = !in.eof() && in.peek() == 'C';
    if (nativeBindings_) {
      std::string tag;
      unsigned generation{};
      runtime::Id target{};
      if (!hasInputCheckpoint_ || !(in >> std::setw(4) >> tag >> generation >> target) ||
          tag != "CT1" || target != script_.target || bool(generation) != bool(scriptGeneration_))
        return false;
      scriptGeneration_ = generation;
      if (!tools.simulation.RestoreConfiguration(in, world, tools.staticItems, session) ||
          !tools.simulation.Restore(in, true) || !tools.visuals.RestoreConfiguration(in) ||
          !(in >> std::setw(4) >> tag) || tag != "CE")
        return false;
    }
    const auto worldBytes = in.eof() ? in.view().size() : static_cast<std::size_t>(in.tellg());
    if (worldBytes > foundation::kCheckpointSectionBytes)
      return false;
    if (gameplay.get_twod) {
      std::string marker;
      std::uint64_t fingerprint{};
      std::size_t length{};
      if (!(in >> std::setw(4) >> marker >> fingerprint >> length) ||
          (marker != "SP1" && marker != "SP2") || !length ||
          length > foundation::kCheckpointSectionBytes || in.get() != ' ')
        return false;
      std::vector<std::byte> playback(length);
      if (!in.read(reinterpret_cast<char *>(playback.data()), length) ||
          !gameplay.restore_sprites || !gameplay.restore_sprites(playback) ||
          !gameplay.sprite_check)
        return false;
      const auto observed = gameplay.sprite_check();
      if (!observed || (marker == "SP2" ? observed->bindings : observed->geometry) != fingerprint)
        return false;
    }
    if (!End(in)) {
      const auto offset = in.tellg();
      if (offset < 0 ||
          !tools.PrepareAudio(gameplay.audio, std::as_bytes(std::span(in.view().substr(
                                                  static_cast<std::size_t>(offset))))))
        return false;
    }
    if (size) {
      if (!gameplay.RestoreModule(module, state))
        return false;
      std::vector<std::byte> check;
      if (gameplay.Probe(module, &check).status !=
              runtime::GameplayModuleHost::StateProbe::Status::Captured ||
          check != state)
        return false;
    }
    tools.RestoreRequest(request);
    resumeReplacement_ = false;
    prepared_ = true;
    return true;
  }

  void Checkpoint(PlayerGameplay &gameplay, bool probe = false,
                  runtime::GameSceneSession *session = nullptr,
                  runtime::GameplayModuleHost *module = nullptr, bool trace = false) {
    using Status = runtime::GameplayModuleHost::StateProbe::Status;
    runtime::GameplayModuleHost::StateProbe captured{};
    const bool full = module && !probe;
    std::vector<std::byte> native;
    if (module) {
      captured = gameplay.Probe(*module, full ? &native : nullptr);
      if (captured.status == Status::Failed) {
        std::cout << R"({"ok":false,"code":"module_capture_failed"})" << std::endl;
        return;
      }
    }
    std::ostringstream out;
    out << std::setprecision(17) << tick_;
    const auto &world = gameplay.world.InternalWorld();
    auto append = [&](const runtime::Scene *scene) {
      if (!scene)
        return false;
      if (module)
        out << ' ' << scene->id << ' ' << static_cast<unsigned>(scene->state) << ' '
            << scene->persistent << ' ' << scene->name.size() << ' ' << scene->name;
      out << ' ' << scene->entities.size();
      if (out.tellp() > (2u << 20))
        return false;
      for (auto &entity : scene->entities) {
        out << ' ' << entity.id;
        control::WritePose(out, entity.transform);
        if (probe)
          out << ' ' << entity.parent << ' ' << entity.light_data.intensity << ' '
              << entity.camera_data.vertical_field_of_view;
        if (module)
          out << ' ' << entity.camera << ' ' << entity.light << ' ' << entity.mesh_renderer << ' '
              << entity.camera_data.near_plane << ' ' << entity.camera_data.far_plane << ' '
              << entity.mesh_data.mesh << ' ' << entity.mesh_data.material.shader;
        if (out.tellp() > (2u << 20))
          return false;
      }
      return true;
    };
    bool valid = true;
    std::ostringstream header;
    std::optional<std::vector<std::byte>> playback, audio;
    if (full) {
      const bool sprites = bool(gameplay.get_twod);
      if (sprites && gameplay.save_sprites)
        playback = gameplay.save_sprites();
      const auto fingerprint =
          playback && gameplay.sprite_check ? gameplay.sprite_check() : std::nullopt;
      if (captured.status == Status::Unsupported ||
          module->GetReloadStats().successful_reloads >
              runtime::GameplayModuleHost::kMaximumCheckpointReloads ||
          (sprites && !fingerprint)) {
        std::cout << R"({"ok":false,"code":"unsupported"})" << std::endl;
        return;
      }
      if (module->GetReloadStats().successful_reloads) {
        if (handoff_.empty() || handoff_.size() > module->kMaximumStateBytes) {
          std::cout << R"({"ok":false,"code":"unsupported"})" << std::endl;
          return;
        }
        if (module->Generation() == 2)
          header << "R2 ";
        else
          header << "R3 " << module->Generation() << ' ';
        header << handoff_.size() << ' ';
        header.write(reinterpret_cast<const char *>(handoff_.data()), handoff_.size());
        header << ' ';
      }
      header << gameplay.scene << ' ' << gameplay.updates << ' ' << gameplay.fixed_updates << ' '
             << tools.LastRequest() << ' ' << native.size() << ' ';
      if (!native.empty())
        header.write(reinterpret_cast<const char *>(native.data()), native.size());
      valid = runtime::GameSceneSession::SaveCheckpoint(header, world, session) &&
              gameplay.actions.SaveCheckpoint(header << ' ') &&
              tools.simulation.SaveConfiguration(header << " CT1 " << scriptGeneration_ << ' '
                                                        << script_.target << std::setprecision(17));
      if (valid) {
        tools.simulation.Save(header);
        tools.visuals.SaveConfiguration(header);
        header << " CE";
        valid = bool(header) && header.view().size() <= foundation::kCheckpointSectionBytes;
      }
      if (valid && sprites) {
        header << " SP2 " << fingerprint->bindings << ' ' << playback->size() << ' ';
        valid = bool(header) && !playback->empty() &&
                playback->size() <= foundation::kCheckpointSectionBytes &&
                header.view().size() + playback->size() <= session_wire::kMaxBytes;
      }
      if (valid) {
        audio = gameplay.audio.Checkpoint();
        valid = audio &&
                (header.view().size() + (playback ? playback->size() : 0) + 1 + audio->size() <=
                 session_wire::kMaxBytes);
      }
      out << " 0";
    } else if (session) {
      auto view = session->View();
      out << ' ' << view.primary << ' ' << view.camera << ' ' << view.instances.size();
      for (auto &instance : view.instances) {
        out << ' ' << instance.scene << ' ' << instance.asset.ToString();
        if (!module && !append(world.FindScene(instance.scene))) {
          valid = false;
          break;
        }
      }
    }
    if (!full && module) {
      // Include module-created scenes outside the package catalog as well.
      out << ' ' << gameplay.scene << ' ' << world.SceneRecords().size();
      for (const auto &scene : world.SceneRecords())
        if (!append(&scene)) {
          valid = false;
          break;
        }
    } else if (!full && !session)
      valid = append(world.FindScene(gameplay.scene));
    if (!valid) {
      std::cout << R"({"ok":false,"code":"limit"})" << std::endl;
      return;
    }
    for (auto &device : held_)
      control::SaveValues(out, device);
    out << ' ' << pending_.size();
    for (auto &e : pending_) {
      out << ' ' << e.device;
      if (e.device == 4)
        out << ' ' << e.value << ' ' << e.y << ' ' << e.wheelX << ' ' << e.wheelY;
      else
        out << ' ' << e.control << ' ' << e.value;
    }
    tools.visuals.canvas.Save(out);
    if (!full)
      tools.simulation.Save(out);
    std::optional<std::uint64_t> mixer, transitions;
    if (trace) {
      out << ' ' << world.IdWatermark();
      tools.SaveBindings(out);
      mixer = gameplay.audio.ReplayFingerprint();
      transitions = session ? session->TransitionFingerprint() : std::optional<std::uint64_t>{0};
      if (!mixer || !transitions) {
        std::cout << R"({"ok":false,"code":"invalid_state"})" << std::endl;
        return;
      }
    } else if (full) {
      out << " 4";
      tools.SaveBindings(out);
    } else if (!tools.SaveAudio(out, gameplay.audio, probe)) {
      std::cout << R"({"ok":false,"code":"unsupported_voice"})" << std::endl;
      return;
    }
    auto state = out.str();
    if (probe) {
      // Deterministic replay check only. Never deserialize native module bytes.
      std::uint64_t token = 14695981039346656037ULL;
      for (unsigned char byte : state)
        token = (token ^ byte) * 1099511628211ULL;
      std::cout << R"({"ok":true,"tick":)" << tick_ << R"(,"progress":")" << token << '"';
      if (trace)
        std::cout << R"(,"mixer":")" << *mixer << R"(","transitions":")" << *transitions << '"';
      if (module) {
        std::cout << R"(,"moduleBytes":)" << captured.bytes << R"(,"moduleState":")";
        if (captured.status == Status::Captured)
          std::cout << captured.fingerprint;
        else
          std::cout << (captured.status == Status::NotLoaded ? "absent" : "unsupported");
        std::cout << '"';
      }
      std::cout << "}\n" << std::flush;
      return;
    }
    if (state.size() > (2u << 20) ||
        state.find_first_not_of("0123456789eE+-. ") != std::string::npos) {
      std::cout << R"({"ok":false,"code":"limit"})" << std::endl;
      return;
    }
    std::cout << R"({"ok":true,"tick":)" << tick_ << R"(,"state":")" << state << '"';
    if (full) {
      std::cout << R"(,"nativeBindings":true)";
      if (module->GetReloadStats().successful_reloads)
        std::cout << R"(,"reloaded":true)";
      const auto size =
          header.view().size() + (playback ? playback->size() : 0) + 1 + audio->size();
      const bool streamed = size > session_wire::kInlineBytes;
      if (streamed)
        std::cout << R"(,"worldBytes":)" << size << "}" << std::endl;
      else
        std::cout << R"(,"world":")";
      session_wire::WriteHex(std::cout, std::as_bytes(std::span(header.view())));
      if (playback)
        session_wire::WriteHex(std::cout, *playback);
      constexpr std::array separator = {std::byte{' '}};
      session_wire::WriteHex(std::cout, separator);
      session_wire::WriteHex(std::cout, *audio);
      if (streamed) {
        std::cout << std::endl;
        return;
      }
      std::cout << '"';
    }
    std::cout << "}" << std::endl;
  }
  // Only invoked on a fresh, paused process. A rejected candidate must exit.
  bool Restore(PlayerGameplay &gameplay, std::span<const std::byte> bytes,
               runtime::GameSceneSession *session = nullptr) {
    if (bytes.empty() || bytes.size() > (2u << 20) || tick_ || !pending_.empty())
      return false;
    auto &world = gameplay.world.InternalWorld();
    auto scene = world.FindScene(gameplay.scene);
    std::istringstream in(std::string(reinterpret_cast<const char *>(bytes.data()), bytes.size()));
    std::size_t count{};
    if (!(in >> tick_ >> count) || tick_ > (1ULL << 53) ||
        (prepared_ ? count != 0 : !scene || scene->entities.size() != count))
      return false;
    std::vector<runtime::TransformWrite> writes;
    writes.reserve(count);
    for (std::size_t index = 0; index < count; ++index) {
      const auto &entity = scene->entities[index];
      runtime::Id id{};
      runtime::Transform pose;
      if (!(in >> id) || entity.id != id || !control::ReadPose(in, pose))
        return false;
      writes.push_back({id, pose});
    }
    for (unsigned d = 0; d < held_.size(); ++d)
      for (unsigned c = 0; c < held_[d].size(); ++c) {
        auto &v = held_[d][c];
        if (!(in >> v) || !control::Bounded(std::abs(v), 1) ||
            (v && (!d || !PlayerScript::Valid(d, c) || ((d != 3 || c < 32) && v != 1))))
          return false;
      }
    if (prepared_ && hasInputCheckpoint_) {
      if (gameplay.input.sequence != tick_)
        return false;
      for (unsigned d = 1; d < held_.size(); ++d)
        for (unsigned c = 0; c < held_[d].size(); ++c)
          if (gameplay.actions.ControlValue(0, d, 0, c) != held_[d][c])
            return false;
    } else {
      // Older snapshots have the held controls, but lack the previous frame's edges.
      for (unsigned d = 1; d < held_.size(); ++d)
        for (unsigned c = 0; c < held_[d].size(); ++c)
          if (held_[d][c] && !gameplay.actions.Submit(0, d, 0, c, held_[d][c]))
            return false;
      if (!gameplay.actions.RebaseFrame(tick_))
        return false;
      gameplay.input = LegacyInput(
          tick_, [&](unsigned key) { return held_[NEXORA_INPUT_DEVICE_KEYBOARD][key]; });
    }
    if (!(in >> count) || count > 256)
      return false;
    for (std::size_t i = 0; i < count; ++i)
      if (!Queue(in, false))
        return false;
    if (!tools.visuals.canvas.Restore(in) || !tools.visuals.TexturesReady() ||
        (!(prepared_ && nativeBindings_) && !tools.simulation.Restore(in)) ||
        !tools.RestoreAudio(in, gameplay.audio) || !world.SetTransforms(writes))
      return false;
    if (!tools.simulation.HasSkin())
      return true;
    std::vector<runtime::StaticRenderItem> items(tools.staticItems.begin(),
                                                 tools.staticItems.end());
    if (session) {
      auto live = runtime::CaptureGameSceneRenderItems(session->View());
      if (!live)
        return false;
      items = std::move(*live);
    }
    return tools.simulation.Deform(items, world);
  }
  void Reply(PlayerGameplay &gameplay, runtime::GameplayModuleHost &module, Surface &surface,
             PlayerGpuBudget &budget, GpuInspection *profile = nullptr, runtime::Id id = 0,
             const std::string &baseline = {}) {
    const auto observed = budget.SessionDiagnostics(surface.Diagnostics());
    std::cout << std::setprecision(17) << R"({"ok":true,"tick":)" << tick_ << R"(,"running":)"
              << (running_ ? "true" : "false") << R"(,"presentedFrames":)"
              << observed.presentedFrames << R"(,"pendingInputs":)" << pending_.size()
              << R"(,"moduleGeneration":)" << module.Generation() << R"(,"scriptGeneration":)"
              << scriptGeneration_ << R"(,"scriptTarget":")" << script_.target << '"'
              << R"(,"software_rasterizer":)" << (observed.softwareRasterizer ? "true" : "false");
    if (prepared_ && nativeBindings_)
      std::cout << R"(,"nativeBindings":true)";
    if (id) {
      if (auto e = gameplay.world.InternalWorld().FindEntity(id)) {
        const auto &t = e->transform;
        std::cout << R"(,"parent":")" << e->parent << R"(","meshRenderer":)"
                  << (e->mesh_renderer ? "true" : "false");
        if (e->camera)
          std::cout << R"(,"camera":{"verticalFov":)" << e->camera_data.vertical_field_of_view
                    << R"(,"near":)" << e->camera_data.near_plane << R"(,"far":)"
                    << e->camera_data.far_plane << '}';
        if (e->light)
          std::cout << R"(,"intensity":)" << e->light_data.intensity;
        std::cout << R"(,"rotation":[)" << t.qx << ',' << t.qy << ',' << t.qz << ',' << t.qw
                  << R"(],"scale":[)" << t.sx << ',' << t.sy << ',' << t.sz << ']';
        std::cout << R"(,"position":[)" << t.x << ',' << t.y << ',' << t.z << ']';
      } else
        std::cout << R"(,"position":null)";
    }
    if (profile) {
      profile->Snapshot(surface);
      profile->Write(std::cout, budget, observed, observed.gpuTiming, surface.CompletedGpuSlots(),
                     baseline);
    }
    std::cout << "}\n" << std::flush;
  }

public:
  explicit PlayerControl(bool resumeReplacement = false) : resumeReplacement_(resumeReplacement) {}
  control::PlayerTools tools;
  void ReportFailure(runtime::GameplayModuleHost &module) const {
    const auto failure = module.GetFailureState();
    std::ostringstream message;
    message << "Controlled Player failed after tick " << tick_;
    if (failure.callback != runtime::GameplayModuleHost::CallbackFailure::None)
      message << " in "
              << (failure.callback == runtime::GameplayModuleHost::CallbackFailure::FixedUpdate
                      ? "FixedUpdate"
                      : "Update")
              << " (result " << failure.result << ", generation " << failure.generation << ')';
    std::cerr << message.str() << '\n';
    core::WriteDiagnostic(core::LogLevel::Error, "PlayerControl", message.str());
  }
  bool Capture() const { return capture_; }
  bool Advance() const { return started_ && !capture_; }
  bool Next(PlayerGameplay &gameplay, runtime::GameplayModuleHost &module, Surface &surface,
            PlayerGpuBudget &budget, GpuInspection &profile,
            std::span<const std::filesystem::path> library, bool allowProgram,
            runtime::GameSceneSession *session = nullptr,
            const runtime::LoadedGameProject *project = nullptr) {
    if (!started_ || remaining_ || capture_)
      return true;
    while (std::cout) {
      if (!HasMessage()) {
        if (running_)
          return true;
        if (surface.PumpEvents() != Nexora::Presentation::SurfaceStatus::Ready)
          return false;
        std::this_thread::sleep_for(std::chrono::milliseconds(8));
        continue;
      }
      std::array<char, 8193> line{};
      if (!std::cin.getline(line.data(), line.size()))
        return false;
      std::istringstream input(line.data());
      std::string op;
      input >> op;
      if ((resumeReplacement_ && op != "session_prepare" && op != "script" && op != "blob" &&
           op != "stop") ||
          (prepared_ && op != "session_restore" && op != "tool" && op != "blob" && op != "stop")) {
        std::cout << R"({"ok":false,"code":"invalid_checkpoint"})" << std::endl;
        return false;
      }
      runtime::Id id{};
      if (op == "tool" || op == "blob") {
        if (!tools.Handle(input, op == "blob", running_, gameplay, surface, session, project,
                          prepared_ && nativeBindings_))
          return false;
        if (running_)
          return true;
        continue;
      }
      if (op == "session_probe" && !running_ && control::End(input)) {
        const auto stats = session ? session->Stats() : runtime::GameSceneStats{};
        const auto sprites = gameplay.sprite_check
                                 ? gameplay.sprite_check()
                                 : std::optional{PlayerGameplay::SpriteSignature{}};
        if (!sprites)
          std::cout << R"({"ok":false,"code":"invalid_state"})" << std::endl;
        else {
          std::cout << R"({"ok":true,"bindings":")" << module.Generation() << ' '
                    << stats.audio_bindings << ' ' << stats.playing_audio << ' '
                    << stats.physics_bindings << ' ' << stats.character_bindings << ' '
                    << bool(gameplay.sprite_check) << ' ' << sprites->geometry << '"';
          if (gameplay.sprite_check)
            std::cout << R"(,"spriteBindings":")" << sprites->bindings << '"';
          std::cout << '}' << std::endl;
        }
        continue;
      }
      if ((op == "progress" || op == "progress_v2" || op == "progress_v3") && !running_ &&
          control::End(input)) {
        Checkpoint(gameplay, true, session, op == "progress" ? nullptr : &module,
                   op == "progress_v3");
        continue;
      }
      if (op == "session_save" && !running_ && End(input)) {
        Checkpoint(gameplay, false, session, &module);
        continue;
      }
      if (op == "session_prepare" || op == "session_restore") {
        std::size_t length{};
        std::string bytes;
        const bool prepare = op == "session_prepare";
        if (!(input >> length) || !End(input) || running_ ||
            (!prepare && (!prepared_ || length > (2u << 20))) ||
            !session_wire::ReadHex(std::cin, length, bytes) ||
            !(prepare ? PrepareSession(gameplay, module, session, std::move(bytes), library)
                      : Restore(gameplay, std::as_bytes(std::span(bytes)), session))) {
          std::cout << R"({"ok":false,"code":"invalid_checkpoint"})" << std::endl;
          return false;
        }
        if (op == "session_restore")
          prepared_ = false;
        Reply(gameplay, module, surface, budget);
        continue;
      }
      if (op == "checkpoint" || op == "restore") {
        std::vector<std::byte> bytes;
        if (op == "restore" && !control::PlayerTools::Payload(input, bytes))
          return false;
        if (running_ || !allowProgram || module.Generation() || !control::End(input)) {
          std::cout << R"({"ok":false,"code":"invalid_state"})" << std::endl;
          if (running_)
            return true;
        } else if (op == "checkpoint")
          Checkpoint(gameplay);
        else if (Restore(gameplay, bytes))
          Reply(gameplay, module, surface, budget);
        else {
          std::cout << R"({"ok":false,"code":"invalid_checkpoint"})" << std::endl;
          return false;
        }
        continue;
      }
      if (op == "stop")
        return false;
      if (op == "pause" || op == "resume")
        running_ = op == "resume";
      else if (op == "status" && input >> id && End(input)) {
        Reply(gameplay, module, surface, budget, nullptr, id);
        if (running_)
          return true;
        continue;
      } else if (op == "profile") {
        std::string baseline;
        if (!End(input) &&
            (!(input >> baseline) || (baseline != "set" && baseline != "clear") || !End(input))) {
          std::cout << R"({"ok":false,"code":"invalid_argument"})" << std::endl;
          continue;
        }
        Reply(gameplay, module, surface, budget, &profile, 0, baseline);
        if (running_)
          return true;
        continue;
      } else if (op == "step" && !running_) {
        unsigned count{};
        if (input >> count && count && count <= 600 && End(input)) {
          remaining_ = count;
          return true;
        }
        std::cout << R"({"ok":false,"code":"invalid_steps"})" << std::endl;
        continue;
      } else if (op == "capture" && !running_) {
        capture_ = true;
        return true;
      } else if (op == "script" && !running_ && allowProgram) {
        PlayerScript candidate;
        if (scriptGeneration_ == std::numeric_limits<unsigned>::max() ||
            !(input >> candidate.target) || !candidate.ReadRules(input) || !End(input) ||
            (candidate.target && !gameplay.world.InternalWorld().FindEntity(candidate.target))) {
          std::cout << R"({"ok":false,"code":"invalid_script"})" << std::endl;
          continue;
        }
        script_ = std::move(candidate);
        ++scriptGeneration_;
      } else if (op == "reload" && !running_ && !library.empty()) {
        const auto index = module.GetReloadStats().successful_reloads;
        if (index >= library.size() || !gameplay.ReloadModule(module, library[index], handoff_)) {
          std::cerr << "Gameplay reload rejected: " << static_cast<int>(module.GetReloadFailure())
                    << '\n';
          std::cout << R"({"ok":false,"code":"reload_failed"})" << std::endl;
          continue;
        }
        tools.simulation.Reconcile(gameplay.world.InternalWorld());
      } else if (op != "input" || !Queue(input)) {
        std::cout << R"({"ok":false,"code":"invalid_state"})" << std::endl;
        continue;
      }
      Reply(gameplay, module, surface, budget);
      if (running_)
        return true;
    }
    return false;
  }

  bool Apply(PlayerGameplay &gameplay, Nexora::Presentation::SurfaceFrameInfo frame) {
    if (!Advance())
      return true;
    auto &actions = gameplay.actions;
    if (!actions.BeginFrame() || !actions.SetFocused(true))
      return false;
    for (const auto &e : pending_) {
      if (e.device == 4) {
        tools.visuals.canvas.Pointer(e.value, e.y);
        if (!actions.SubmitPointer(0, e.value, e.y, e.wheelX, e.wheelY))
          return false;
      } else {
        auto &value = held_[e.device][e.control];
        if (e.device == NEXORA_INPUT_DEVICE_MOUSE && !e.control && !value && e.value)
          tools.visuals.canvas.Press(frame);
        value = static_cast<float>(e.value);
        if (!actions.Submit(0, e.device, 0, e.control, value))
          return false;
      }
    }
    pending_.clear();
    const auto &keys = held_[NEXORA_INPUT_DEVICE_KEYBOARD];
    gameplay.input = LegacyInput(tick_ + 1, [&](unsigned key) { return keys[key]; });
    if (!tools.simulation.Step(gameplay.world.InternalWorld()))
      return false;
    if (!script_.target)
      return true;
    auto e = gameplay.world.InternalWorld().FindEntity(script_.target);
    if (!e)
      return false;
    auto pose = e->transform;
    for (const auto &r : script_.rules) {
      const double amount = (r.device ? held_[r.device][r.control] : 1.) / 60.;
      pose =
          runtime::WithPosition(pose, pose.x + amount * r.velocity[0],
                                pose.y + amount * r.velocity[1], pose.z + amount * r.velocity[2]);
    }
    return gameplay.world.SetTransform(script_.target, pose);
  }

  void Delivered(PlayerGameplay &gameplay, runtime::GameplayModuleHost &module, Surface &surface,
                 PlayerGpuBudget &budget, GpuInspection &profile) {
    // Scene publication and module callbacks may have removed control targets
    // after Step. Keep probes and dry-run saves read-only at the paused boundary.
    tools.simulation.Reconcile(gameplay.world.InternalWorld());
    if (Advance())
      ++tick_;
    started_ = true;
    if (remaining_)
      --remaining_;
    if (!running_ && !remaining_)
      Reply(gameplay, module, surface, budget, capture_ ? &profile : nullptr);
    capture_ = false;
  }
};
} // namespace nexora::player
