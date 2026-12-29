#pragma once
#include "../Common/PlayerScript.h"
#include "GameplayPlayer.h"
#include "GpuInspection.h"
#include "PlayerTools.h"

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
  bool Queue(std::istringstream &input) {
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
    if (!End(input))
      return false;
    pending_.push_back(event);
    return true;
  }
  void Reply(PlayerGameplay &gameplay, runtime::GameplayModuleHost &module, Surface &surface,
             PlayerGpuBudget &budget, GpuInspection *profile = nullptr, runtime::Id id = 0) {
    const auto observed = budget.SessionDiagnostics(surface.Diagnostics());
    std::cout << std::setprecision(17) << R"({"ok":true,"tick":)" << tick_ << R"(,"running":)"
              << (running_ ? "true" : "false") << R"(,"presentedFrames":)"
              << observed.presentedFrames << R"(,"pendingInputs":)" << pending_.size()
              << R"(,"moduleGeneration":)" << module.Generation() << R"(,"scriptGeneration":)"
              << scriptGeneration_ << R"(,"scriptTarget":")" << script_.target << '"'
              << R"(,"software_rasterizer":)" << (observed.softwareRasterizer ? "true" : "false");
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
      profile->Write(std::cout, budget, observed, observed.gpuTiming);
    }
    std::cout << "}\n" << std::flush;
  }

public:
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
            PlayerGpuBudget &budget, GpuInspection &profile, const std::filesystem::path &library,
            bool allowProgram, runtime::GameSceneSession *session = nullptr,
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
      runtime::Id id{};
      if (op == "tool" || op == "blob") {
        if (!tools.Handle(input, op == "blob", running_, gameplay, surface, session, project))
          return false;
        if (running_)
          return true;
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
        Reply(gameplay, module, surface, budget, &profile);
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
        if (!(input >> candidate.target) || !candidate.ReadRules(input) || !End(input) ||
            (candidate.target && !gameplay.world.InternalWorld().FindEntity(candidate.target))) {
          std::cout << R"({"ok":false,"code":"invalid_script"})" << std::endl;
          continue;
        }
        script_ = std::move(candidate);
        ++scriptGeneration_;
      } else if (op == "reload" && !running_ && !library.empty()) {
        if (module.GetReloadStats().successful_reloads || !module.Reload(library)) {
          std::cerr << "Gameplay reload rejected: " << static_cast<int>(module.GetReloadFailure())
                    << '\n';
          std::cout << R"({"ok":false,"code":"reload_failed"})" << std::endl;
          continue;
        }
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
    gameplay.input = {tick_ + 1, keys[NEXORA_INPUT_KEY_D] - keys[NEXORA_INPUT_KEY_A],
                      keys[NEXORA_INPUT_KEY_W] - keys[NEXORA_INPUT_KEY_S],
                      keys[NEXORA_INPUT_KEY_SPACE] ? 1U : 0U, 0};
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
