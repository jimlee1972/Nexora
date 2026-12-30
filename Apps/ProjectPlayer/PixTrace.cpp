// Use the Windows capture helpers only. The SDK locates the installed PIX
// capturer in Program Files. Keep it loaded until process exit for D3D12.
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef USE_PIX
#define USE_PIX
#endif
#include <windows.h>
// pix3.h expects the Win32 ABI declarations above.
#include <WinPixEventRuntime/pix3.h>

#ifndef PIX_EVENTS_ARE_TURNED_ON
#error "PIX GPU capture requires a supported Windows architecture"
#endif

namespace nexora::player {
bool LoadPixCapturer() {
  // Never take ownership of an existing capture or timing session.
  if (GetModuleHandleW(L"WinPixGpuCapturer.dll") || GetModuleHandleW(L"WinPixTimingCapturer.dll"))
    return false;
  return PIXLoadLatestWinPixGpuCapturerLibrary() != nullptr;
}
bool BeginPixTrace(const wchar_t *path) {
  PIXCaptureParameters parameters{};
  parameters.GpuCaptureParameters.FileName = path;
  return PIXBeginCapture(PIX_CAPTURE_GPU, &parameters) == S_OK;
}
bool EndPixTrace() { return PIXEndCapture(FALSE) == S_OK; }
} // namespace nexora::player
