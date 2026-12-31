#include "Nexora/Presentation/RenderSurface.h"

#include "SceneTextureStream.h"
#include "SurfaceCreation.h"
#include <atomic>
#include <limits>
#include <thread>
#include <utility>
#include <vector>

namespace Nexora::Presentation {
namespace {
std::uint64_t NextUiResourceDomain() noexcept {
  static std::atomic<std::uint64_t> last{0};
  auto previous = last.load(std::memory_order_relaxed);
  while (previous != std::numeric_limits<std::uint64_t>::max())
    if (last.compare_exchange_weak(previous, previous + 1, std::memory_order_relaxed))
      return previous + 1;
  return 0;
}
} // namespace

struct RenderSurface::State final {
  std::unique_ptr<Window::IWindowSystem> windows;
  Window::WindowHandle window;
  std::unique_ptr<ISurface> surface;
  SurfaceDescriptor descriptor{};
  detail::SurfaceCreation creation;
  SurfaceStatus OpenBackend() {
    return creation.Create(
        descriptor, frame, borderless, *windows, CreateSurface,
        [](auto delay) { std::this_thread::sleep_for(delay); }, surface);
  }
  std::optional<detail::SceneTextureStream> stream;
  SurfaceStatus PrepareStream(bool force = false) {
    if (!stream)
      return SurfaceStatus::Ready;
    return stream->Begin(
        surface->Diagnostics().gpuMemory,
        [&](const auto &ids) { return surface->RetireSceneTextures(ids); }, force);
  }
  SurfaceInputSnapshot input;
  SurfaceFrameInfo frame;
  std::vector<Window::WindowEvent> events;
  std::uint64_t uiResourceDomain = 0;
  bool closeRequested = false;
  // A streamed scene retry may have presented but failed to acquire the replacement.
  bool budgetPresented = false;
  bool windowDestroyed = false;
  bool destroyed = false;
  bool borderless = false;
};

RenderSurface::RenderSurface(std::unique_ptr<State> state) noexcept : state_(std::move(state)) {}
RenderSurface::~RenderSurface() { static_cast<void>(DrainAndDestroy()); }
RenderSurface::RenderSurface(RenderSurface &&) noexcept = default;
RenderSurface &RenderSurface::operator=(RenderSurface &&) noexcept = default;

SurfaceStatus RenderSurface::PumpEvents() {
  if (!state_ || state_->destroyed)
    return SurfaceStatus::SurfaceLost;
  const auto pumped = state_->windows->PumpEvents();
  state_->events.assign(pumped.begin(), pumped.end());
  for (const auto &event : state_->events) {
    ++state_->input.sequence;
    switch (event.type) {
    case Window::WindowEventType::CloseRequested:
      state_->closeRequested = true;
      break;
    case Window::WindowEventType::WindowDestroyed:
      state_->closeRequested = true;
      state_->windowDestroyed = true;
      break;
    case Window::WindowEventType::Resized:
      state_->frame.width = event.width;
      state_->frame.height = event.height;
      state_->surface->NotifyWindowExtent(event.width, event.height);
      break;
    case Window::WindowEventType::DpiChanged:
      state_->frame.dpiScale = event.scale;
      break;
    case Window::WindowEventType::FocusChanged:
      state_->input.focused = event.value0 != 0;
      break;
    case Window::WindowEventType::Key:
      state_->input.lastKey = event.value0;
      state_->input.lastKeyDown = event.value1 != 0;
      break;
    case Window::WindowEventType::Pointer:
      state_->input.pointerX = event.value0;
      state_->input.pointerY = event.value1;
      break;
    default:
      break;
    }
  }
  if (state_->closeRequested)
    return SurfaceStatus::SurfaceLost;
  Window::WindowMetrics metrics;
  const auto metricsStatus = state_->windows->Metrics(state_->window, metrics);
  if (metricsStatus == Window::WindowError::InvalidHandle) {
    // The server may have destroyed the window after the event pump completed.
    state_->closeRequested = state_->windowDestroyed = true;
    return SurfaceStatus::SurfaceLost;
  }
  if (metricsStatus == Window::WindowError::None) {
    if (state_->frame.width != metrics.width || state_->frame.height != metrics.height)
      state_->surface->NotifyWindowExtent(metrics.width, metrics.height);
    state_->frame = {metrics.width, metrics.height, metrics.dpiScale};
    state_->borderless = metrics.borderless;
  }
  return SurfaceStatus::Ready;
}

SurfaceStatus RenderSurface::StartMetalTrace(std::string_view path) {
  return !state_ || state_->destroyed || !state_->surface ? SurfaceStatus::SurfaceLost
                                                          : state_->surface->StartMetalTrace(path);
}

SurfaceStatus RenderSurface::BeginFrame() {
  const auto status = PumpEvents();
  if (status != SurfaceStatus::Ready)
    return status;
  state_->budgetPresented = false;
  const auto prepared = state_->PrepareStream();
  return prepared == SurfaceStatus::Ready ? state_->surface->Acquire() : prepared;
}

SurfaceStatus RenderSurface::RecreateDevice(bool acquire) {
  if (!state_ || state_->destroyed || state_->windowDestroyed || state_->closeRequested)
    return SurfaceStatus::SurfaceLost;
  const auto domain = NextUiResourceDomain();
  if (!domain)
    return SurfaceStatus::Unsupported;
  const auto drained = state_->surface->DrainAndDestroy();
  if (drained != SurfaceStatus::Ready && drained != SurfaceStatus::DeviceLost)
    return drained;
  state_->budgetPresented = false;
  state_->surface.reset();
  state_->uiResourceDomain = domain;
  if (state_->stream)
    state_->stream.emplace();
  const auto previous = state_->frame;
  state_->destroyed = true;
  SurfaceStatus status;
  try {
    status = state_->OpenBackend();
  } catch (...) {
    (void)state_->windows->Destroy(state_->window);
    throw;
  }
  if (status != SurfaceStatus::Ready) {
    (void)state_->windows->Destroy(state_->window);
    if (status == SurfaceStatus::SurfaceLost)
      state_->closeRequested = true;
    // BudgetExceeded from Acquire means the device exists and may be used next frame.
    return status == SurfaceStatus::BudgetExceeded ? SurfaceStatus::DeviceLost : status;
  }
  state_->destroyed = false;
  return detail::SurfaceCreation::Resume(*state_->surface, acquire, previous, state_->frame);
}

SurfaceStatus RenderSurface::RestartBudgetFrame() { return RestartBudgetFrame({}); }
SurfaceStatus RenderSurface::RestartBudgetFrame(std::span<const std::uint64_t> retire) {
  const auto status = EndFrame();
  if (status != SurfaceStatus::Ready)
    return status;
  if (!retire.empty()) {
    const auto released = RetireSpriteTextures(retire);
    if (released != SurfaceStatus::Ready)
      return released;
  }
  return state_->surface->Acquire();
}

SurfaceStatus RenderSurface::CompositeScene() {
  return !state_ || state_->destroyed ? SurfaceStatus::SurfaceLost
                                      : state_->surface->CompositeScene();
}

std::vector<std::byte> RenderSurface::PresentRgba8() {
  if (!state_ || state_->destroyed)
    return {};
  return state_->surface->PresentRgba8();
}
SurfaceStatus RenderSurface::EndFrame() {
  if (state_ && state_->budgetPresented) {
    state_->budgetPresented = false;
    return SurfaceStatus::Ready;
  }
  return !state_ || state_->destroyed ? SurfaceStatus::SurfaceLost : state_->surface->Present();
}

SurfaceStatus RenderSurface::CompositeRgba8(std::span<const std::byte> pixels, std::uint32_t width,
                                            std::uint32_t height) {
  return !state_ || state_->destroyed ? SurfaceStatus::SurfaceLost
                                      : state_->surface->CompositeRgba8(pixels, width, height);
}

SurfaceStatus RenderSurface::RenderUi(const UiDrawData &draw_data) {
  return !state_ || state_->destroyed ? SurfaceStatus::SurfaceLost
                                      : state_->surface->RenderUi(draw_data);
}

SurfaceStatus RenderSurface::ReleaseSceneTextures(std::span<const std::uint64_t> ids) {
  if (!state_ || state_->destroyed)
    return SurfaceStatus::SurfaceLost;
  const auto status = state_->surface->ReleaseSceneTextures(ids);
  if (status == SurfaceStatus::Ready && state_->stream)
    state_->stream->Forget(ids);
  return status;
}

SurfaceStatus RenderSurface::RetireSpriteTextures(std::span<const std::uint64_t> ids) {
  return !state_ || state_->destroyed ? SurfaceStatus::SurfaceLost
                                      : state_->surface->RetireSpriteTextures(ids);
}

SurfaceStatus RenderSurface::ReleaseSpriteTextures(std::span<const std::uint64_t> ids) {
  return !state_ || state_->destroyed ? SurfaceStatus::SurfaceLost
                                      : state_->surface->ReleaseSpriteTextures(ids);
}

SurfaceStatus RenderSurface::DrawSprites(const UiDrawData &sprites, const UiDrawData &overlay,
                                         bool instanceQuads, std::uint32_t background) {
  if (!state_ || state_->destroyed)
    return SurfaceStatus::SurfaceLost;
  auto prepared = PrepareSpriteDraws(sprites, overlay, state_->frame.width, state_->frame.height,
                                     instanceQuads, background);
  if (!prepared)
    return SurfaceStatus::InvalidDescriptor;
  auto view = prepared->View();
  view.atlasPrefetch = sprites.atlasPrefetch;
  return RenderUi(view);
}

bool RenderSurface::SupportsTwoDLinear() const noexcept {
  return state_ && !state_->destroyed && state_->surface && state_->surface->SupportsTwoDLinear();
}
bool RenderSurface::SupportsTwoDShadows() const noexcept {
  return state_ && !state_->destroyed && state_->surface && state_->surface->SupportsTwoDShadows();
}
bool RenderSurface::SupportsTwoDBloom() const noexcept {
  return state_ && !state_->destroyed && state_->surface && state_->surface->SupportsTwoDBloom();
}

SurfaceStatus RenderSurface::DrawSpritesLinear(const UiDrawData &sprites, const UiDrawData &overlay,
                                               bool instanceQuads, std::uint32_t background,
                                               const std::array<std::uint32_t, 4> &viewport,
                                               const TwoDLighting *lighting) {
  if (!state_ || state_->destroyed)
    return SurfaceStatus::SurfaceLost;
  if (!state_->surface->SupportsTwoDLinear())
    return SurfaceStatus::Unsupported;
  auto prepared = PrepareSpriteDraws(sprites, {}, state_->frame.width, state_->frame.height,
                                     instanceQuads, background);
  if (!prepared)
    return SurfaceStatus::InvalidDescriptor;
  const TwoDLinearDrawData data{prepared->View(), overlay, viewport, lighting};
  if (!ValidateTwoDLinearDraws(data, state_->frame.width, state_->frame.height))
    return SurfaceStatus::InvalidDescriptor;
  return state_->surface->DrawTwoDLinear(data);
}

SurfaceStatus RenderSurface::DrawScene(const SceneDrawData &draw_data) {
  if (!state_ || state_->destroyed)
    return SurfaceStatus::SurfaceLost;
  if (!state_->stream)
    return state_->surface->DrawScene(draw_data);
  const auto submit = [&](const auto &packet) { return state_->surface->DrawScene(packet); };
  auto status = state_->stream->Draw(draw_data, submit);
  if (status != SurfaceStatus::BudgetExceeded || state_->stream->Level() == 2)
    return status;
  status = EndFrame();
  if (status != SurfaceStatus::Ready)
    return status;
  status = state_->PrepareStream(true);
  if (status == SurfaceStatus::Ready)
    status = state_->surface->Acquire();
  state_->budgetPresented = status == SurfaceStatus::BudgetExceeded;
  return status == SurfaceStatus::Ready ? state_->stream->Draw(draw_data, submit) : status;
}
std::optional<SceneTextureReference> RenderSurface::SceneTexture() const noexcept {
  return state_ && !state_->destroyed && state_->surface ? state_->surface->SceneTexture()
                                                         : std::nullopt;
}

bool RenderSurface::PrepareSceneSkinning() {
  return state_ && !state_->destroyed && state_->surface && state_->surface->PrepareSceneSkinning();
}
bool RenderSurface::SupportsSceneGeometryResidency() const noexcept {
  return state_ && !state_->destroyed && state_->surface &&
         state_->surface->SupportsSceneGeometryResidency();
}

bool RenderSurface::SupportsBoundedSceneViews() const noexcept {
  return state_ && !state_->destroyed && state_->surface &&
         state_->surface->SupportsBoundedSceneViews();
}

bool RenderSurface::CloseRequested() const noexcept { return !state_ || state_->closeRequested; }

bool RenderSurface::CancelCloseRequest() noexcept {
  if (!state_ || state_->destroyed || state_->windowDestroyed || !state_->closeRequested)
    return false;
  state_->closeRequested = false;
  return true;
}

const SurfaceInputSnapshot &RenderSurface::Input() const noexcept {
  static const SurfaceInputSnapshot empty;
  return state_ ? state_->input : empty;
}

const SurfaceFrameInfo &RenderSurface::FrameInfo() const noexcept {
  static const SurfaceFrameInfo empty;
  return state_ ? state_->frame : empty;
}

std::span<const Window::WindowEvent> RenderSurface::Events() const noexcept {
  return state_ ? std::span<const Window::WindowEvent>(state_->events)
                : std::span<const Window::WindowEvent>{};
}

Window::WindowError RenderSurface::Resize(std::uint32_t width, std::uint32_t height) {
  return state_ && !state_->destroyed ? state_->windows->Resize(state_->window, width, height)
                                      : Window::WindowError::InvalidHandle;
}

Window::WindowError RenderSurface::SetImeCandidatePosition(std::int32_t x, std::int32_t y) {
  return state_ && !state_->destroyed
             ? state_->windows->SetImeCandidatePosition(state_->window, x, y)
             : Window::WindowError::InvalidHandle;
}

SurfaceMemoryProfile RenderSurface::ProfileGpuMemory(std::uint64_t since) const {
  return state_ && state_->surface ? state_->surface->ProfileGpuMemory(since)
                                   : SurfaceMemoryProfile{};
}
std::span<const SurfaceGpuTiming> RenderSurface::CompletedGpuSlots() const noexcept {
  if (!state_ || !state_->surface)
    return {};
  return state_->surface->CompletedGpuSlots();
}

SurfaceDiagnostics RenderSurface::Diagnostics() const noexcept {
  if (!state_ || !state_->surface)
    return {};
  auto result = state_->surface->Diagnostics();
  result.creationBudgetRetries = state_->creation.retries;
  result.creationBudgetResizes = state_->creation.resizes;
  return result;
}

std::uint64_t RenderSurface::UiResourceDomain() const noexcept {
  return state_ && !state_->destroyed ? state_->uiResourceDomain : 0;
}

SurfaceStatus RenderSurface::DrainAndDestroy() {
  if (!state_ || state_->destroyed)
    return SurfaceStatus::Ready;
  const auto status = state_->surface->DrainAndDestroy();
  if (status != SurfaceStatus::Ready)
    return status;
  const auto windowStatus = state_->windows->Destroy(state_->window);
  if (windowStatus != Window::WindowError::None)
    return windowStatus == Window::WindowError::WrongThread ? SurfaceStatus::WrongThread
                                                            : SurfaceStatus::SurfaceLost;
  state_->destroyed = true;
  return SurfaceStatus::Ready;
}

Window::WindowError RenderSurface::Show(bool visible) {
  if (!state_ || state_->destroyed || state_->windowDestroyed)
    return Window::WindowError::InvalidHandle;
  return state_->windows->Show(state_->window, visible);
}

bool RenderSurface::Borderless() const noexcept { return state_ && state_->borderless; }
Window::WindowError RenderSurface::ConfigureWindow(std::uint32_t width, std::uint32_t height,
                                                   bool borderless, bool resizable) {
  using Window::WindowError;
  if (!state_ || state_->destroyed || state_->windowDestroyed || state_->closeRequested)
    return WindowError::InvalidHandle;
  if (!width || !height || width > 16384 || height > 16384)
    return WindowError::InvalidDescriptor;
#if defined(__APPLE__)
  // Spaces fullscreen is not the borderless desktop mode promised by this service.
  (void)borderless;
  (void)resizable;
  return WindowError::Unsupported;
#else
  const auto error = state_->windows->SetResizable(state_->window, resizable);
  if (error != WindowError::None)
    return error;
  state_->creation.resizable = resizable;
  if (borderless != state_->borderless) {
    const auto changed = state_->windows->SetFullscreen(state_->window, borderless);
    if (changed != WindowError::None)
      return changed;
    state_->borderless = borderless;
    // Restoring the saved window rectangle takes precedence over the request extent.
    if (!borderless)
      return WindowError::None;
  }
  return borderless ? WindowError::None : Resize(width, height);
#endif
}

RenderSurfaceResult CreateRenderSurface(const RenderSurfaceDescriptor &descriptor) {
  if (descriptor.width == 0 || descriptor.height == 0)
    return {{}, SurfaceStatus::InvalidDescriptor, "render surface extent must be non-zero"};
#if defined(_WIN32)
  if (descriptor.backend == SurfaceBackend::Metal)
#elif defined(__linux__)
  if (descriptor.backend == SurfaceBackend::Dx12 || descriptor.backend == SurfaceBackend::Metal)
#elif defined(__APPLE__)
  if (descriptor.backend == SurfaceBackend::Dx12 || descriptor.backend == SurfaceBackend::Vulkan)
#else
  if (true)
#endif
    return {{}, SurfaceStatus::Unsupported, "requested presentation backend is unsupported"};
  auto state = std::make_unique<RenderSurface::State>();
  state->uiResourceDomain = NextUiResourceDomain();
  if (state->uiResourceDomain == 0)
    return {{}, SurfaceStatus::Unsupported, "native UI resource identity capacity exhausted"};
  state->frame = {descriptor.width, descriptor.height, 1.0F};
  state->windows = Window::CreateWindowSystem();
  if (!state->windows)
    return {{}, SurfaceStatus::Unsupported, "native window system is unavailable"};
  const auto created = state->windows->Create(
      {descriptor.title, descriptor.width, descriptor.height, descriptor.resizable,
       descriptor.initiallyVisible, descriptor.fitToWorkArea});
  if (!created)
    return {{},
            created.error == Window::WindowError::Unsupported ? SurfaceStatus::Unsupported
                                                              : SurfaceStatus::SurfaceLost,
            "native window creation failed"};
  state->window = created.handle;
  if (descriptor.borderless) {
#if defined(__APPLE__)
    const auto modeError = Window::WindowError::Unsupported;
#else
    const auto modeError = state->windows->SetFullscreen(created.handle, true);
#endif
    if (modeError != Window::WindowError::None) {
      (void)state->windows->Destroy(created.handle);
      return {{}, SurfaceStatus::Unsupported, "borderless window request failed"};
    }
    state->borderless = true;
  }
  Window::WindowMetrics metrics;
  const auto metricsStatus = state->windows->Metrics(created.handle, metrics);
  if (metricsStatus == Window::WindowError::InvalidHandle) {
    (void)state->windows->Destroy(created.handle);
    return {{}, SurfaceStatus::SurfaceLost, "native window destroyed before presentation"};
  }
  if (metricsStatus == Window::WindowError::None) {
    state->frame = {metrics.width, metrics.height, metrics.dpiScale};
    state->borderless = metrics.borderless;
  }
  state->descriptor = {created.handle,
                       state->frame.width,
                       state->frame.height,
                       2,
                       descriptor.presentMode,
                       descriptor.colorSpace,
                       descriptor.backend,
                       descriptor.enableGpuTiming,
                       descriptor.srgbUiOutput,
                       descriptor.gpuMemory,
                       descriptor.enableFrameCapture};
  if (descriptor.streamSceneTextures)
    state->stream.emplace();
  state->creation.policy = descriptor.budgetRecovery;
  state->creation.resizable = descriptor.resizable;
  SurfaceStatus status;
  try {
    status = state->OpenBackend();
  } catch (...) {
    (void)state->windows->Destroy(created.handle);
    throw;
  }
  if (status != SurfaceStatus::Ready) {
    (void)state->windows->Destroy(created.handle);
    return {{},
            status,
            status == SurfaceStatus::BudgetExceeded ? "surface GPU budget exhausted during creation"
            : status == SurfaceStatus::Unsupported  ? "requested swapchain creation is unavailable"
                                                    : "window unavailable during surface recovery"};
  }
  return {std::unique_ptr<RenderSurface>(new RenderSurface(std::move(state))),
          SurfaceStatus::Ready,
          {}};
}

std::string_view ToString(SurfaceBackend backend) noexcept {
  switch (backend) {
  case SurfaceBackend::Automatic:
    return "auto";
  case SurfaceBackend::Dx12:
    return "dx12";
  case SurfaceBackend::Vulkan:
    return "vulkan";
  case SurfaceBackend::Metal:
    return "metal";
  }
  return "unknown";
}

std::string_view ToString(SurfaceStatus status) noexcept {
  switch (status) {
  case SurfaceStatus::Ready:
    return "ready";
  case SurfaceStatus::ZeroExtent:
    return "zero_extent";
  case SurfaceStatus::OutOfDate:
    return "out_of_date";
  case SurfaceStatus::SurfaceLost:
    return "surface_lost";
  case SurfaceStatus::DeviceLost:
    return "device_lost";
  case SurfaceStatus::Unsupported:
    return "unsupported";
  case SurfaceStatus::InvalidDescriptor:
    return "invalid_descriptor";
  case SurfaceStatus::WrongThread:
    return "wrong_thread";
  case SurfaceStatus::Occluded:
    return "occluded";
  case SurfaceStatus::BudgetExceeded:
    return "budget_exceeded";
  }
  return "unknown";
}

SurfaceAction RecoveryAction(SurfaceStatus status) noexcept {
  switch (status) {
  case SurfaceStatus::Ready:
    return SurfaceAction::Render;
  case SurfaceStatus::ZeroExtent:
  case SurfaceStatus::Occluded:
  case SurfaceStatus::BudgetExceeded:
    return SurfaceAction::Suspend;
  case SurfaceStatus::OutOfDate:
  case SurfaceStatus::SurfaceLost:
    return SurfaceAction::RecreateSurface;
  case SurfaceStatus::DeviceLost:
    return SurfaceAction::RecreateDevice;
  case SurfaceStatus::Unsupported:
  case SurfaceStatus::InvalidDescriptor:
  case SurfaceStatus::WrongThread:
    return SurfaceAction::Abort;
  }
  return SurfaceAction::Abort;
}

std::string_view ToString(SurfaceAction action) noexcept {
  switch (action) {
  case SurfaceAction::Render:
    return "render";
  case SurfaceAction::Suspend:
    return "suspend";
  case SurfaceAction::RecreateSurface:
    return "recreate_surface";
  case SurfaceAction::RecreateDevice:
    return "recreate_device";
  case SurfaceAction::Abort:
    return "abort";
  }
  return "abort";
}

} // namespace Nexora::Presentation
