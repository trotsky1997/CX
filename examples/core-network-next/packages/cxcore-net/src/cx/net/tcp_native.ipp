// SPDX-License-Identifier: Apache-2.0
// Private implementation shared by the native translation unit and module.

#include <algorithm>
#include <array>
#include <climits>
#include <cstdint>
#include <limits>
#include <utility>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <cerrno>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

namespace cx::net {
namespace detail {
#ifdef _WIN32
using NativeSocket = SOCKET;
constexpr NativeSocket invalid_socket = INVALID_SOCKET;
struct WinsockLifetime {
    int error = 0;
    WinsockLifetime() {
        WSADATA data{};
        error = WSAStartup(MAKEWORD(2, 2), &data);
    }
    ~WinsockLifetime() { if (error == 0) WSACleanup(); }
};
inline WinsockLifetime& winsock() { static WinsockLifetime value; return value; }
inline int last_error() { return WSAGetLastError(); }
inline void close_socket(NativeSocket s) { if (s != invalid_socket) closesocket(s); }
#else
using NativeSocket = int;
constexpr NativeSocket invalid_socket = -1;
inline int last_error() { return errno; }
inline void close_socket(NativeSocket s) { if (s != invalid_socket) ::close(s); }
#endif
inline NetError error(const char* operation, int native, const char* code = "network_error") {
    return NetError{code, operation, native};
}
inline bool init_error(int& native) {
#ifdef _WIN32
    native = winsock().error;
    return native != 0;
#else
    native = 0;
    return false;
#endif
}
inline bool to_sockaddr(const Endpoint& ep, sockaddr_storage& storage, socklen_t& length) {
    std::memset(&storage, 0, sizeof(storage));
    auto bytes = ep.address_bytes();
    if (ep.family() == AddressFamily::ipv4) {
        sockaddr_in a{};
        a.sin_family = AF_INET; a.sin_port = htons(ep.port());
        std::memcpy(&a.sin_addr, bytes.data(), 4);
        std::memcpy(&storage, &a, sizeof(a)); length = sizeof(a); return true;
    }
    if (ep.family() == AddressFamily::ipv6) {
        sockaddr_in6 a{};
        a.sin6_family = AF_INET6; a.sin6_port = htons(ep.port()); a.sin6_scope_id = ep.scope_id();
        std::memcpy(&a.sin6_addr, bytes.data(), 16);
        std::memcpy(&storage, &a, sizeof(a)); length = sizeof(a); return true;
    }
    return false;
}
inline Result<Endpoint, NetError> from_sockaddr(const sockaddr_storage& storage) {
    if (storage.ss_family == AF_INET) {
        const auto& a = reinterpret_cast<const sockaddr_in&>(storage);
        std::array<std::byte, 4> b{}; std::memcpy(b.data(), &a.sin_addr, 4);
        return Endpoint::from_ipv4(b, ntohs(a.sin_port));
    }
    if (storage.ss_family == AF_INET6) {
        const auto& a = reinterpret_cast<const sockaddr_in6&>(storage);
        std::array<std::byte, 16> b{}; std::memcpy(b.data(), &a.sin6_addr, 16);
        return Endpoint::from_ipv6(b, ntohs(a.sin6_port), a.sin6_scope_id);
    }
    return std::unexpected(error("endpoint", 0, "unsupported_address_family"));
}
inline NativeSocket make_socket(int family, int type) {
#ifdef _WIN32
    return ::socket(family, type, 0);
#else
    return ::socket(family, type, 0);
#endif
}
} // namespace detail

struct TcpStream::Impl { detail::NativeSocket socket = detail::invalid_socket; };
struct Listener::Impl { detail::NativeSocket socket = detail::invalid_socket; };

TcpStream::TcpStream() noexcept = default;
TcpStream::TcpStream(std::unique_ptr<Impl> p) noexcept : impl_(std::move(p)) {}
TcpStream::~TcpStream() { (void)close(); }
TcpStream::TcpStream(TcpStream&&) noexcept = default;
TcpStream& TcpStream::operator=(TcpStream&& other) noexcept { if (this != &other) { (void)close(); impl_ = std::move(other.impl_); } return *this; }
Listener::Listener() noexcept = default;
Listener::Listener(std::unique_ptr<Impl> p) noexcept : impl_(std::move(p)) {}
Listener::~Listener() { (void)close(); }
Listener::Listener(Listener&&) noexcept = default;
Listener& Listener::operator=(Listener&& other) noexcept { if (this != &other) { (void)close(); impl_ = std::move(other.impl_); } return *this; }

Result<TcpStream, NetError> connect(Endpoint endpoint) {
    int init = 0; if (detail::init_error(init)) return std::unexpected(detail::error("startup", init, "startup_failed"));
    sockaddr_storage addr{}; socklen_t len = 0;
    if (!detail::to_sockaddr(endpoint, addr, len)) return std::unexpected(detail::error("connect", 0, "unsupported_address_family"));
    auto s = detail::make_socket(addr.ss_family, SOCK_STREAM);
    if (s == detail::invalid_socket) return std::unexpected(detail::error("socket", detail::last_error(), "socket_failed"));
    if (::connect(s, reinterpret_cast<sockaddr*>(&addr), len) != 0) { int e = detail::last_error(); detail::close_socket(s); return std::unexpected(detail::error("connect", e, "connect_failed")); }
    auto p = std::make_unique<TcpStream::Impl>(); p->socket = s; return TcpStream(std::move(p));
}
Result<Listener, NetError> listen(Endpoint endpoint, int backlog) {
    int init = 0; if (detail::init_error(init)) return std::unexpected(detail::error("startup", init, "startup_failed"));
    if (backlog < 0) return std::unexpected(detail::error("listen", 0, "invalid_backlog"));
    sockaddr_storage addr{}; socklen_t len = 0;
    if (!detail::to_sockaddr(endpoint, addr, len)) return std::unexpected(detail::error("listen", 0, "unsupported_address_family"));
    auto s = detail::make_socket(addr.ss_family, SOCK_STREAM);
    if (s == detail::invalid_socket) return std::unexpected(detail::error("socket", detail::last_error(), "socket_failed"));
    int yes = 1;
#ifdef _WIN32
    (void)setsockopt(s, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char*>(&yes), sizeof(yes));
#else
    (void)setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes));
