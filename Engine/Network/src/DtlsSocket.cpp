#include "NetworkInternal.h"
#include "Nexora/Network/DatagramTransport.h"

#include <algorithm>
#include <cstring>
#include <deque>
#include <utility>

#ifdef NEXORA_NETWORK_OPENSSL_DTLS
#include <openssl/crypto.h>
#include <openssl/err.h>
#include <openssl/ssl.h>
#endif

namespace nexora::network {
#ifdef NEXORA_NETWORK_OPENSSL_DTLS
namespace {
constexpr std::size_t kMtu = 1200, kApplicationLimit = 1024, kQueueLimit = 64;
struct DatagramIo final {
  std::deque<std::vector<std::byte>> incoming, outgoing;
  bool failed{};
};
int BioRead(BIO *bio, char *data, int size) {
  BIO_clear_retry_flags(bio);
  auto &io = *static_cast<DatagramIo *>(BIO_get_data(bio));
  if (io.incoming.empty()) {
    BIO_set_retry_read(bio);
    return -1;
  }
  if (!data || size <= 0)
    return 0;
  const auto count = (std::min)(static_cast<std::size_t>(size), io.incoming.front().size());
  std::memcpy(data, io.incoming.front().data(), count);
  io.incoming.pop_front(); // Datagram reads consume exactly one record, including on truncation.
  return static_cast<int>(count);
}
int BioWrite(BIO *bio, const char *data, int size) {
  BIO_clear_retry_flags(bio);
  auto &io = *static_cast<DatagramIo *>(BIO_get_data(bio));
  if (!data || size <= 0 || static_cast<std::size_t>(size) > kMtu) {
    io.failed = true;
    return -1;
  }
  if (io.outgoing.size() >= kQueueLimit) {
    BIO_set_retry_write(bio);
    return -1;
  }
  try {
    const auto *begin = reinterpret_cast<const std::byte *>(data);
    io.outgoing.emplace_back(begin, begin + size);
  } catch (...) {
    io.failed = true;
    return -1;
  }
  return size;
}
long BioControl(BIO *bio, int command, long value, void *) {
  auto &io = *static_cast<DatagramIo *>(BIO_get_data(bio));
  switch (command) {
  case BIO_CTRL_FLUSH:
    return 1;
  case BIO_CTRL_PENDING:
    return io.incoming.empty() ? 0 : static_cast<long>(io.incoming.front().size());
  case BIO_CTRL_WPENDING:
    return io.outgoing.empty() ? 0 : static_cast<long>(io.outgoing.front().size());
  case BIO_CTRL_GET_CLOSE:
    return BIO_get_shutdown(bio);
  case BIO_CTRL_SET_CLOSE:
    BIO_set_shutdown(bio, static_cast<int>(value));
    return 1;
  case BIO_CTRL_DGRAM_QUERY_MTU:
  case BIO_CTRL_DGRAM_GET_MTU:
  case BIO_CTRL_DGRAM_SET_MTU:
  case BIO_CTRL_DGRAM_GET_FALLBACK_MTU:
    return static_cast<long>(kMtu);
  case BIO_CTRL_DGRAM_GET_MTU_OVERHEAD:
    return 48;
  case BIO_CTRL_DGRAM_SET_NEXT_TIMEOUT:
  case BIO_CTRL_DGRAM_SET_CONNECTED:
  case BIO_CTRL_DGRAM_SET_PEER:
    return 1;
  default:
    return 0;
  }
}
const BIO_METHOD *Method() {
  static const std::unique_ptr<BIO_METHOD, decltype(&BIO_meth_free)> method(
      [] {
        auto *result = BIO_meth_new(BIO_TYPE_DGRAM, "Nexora bounded datagram BIO");
        if (!result)
          return static_cast<BIO_METHOD *>(nullptr);
        if (BIO_meth_set_read(result, BioRead) != 1 || BIO_meth_set_write(result, BioWrite) != 1 ||
            BIO_meth_set_ctrl(result, BioControl) != 1 ||
            BIO_meth_set_create(result,
                                [](BIO *bio) {
                                  BIO_set_init(bio, 1);
                                  return 1;
                                }) != 1 ||
            BIO_meth_set_destroy(result, [](BIO *) { return 1; }) != 1) {
          BIO_meth_free(result);
          return static_cast<BIO_METHOD *>(nullptr);
        }
        return result;
      }(),
      BIO_meth_free);
  return method.get();
}
class DtlsSocket final : public IDatagramSocket {
public:
  DtlsSocket(std::unique_ptr<IDatagramSocket> socket, SocketEndpoint peer,
             const DtlsPskOptions &options)
      : socket_(std::move(socket)), peer_(std::move(peer)), options_(options) {}
  ~DtlsSocket() override {
    Close();
    SSL_free(ssl_);
    SSL_CTX_free(context_);
    OPENSSL_cleanse(options_.key.data(), options_.key.size());
  }
  bool Initialize() {
    context_ = SSL_CTX_new(DTLS_method());
    if (!context_ || !Method() || SSL_CTX_set_min_proto_version(context_, DTLS1_2_VERSION) != 1 ||
        SSL_CTX_set_max_proto_version(context_, DTLS1_2_VERSION) != 1 ||
        SSL_CTX_set_cipher_list(context_, "PSK-AES128-GCM-SHA256") != 1)
      return false;
    SSL_CTX_set_options(context_, SSL_OP_NO_QUERY_MTU | SSL_OP_NO_RENEGOTIATION | SSL_OP_NO_TICKET |
                                      SSL_OP_NO_COMPRESSION);
    SSL_CTX_set_session_cache_mode(context_, SSL_SESS_CACHE_OFF);
    SSL_CTX_set_read_ahead(context_, 1);
    SSL_CTX_set_psk_client_callback(context_, ClientKey);
    SSL_CTX_set_psk_server_callback(context_, ServerKey);
    ssl_ = SSL_new(context_);
    if (!ssl_)
      return false;
    BIO *bio = BIO_new(Method());
    if (!bio)
      return false;
    BIO_set_data(bio, &io_);
    SSL_set_bio(ssl_, bio, bio);
    SSL_set_app_data(ssl_, this);
    SSL_set_mode(ssl_, SSL_MODE_ACCEPT_MOVING_WRITE_BUFFER);
    if (SSL_set_mtu(ssl_, static_cast<long>(kMtu)) <= 0)
      return false;
    if (options_.server)
      SSL_set_accept_state(ssl_);
    else
      SSL_set_connect_state(ssl_);
    return true;
  }
  bool Bind(const SocketEndpoint &) override { return false; }
  bool SendTo(const SocketEndpoint &peer, std::span<const std::byte> bytes) override {
    const auto normalized = detail::NormalizeEndpoint(peer);
    if (!IsReady() || !normalized || *normalized != peer_ || bytes.empty() ||
        bytes.size() > kApplicationLimit)
      return false;
    if (pending_writes_.size() >= kQueueLimit)
      return false;
    pending_writes_.emplace_back(bytes.begin(), bytes.end());
    return true;
  }
  bool Poll(SocketDatagram &datagram) override {
    if (!IsReady())
      return false;
    // Consume one complete plaintext record before enforcing the application bound. A rejected
    // oversized record must not leave a tail that a subsequent Poll could treat as a new packet.
    std::array<std::byte, 16384> bytes{};
    std::size_t count{};
    ERR_clear_error();
    const int result = SSL_read_ex(ssl_, bytes.data(), bytes.size(), &count);
    if (result != 1) {
      HandleError(result);
      return false;
    }
    if (count == 0 || count > kApplicationLimit)
      return false;
    SocketDatagram output{peer_,
                          {bytes.begin(), bytes.begin() + static_cast<std::ptrdiff_t>(count)}};
    datagram = std::move(output);
    return true;
  }
  void Advance(std::uint64_t now) override {
    if (!IsOpen())
      return;
    if (!started_) {
      started_ = true;
      start_ = now;
    }
    now_ = (std::max)(now_, now);
    if (!ready_ && now_ - start_ >= options_.handshake_timeout_milliseconds) {
      Close();
      return;
    }
    socket_->Advance(now_);
    Flush();
    SocketDatagram datagram;
    for (std::size_t i = 0; i < kQueueLimit && io_.incoming.size() < kQueueLimit; ++i) {
      if (!socket_->Poll(datagram))
        break;
      if (datagram.peer == peer_ && !datagram.bytes.empty() && datagram.bytes.size() <= kMtu)
        io_.incoming.push_back(std::move(datagram.bytes));
    }
    if (!ready_) {
      ERR_clear_error();
      if (DTLSv1_handle_timeout(ssl_) < 0) {
        Close();
        return;
      }
      const int result = SSL_do_handshake(ssl_);
      if (result == 1)
        ready_ = true;
      else
        HandleError(result);
    }
    if (ready_ && IsOpen()) {
      for (std::size_t i = 0; i < kQueueLimit && !pending_writes_.empty(); ++i) {
        auto &bytes = pending_writes_.front();
        ERR_clear_error();
        std::size_t written{};
        const int result = SSL_write_ex(ssl_, bytes.data(), bytes.size(), &written);
        if (result != 1) {
          HandleError(result);
          break;
        }
        if (written != bytes.size()) {
          Close();
          break;
        }
        pending_writes_.pop_front();
      }
    }
    Flush();
    if (io_.failed || !socket_->IsOpen())
      Close();
  }
  void Close() override {
    if (open_ && ssl_ && ready_) {
      ERR_clear_error();
      (void)SSL_shutdown(ssl_);
      Flush();
    }
    open_ = false;
    ready_ = false;
    socket_->Close();
    io_.incoming.clear();
    io_.outgoing.clear();
    pending_writes_.clear();
  }
  bool IsOpen() const noexcept override { return open_ && socket_->IsOpen(); }
  bool IsReady() const noexcept override { return IsOpen() && ready_; }
  std::optional<SocketEndpoint> LocalEndpoint() const override { return socket_->LocalEndpoint(); }

private:
  static unsigned int ClientKey(SSL *ssl, const char *, char *identity, unsigned int max_identity,
                                unsigned char *key, unsigned int max_key) {
    const auto &options = static_cast<DtlsSocket *>(SSL_get_app_data(ssl))->options_;
    if (options.identity.size() + 1 > max_identity || options.key.size() > max_key)
      return 0;
    std::memcpy(identity, options.identity.c_str(), options.identity.size() + 1);
    std::memcpy(key, options.key.data(), options.key.size());
    return static_cast<unsigned int>(options.key.size());
  }
  static unsigned int ServerKey(SSL *ssl, const char *identity, unsigned char *key,
                                unsigned int max_key) {
    const auto &options = static_cast<DtlsSocket *>(SSL_get_app_data(ssl))->options_;
    if (!identity || options.identity != identity || options.key.size() > max_key)
      return 0;
    std::memcpy(key, options.key.data(), options.key.size());
    return static_cast<unsigned int>(options.key.size());
  }
  void HandleError(int result) {
    const int error = SSL_get_error(ssl_, result);
    if (error != SSL_ERROR_WANT_READ && error != SSL_ERROR_WANT_WRITE)
      Close();
  }
  void Flush() {
    while (socket_->IsOpen() && !io_.outgoing.empty()) {
      if (!socket_->SendTo(peer_, io_.outgoing.front()))
        break;
      io_.outgoing.pop_front();
    }
  }
  std::unique_ptr<IDatagramSocket> socket_;
  SocketEndpoint peer_;
  DtlsPskOptions options_;
  DatagramIo io_;
  std::deque<std::vector<std::byte>> pending_writes_;
  SSL_CTX *context_{};
  SSL *ssl_{};
  std::uint64_t start_{}, now_{};
  bool open_{true}, ready_{}, started_{};
};
} // namespace
#endif
bool DtlsBackendAvailable() noexcept {
#ifdef NEXORA_NETWORK_OPENSSL_DTLS
  return true;
#else
  return false;
#endif
}
std::unique_ptr<IDatagramSocket> CreateDtlsDatagramSocket(std::unique_ptr<IDatagramSocket> socket,
                                                          SocketEndpoint peer,
                                                          const DtlsPskOptions &options) {
#ifdef NEXORA_NETWORK_OPENSSL_DTLS
  const auto normalized = detail::NormalizeEndpoint(peer);
  if (!socket || !socket->IsOpen() || !socket->IsReady() || !normalized || normalized->port == 0 ||
      normalized->host == "0.0.0.0" || normalized->host == "::" || options.identity.empty() ||
      options.identity.size() > 127 || options.identity.find('\0') != std::string::npos ||
      options.handshake_timeout_milliseconds == 0 ||
      options.handshake_timeout_milliseconds > 60000 ||
      std::ranges::all_of(options.key, [](std::byte value) { return value == std::byte{0}; }))
    return {};
  auto result = std::make_unique<DtlsSocket>(std::move(socket), *normalized, options);
  if (!result->Initialize())
    return {};
  return result;
#else
  (void)socket;
  (void)peer;
  (void)options;
  return {};
#endif
}
} // namespace nexora::network
