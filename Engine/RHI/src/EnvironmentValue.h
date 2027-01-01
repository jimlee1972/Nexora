#pragma once
#include <cstdlib>
#include <memory>
#include <string>

namespace nexora::rhi::detail {
inline std::string EnvironmentValue(const char *name) {
#if defined(_MSC_VER)
  char *buffer = nullptr;
  if (_dupenv_s(&buffer, nullptr, name) != 0)
    return {};
  const std::unique_ptr<char, decltype(&std::free)> value(buffer, &std::free);
  return value ? value.get() : "";
#else
  const auto *value = std::getenv(name);
  return value ? value : "";
#endif
}
} // namespace nexora::rhi::detail