#endif
    if (::bind(s, reinterpret_cast<sockaddr*>(&addr), len) != 0) { int e = detail::last_error(); detail::close_socket(s); return std::unexpected(detail::error("bind", e, "bind_failed")); }
    if (::listen(s, backlog) != 0) { int e = detail::last_error(); detail::close_socket(s); return std::unexpected(detail::error("listen", e, "listen_failed")); }
    auto p = std::make_unique<Listener::Impl>(); p->socket = s; return Listener(std::move(p));
}
Result<TcpStream, NetError> Listener::accept() {
    if (!impl_ || impl_->socket == detail::invalid_socket) return std::unexpected(detail::error("accept", 0, "closed"));
    auto s = ::accept(impl_->socket, nullptr, nullptr);
    if (s == detail::invalid_socket) return std::unexpected(detail::error("accept", detail::last_error(), "accept_failed"));
    auto p = std::make_unique<TcpStream::Impl>(); p->socket = s; return TcpStream(std::move(p));
}
Result<Endpoint, NetError> Listener::local_endpoint() const {
    if (!impl_ || impl_->socket == detail::invalid_socket) return std::unexpected(detail::error("local_endpoint", 0, "closed"));
    sockaddr_storage a{}; socklen_t n = sizeof(a);
    if (getsockname(impl_->socket, reinterpret_cast<sockaddr*>(&a), &n) != 0) return std::unexpected(detail::error("local_endpoint", detail::last_error(), "socket_query_failed"));
    return detail::from_sockaddr(a);
}
Result<void, NetError> TcpStream::close() {
    if (impl_ && impl_->socket != detail::invalid_socket) { detail::close_socket(impl_->socket); impl_->socket = detail::invalid_socket; }
    return {};
}
Result<void, NetError> Listener::close() {
    if (impl_ && impl_->socket != detail::invalid_socket) { detail::close_socket(impl_->socket); impl_->socket = detail::invalid_socket; }
    return {};
}
Result<io::Read, NetError> TcpStream::read_some(MutableBytes out) {
    if (!impl_ || impl_->socket == detail::invalid_socket) return std::unexpected(detail::error("read", 0, "closed"));
    if (out.empty()) return io::Read{0, false};
    auto count = std::min<std::size_t>(out.size(), static_cast<std::size_t>(INT_MAX));
#ifdef _WIN32
    int n = ::recv(impl_->socket, reinterpret_cast<char*>(out.data()), static_cast<int>(count), 0);
#else
    ssize_t n = ::recv(impl_->socket, out.data(), count, 0);
#endif
    if (n < 0) return std::unexpected(detail::error("read", detail::last_error(), "read_failed"));
    return io::Read{static_cast<std::size_t>(n), n == 0};
}
Result<std::size_t, NetError> TcpStream::write_some(Bytes in) {
    if (!impl_ || impl_->socket == detail::invalid_socket) return std::unexpected(detail::error("write", 0, "closed"));
    if (in.empty()) return std::size_t{0};
    auto count = std::min<std::size_t>(in.size(), static_cast<std::size_t>(INT_MAX));
#ifdef _WIN32
    int n = ::send(impl_->socket, reinterpret_cast<const char*>(in.data()), static_cast<int>(count), 0);
#else
    ssize_t n = ::send(impl_->socket, in.data(), count, MSG_NOSIGNAL);
#endif
    if (n < 0) return std::unexpected(detail::error("write", detail::last_error(), "write_failed"));
    return static_cast<std::size_t>(n);
}
Result<void, NetError> TcpStream::shutdown_write() {
    if (!impl_ || impl_->socket == detail::invalid_socket) return std::unexpected(detail::error("shutdown_write", 0, "closed"));
#ifdef _WIN32
    int r = ::shutdown(impl_->socket, SD_SEND);
#else
    int r = ::shutdown(impl_->socket, SHUT_WR);
#endif
    if (r != 0) return std::unexpected(detail::error("shutdown_write", detail::last_error(), "shutdown_failed"));
    return {};
}
} // namespace cx::net
