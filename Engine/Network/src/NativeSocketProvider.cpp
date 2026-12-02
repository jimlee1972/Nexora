#include "NetworkInternal.h"

#include <array>
#include <cstring>
#include <limits>
#include <utility>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

namespace nexora::network {
namespace {
#ifdef _WIN32
using Descriptor = SOCKET;
using AddressLength = int;
constexpr Descriptor kInvalid = INVALID_SOCKET;
void CloseDescriptor(Descriptor socket) { closesocket(socket); }
#else
using Descriptor = int;
using AddressLength = socklen_t;
constexpr Descriptor kInvalid = -1;
void CloseDescriptor(Descriptor socket) { close(socket); }
#endif
constexpr std::size_t kMaximumPayload = 65507;

struct Platform final {
  bool ready{true};
  Platform() {
#ifdef _WIN32
    WSADATA data{};
    ready = WSAStartup(MAKEWORD(2, 2), &data) == 0;
#endif
  }
  ~Platform() {
#ifdef _WIN32
    if (ready)
      WSACleanup();
#endif
  }
};
struct Address final {
  sockaddr_storage storage{};
  AddressLength length{};
};
std::optional<Address> Parse(const SocketEndpoint &endpoint) {
  if (endpoint.host.empty() || endpoint.host.find('\0') != std::string::npos)
    return {};
  Address address;
  sockaddr_in v4{};
  if (inet_pton(AF_INET, endpoint.host.c_str(), &v4.sin_addr) == 1) {
    v4.sin_family = AF_INET;
    v4.sin_port = htons(endpoint.port);
#if defined(__APPLE__) || defined(__FreeBSD__) || defined(__NetBSD__) || defined(__OpenBSD__)
    v4.sin_len = sizeof(v4);
#endif
    std::memcpy(&address.storage, &v4, sizeof(v4));
    address.length = sizeof(sockaddr_in);
    return address;
  }
  sockaddr_in6 v6{};
  if (inet_pton(AF_INET6, endpoint.host.c_str(), &v6.sin6_addr) == 1) {
    v6.sin6_family = AF_INET6;
    v6.sin6_port = htons(endpoint.port);
#if defined(__APPLE__) || defined(__FreeBSD__) || defined(__NetBSD__) || defined(__OpenBSD__)
    v6.sin6_len = sizeof(v6);
#endif
    std::memcpy(&address.storage, &v6, sizeof(v6));
    address.length = sizeof(sockaddr_in6);
    return address;
  }
  return {};
}
std::optional<SocketEndpoint> Endpoint(const sockaddr_storage &address) {
  std::array<char, INET6_ADDRSTRLEN> host{};
  const void *bytes{};
  std::uint16_t port{};
  sockaddr_in v4{};
  sockaddr_in6 v6{};
  if (address.ss_family == AF_INET) {
    std::memcpy(&v4, &address, sizeof(v4));
    bytes = &v4.sin_addr;
    port = ntohs(v4.sin_port);
  } else if (address.ss_family == AF_INET6) {
    std::memcpy(&v6, &address, sizeof(v6));
    bytes = &v6.sin6_addr;
    port = ntohs(v6.sin6_port);
  } else {
    return {};
  }
  if (!inet_ntop(address.ss_family, bytes, host.data(), host.size()))
    return {};
  return SocketEndpoint{host.data(), port};
}

class NativeSocket final : public IDatagramSocket {
public:
  explicit NativeSocket(std::shared_ptr<Platform> platform) : platform_(std::move(platform)) {}
  ~NativeSocket() override { Close(); }
  bool Bind(const SocketEndpoint &local) override {
    if (IsOpen())
      return false;
    const auto address = Parse(local);
    if (!address)
      return false;
#ifdef _WIN32
    descriptor_ = WSASocketW(address->storage.ss_family, SOCK_DGRAM, IPPROTO_UDP, nullptr, 0,
                             WSA_FLAG_NO_HANDLE_INHERIT);
    u_long nonblocking = 1;
    if (descriptor_ == kInvalid || ioctlsocket(descriptor_, FIONBIO, &nonblocking) != 0) {
      Close();
      return false;
    }
#else
    int type = SOCK_DGRAM;
#ifdef SOCK_CLOEXEC
    type |= SOCK_CLOEXEC;
#endif
#ifdef SOCK_NONBLOCK
    type |= SOCK_NONBLOCK;
#endif
    descriptor_ = socket(address->storage.ss_family, type, IPPROTO_UDP);
    if (descriptor_ == kInvalid)
      return false;
    const auto flags = fcntl(descriptor_, F_GETFL, 0);
    const auto fd_flags = fcntl(descriptor_, F_GETFD, 0);
    if (flags < 0 || fd_flags < 0 || fcntl(descriptor_, F_SETFL, flags | O_NONBLOCK) < 0 ||
        fcntl(descriptor_, F_SETFD, fd_flags | FD_CLOEXEC) < 0) {
      Close();
      return false;
    }
#endif
#ifdef _WIN32
    const int exclusive = 1;
    if (setsockopt(descriptor_, SOL_SOCKET, SO_EXCLUSIVEADDRUSE,
                   reinterpret_cast<const char *>(&exclusive), sizeof(exclusive)) != 0) {
      Close();
      return false;
    }
#endif
    if (address->storage.ss_family == AF_INET6) {
      const int only_v6 = 1;
      if (setsockopt(descriptor_, IPPROTO_IPV6, IPV6_V6ONLY,
                     reinterpret_cast<const char *>(&only_v6), sizeof(only_v6)) != 0) {
        Close();
        return false;
      }
    }
    if (bind(descriptor_, reinterpret_cast<const sockaddr *>(&address->storage), address->length) !=
        0) {
      Close();
      return false;
    }
    sockaddr_storage actual{};
    AddressLength length = sizeof(actual);
    if (getsockname(descriptor_, reinterpret_cast<sockaddr *>(&actual), &length) != 0) {
      Close();
      return false;
    }
    local_ = Endpoint(actual);
    if (!local_) {
      Close();
      return false;
    }
    return true;
  }
  bool SendTo(const SocketEndpoint &peer, std::span<const std::byte> bytes) override {
    if (!IsOpen() || peer.port == 0 || bytes.size() > kMaximumPayload)
      return false;
    const auto address = Parse(peer);
    if (!address || !local_ ||
        address->storage.ss_family !=
            (local_->host.find(':') == std::string::npos ? AF_INET : AF_INET6))
      return false;
    const auto count =
        sendto(descriptor_, bytes.empty() ? "" : reinterpret_cast<const char *>(bytes.data()),
               static_cast<int>(bytes.size()), 0,
               reinterpret_cast<const sockaddr *>(&address->storage), address->length);
    return count >= 0 && static_cast<std::size_t>(count) == bytes.size();
  }
  bool Poll(SocketDatagram &datagram) override {
    if (!IsOpen())
      return false;
    std::array<char, kMaximumPayload + 1> buffer{};
    sockaddr_storage peer{};
    AddressLength length = sizeof(peer);
    const auto count = recvfrom(descriptor_, buffer.data(), static_cast<int>(buffer.size()), 0,
                                reinterpret_cast<sockaddr *>(&peer), &length);
    if (count < 0 || static_cast<std::size_t>(count) > kMaximumPayload)
      return false;
    auto endpoint = Endpoint(peer);
    if (!endpoint)
      return false;
    SocketDatagram result{std::move(*endpoint), {}};
    const auto *begin = reinterpret_cast<const std::byte *>(buffer.data());
    result.bytes.assign(begin, begin + count);
    datagram = std::move(result);
    return true;
  }
  void Close() override {
    if (descriptor_ != kInvalid) {
      CloseDescriptor(descriptor_);
      descriptor_ = kInvalid;
    }
    local_.reset();
  }
  bool IsOpen() const noexcept override { return descriptor_ != kInvalid; }
  std::optional<SocketEndpoint> LocalEndpoint() const override { return local_; }

private:
  std::shared_ptr<Platform> platform_;
  Descriptor descriptor_{kInvalid};
  std::optional<SocketEndpoint> local_;
};
class NativeProvider final : public ISocketProvider {
public:
  explicit NativeProvider(std::shared_ptr<Platform> platform) : platform_(std::move(platform)) {}
  std::unique_ptr<IDatagramSocket> CreateDatagramSocket() override {
    return std::make_unique<NativeSocket>(platform_);
  }

private:
  std::shared_ptr<Platform> platform_;
};
} // namespace
std::optional<SocketEndpoint> detail::NormalizeEndpoint(const SocketEndpoint &endpoint) {
  const auto address = Parse(endpoint);
  return address ? Endpoint(address->storage) : std::nullopt;
}
std::unique_ptr<ISocketProvider> CreateNativeSocketProvider() {
  auto platform = std::make_shared<Platform>();
  if (!platform->ready)
    return {};
  return std::make_unique<NativeProvider>(std::move(platform));
}
} // namespace nexora::network
