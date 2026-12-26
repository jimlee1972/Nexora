#pragma once
#include <cerrno>
#include <filesystem>
#include <stdexcept>
#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#endif

namespace nexora::player {
// Keep the same inode for all sessions. Kernel ownership ends on close or process death.
class SaveLease final {
public:
  explicit SaveLease(const std::filesystem::path &root) {
    std::filesystem::create_directories(root);
    const auto file = root / ".nexora-writer.lock";
#if defined(_WIN32)
    handle_ = CreateFileW(file.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_ALWAYS,
                          FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
    if (handle_ == INVALID_HANDLE_VALUE)
      throw std::runtime_error(GetLastError() == ERROR_SHARING_VIOLATION
                                   ? "Save directory already in use. Close the other game instance."
                                   : "Cannot open save directory lock");
#else
    fd_ = ::open(file.c_str(), O_CREAT | O_RDWR | O_CLOEXEC | O_NOFOLLOW, 0600);
    if (fd_ < 0)
      throw std::runtime_error("Cannot open save directory lock");
    if (::flock(fd_, LOCK_EX | LOCK_NB) != 0) {
      const bool busy = errno == EWOULDBLOCK;
      ::close(fd_);
      throw std::runtime_error(busy
                                   ? "Save directory already in use. Close the other game instance."
                                   : "Cannot lock save directory");
    }
#endif
  }
  SaveLease(const SaveLease &) = delete;
  SaveLease &operator=(const SaveLease &) = delete;
  ~SaveLease() {
#if defined(_WIN32)
    CloseHandle(handle_);
#else
    ::close(fd_);
#endif
  }

private:
#if defined(_WIN32)
  HANDLE handle_{INVALID_HANDLE_VALUE};
#else
  int fd_{-1};
#endif
};
} // namespace nexora::player
