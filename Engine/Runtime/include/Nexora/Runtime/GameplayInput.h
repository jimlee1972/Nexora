#pragma once
#include "Nexora/Runtime/Api.h"
#include "nexora/gameplay_input.h"
#include <array>
#include <cstdint>
#include <iosfwd>
#include <map>
#include <memory>
#include <thread>
#include <tuple>
#include <vector>

namespace nexora::runtime {
// Owner thread only. BeginFrame clears transitions, Submit updates actions immediately;
// repeated captures never consume transitions. Tables borrow this object until destruction.
class NEXORA_RUNTIME_API GameplayInput final {
public:
  GameplayInput();
  GameplayInput(const GameplayInput &) = delete;
  GameplayInput &operator=(const GameplayInput &) = delete;
  [[nodiscard]] NexoraGameplayInputApiV1 Api() noexcept;
  bool BeginFrame() noexcept;
  // Preserve restored holds and reset transient edges when importing a legacy tick.
  bool RebaseFrame(std::uint64_t sequence) noexcept;
  bool Submit(std::uint32_t user, std::uint32_t device, std::uint32_t device_id,
              std::uint32_t control, float value);
  bool SubmitPointer(std::uint32_t user, double x, double y, double wheelX = 0, double wheelY = 0);
  bool SetFocused(bool focused);
  bool Disconnect(std::uint32_t device, std::uint32_t device_id);
  // Owner-thread snapshots do not acquire hardware. Import commits in place only after validation.
  [[nodiscard]] bool SaveCheckpoint(std::ostream &) const;
  [[nodiscard]] bool RestoreCheckpoint(std::istream &);
  [[nodiscard]] float ControlValue(std::uint32_t user, std::uint32_t device,
                                   std::uint32_t device_id, std::uint32_t control) const noexcept;
  // Owner-thread, unpublished reload branch. Copies bindings, held/edge/pointer state,
  // focus, active device and sequence; no native input is acquired. Allocation may throw.
  [[nodiscard]] std::unique_ptr<GameplayInput> ForkForReload() const;

private:
  struct ReloadCopy final {};
  GameplayInput(const GameplayInput &, ReloadCopy);
  struct Action {
    std::vector<NexoraGameplayInputBindingV1> bindings;
    float value{};
    bool pressed{}, released{};
  };
  using Control = std::tuple<std::uint32_t, std::uint32_t, std::uint32_t>;
  struct User {
    std::map<std::uint32_t, Action> actions;
    std::map<Control, float> controls;
    std::uint32_t device{}, device_id{};
    double x{}, y{}, delta_x{}, delta_y{}, wheel_x{}, wheel_y{};
    bool pointer_anchored{};
  };
  bool Owner() const noexcept;
  static float ActionValue(const User &, const Action &);
  void Evaluate(User &user);
  int32_t Bind(std::uint32_t user, std::uint32_t action,
               const NexoraGameplayInputBindingV1 *binding);
  int32_t Clear(std::uint32_t user, std::uint32_t action);
  std::array<User, 8> users_;
  std::thread::id owner_;
  std::uint64_t sequence_{};
  bool focused_{true};
};
} // namespace nexora::runtime
