#pragma once

#include "Nexora/Presentation/Surface.h"

#include <memory>
#include <span>
#include <string>
#include <string_view>

namespace Nexora::Presentation {

enum class SurfaceAction : std::uint8_t { Render, Suspend, RecreateSurface, RecreateDevice, Abort };

enum class SurfaceBudgetRecovery : std::uint8_t { Disabled, Retry, Resize };

struct RenderSurfaceDescriptor final {
  std::string_view title = "Nexora";
  std::uint32_t width = 1280;
  std::uint32_t height = 720;
  bool resizable = true;
  SurfaceBackend backend = SurfaceBackend::Automatic;
  PresentMode presentMode = PresentMode::VSync;
  ColorSpace colorSpace = ColorSpace::Srgb;
  bool enableGpuTiming = false;
  bool borderless = false;
  bool fitToWorkArea = false;
  bool srgbUiOutput = false;
  bool initiallyVisible = true;
  SurfaceMemoryOptions gpuMemory{};
  // Single packet per frame. Supply all immutable RGBA sources on every DrawScene.
  bool streamSceneTextures{};
  // Opt in to bounded retries on startup and replacement. Resize may shrink a resizable window.
  SurfaceBudgetRecovery budgetRecovery{SurfaceBudgetRecovery::Disabled};
  bool enableFrameCapture{};
};

struct SurfaceInputSnapshot final {
  std::uint64_t sequence = 0;
  std::int32_t pointerX = 0;
  std::int32_t pointerY = 0;
  std::int32_t lastKey = 0;
  bool lastKeyDown = false;
  bool focused = false;
};

struct SurfaceFrameInfo final {
  std::uint32_t width = 0;
  std::uint32_t height = 0;
  float dpiScale = 1.0F;
};

// Application-facing owner for a native window and presentation surface. Showcase and editor views
// can share this boundary without placing either application policy in Runtime.
class NEXORA_PRESENTATION_API RenderSurface final {
public:
  struct State;

  ~RenderSurface();
  RenderSurface(RenderSurface &&) noexcept;
  RenderSurface &operator=(RenderSurface &&) noexcept;
  RenderSurface(const RenderSurface &) = delete;
  RenderSurface &operator=(const RenderSurface &) = delete;

  // Pump window events and resize notifications between acquisitions, including while paused.
  [[nodiscard]] SurfaceStatus PumpEvents();
  [[nodiscard]] SurfaceStatus BeginFrame();
  [[nodiscard]] SurfaceStatus StartMetalTrace(std::string_view absolutePath);
  // Owner thread after DeviceLost. Discard all previous native IDs, including UI caches.
  [[nodiscard]] SurfaceStatus RecreateDevice(bool acquire);
  // Direct Player draws only. Complete the acquired image and retry with the same input batch.
  [[nodiscard]] SurfaceStatus RestartBudgetFrame();
  // Retire immutable world textures after presentation and before the next acquire.
  [[nodiscard]] SurfaceStatus RestartBudgetFrame(std::span<const std::uint64_t> retire);
  [[nodiscard]] SurfaceStatus CompositeRgba8(std::span<const std::byte> pixels, std::uint32_t width,
                                             std::uint32_t height);
  [[nodiscard]] SurfaceStatus RenderUi(const UiDrawData &draw_data);
  // Scene Sprite triangles already projected by the 2D camera, followed by optional HUD/UI.
  // Shares the native unlit triangle pipeline, with one upload/render pass per acquired frame.
  [[nodiscard]] SurfaceStatus ReleaseSpriteTextures(std::span<const std::uint64_t> ids);
  [[nodiscard]] SurfaceStatus RetireSpriteTextures(std::span<const std::uint64_t> ids);
  [[nodiscard]] SurfaceStatus ReleaseSceneTextures(std::span<const std::uint64_t> ids);
  [[nodiscard]] SurfaceStatus DrawSprites(const UiDrawData &sprites, const UiDrawData &overlay = {},
                                          bool instanceQuads = false,
                                          std::uint32_t background = 0xFF29140A);
  [[nodiscard]] bool SupportsTwoDLinear() const noexcept;
  [[nodiscard]] bool SupportsTwoDShadows() const noexcept;
  [[nodiscard]] bool SupportsTwoDBloom() const noexcept;
  [[nodiscard]] SurfaceStatus DrawSpritesLinear(const UiDrawData &sprites,
                                                const UiDrawData &overlay = {},
                                                bool instanceQuads = false,
                                                std::uint32_t background = 0xFF000000,
                                                const std::array<std::uint32_t, 4> &viewport = {},
                                                const TwoDLighting *lighting = nullptr);
  [[nodiscard]] SurfaceStatus DrawScene(const SceneDrawData &draw_data);
  [[nodiscard]] std::optional<SceneTextureReference> SceneTexture() const noexcept;
  [[nodiscard]] bool PrepareSceneSkinning();
  [[nodiscard]] bool SupportsSceneGeometryResidency() const noexcept;
  [[nodiscard]] bool SupportsBoundedSceneViews() const noexcept;
  [[nodiscard]] SurfaceStatus CompositeScene();
  [[nodiscard]] SurfaceStatus EndFrame();
  [[nodiscard]] std::vector<std::byte> PresentRgba8();
  [[nodiscard]] bool CloseRequested() const noexcept;
  // Cancels a user close request while the native window still exists. A destroyed window cannot
  // be revived; callers should stop rendering when this returns false.
  [[nodiscard]] bool CancelCloseRequest() noexcept;
  [[nodiscard]] const SurfaceInputSnapshot &Input() const noexcept;
  [[nodiscard]] const SurfaceFrameInfo &FrameInfo() const noexcept;
  [[nodiscard]] std::span<const Window::WindowEvent> Events() const noexcept;
  [[nodiscard]] Window::WindowError Resize(std::uint32_t width, std::uint32_t height);
  [[nodiscard]] Window::WindowError ConfigureWindow(std::uint32_t width, std::uint32_t height,
                                                    bool borderless, bool resizable);
  [[nodiscard]] bool Borderless() const noexcept;
  [[nodiscard]] Window::WindowError Show(bool visible);
  [[nodiscard]] Window::WindowError SetImeCandidatePosition(std::int32_t x, std::int32_t y);
  [[nodiscard]] SurfaceMemoryProfile ProfileGpuMemory(std::uint64_t since = 0) const;
  [[nodiscard]] SurfaceDiagnostics Diagnostics() const noexcept;
  // Borrowed until the next surface operation. Still readable after drain.
  [[nodiscard]] std::span<const SurfaceGpuTiming> CompletedGpuSlots() const noexcept;
  // Process-local identity of this owner's native UI texture cache. Stable across resize/move;
  // distinct for every new owner, even when its address is reused. Zero after teardown/move-out.
  // This token neither borrows the owner nor identifies a native image and must not be serialized.
  [[nodiscard]] std::uint64_t UiResourceDomain() const noexcept;
  [[nodiscard]] SurfaceStatus DrainAndDestroy();

  // Internal construction hook used by CreateRenderSurface; consumers should use the factory.
  explicit RenderSurface(std::unique_ptr<State> state) noexcept;

private:
  std::unique_ptr<State> state_;
};

struct RenderSurfaceResult final {
  std::unique_ptr<RenderSurface> surface;
  SurfaceStatus status = SurfaceStatus::Unsupported;
  // Always populated on failure so backend selection/fallback is never silent.
  std::string reason;

  [[nodiscard]] explicit operator bool() const noexcept { return surface != nullptr; }
};

[[nodiscard]] NEXORA_PRESENTATION_API RenderSurfaceResult
CreateRenderSurface(const RenderSurfaceDescriptor &descriptor);
[[nodiscard]] NEXORA_PRESENTATION_API std::string_view ToString(SurfaceBackend backend) noexcept;
[[nodiscard]] NEXORA_PRESENTATION_API std::string_view ToString(SurfaceStatus status) noexcept;
// Maps backend status to application recovery scope. Device loss is deliberately distinct from
// surface recreation so applications never retry a dead device as if it were a resize.
[[nodiscard]] NEXORA_PRESENTATION_API SurfaceAction RecoveryAction(SurfaceStatus status) noexcept;
[[nodiscard]] NEXORA_PRESENTATION_API std::string_view ToString(SurfaceAction action) noexcept;

} // namespace Nexora::Presentation
