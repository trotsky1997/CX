// SPDX-License-Identifier: Apache-2.0
#include "native_common.ipp"
#include <chrono>
#include <stop_token>
#ifndef _WIN32
#include <fcntl.h>
#include <poll.h>
#endif
namespace cx::net {
namespace {

struct TcpSocketOwner {
    detail::NativeSocket socket = detail::invalid_socket;
    explicit TcpSocketOwner(detail::NativeSocket value) noexcept : socket(value) {}
    ~TcpSocketOwner() { detail::close_socket(socket); }
    TcpSocketOwner(const TcpSocketOwner&) = delete;
    TcpSocketOwner& operator=(const TcpSocketOwner&) = delete;
    detail::NativeSocket release() noexcept {
        return std::exchange(socket, detail::invalid_socket);
    }
};

bool tcp_interrupted(int error) {
#ifdef _WIN32
    return error == WSAEINTR;
#else
    return error == EINTR;
#endif
}

bool tcp_would_block(int error) {
#ifdef _WIN32
    return error == WSAEWOULDBLOCK;
#else
    return error == EAGAIN || error == EWOULDBLOCK;
#endif
}

// On POSIX preserve all descriptor status flags. Windows sockets created by
// this API start in blocking mode and no other API changes their mode.
Result<void, NetError> tcp_set_blocking(detail::NativeSocket socket, bool blocking) {
#ifdef _WIN32
    u_long mode = blocking ? 0 : 1;
    if (::ioctlsocket(socket, FIONBIO, &mode) != 0)
        return std::unexpected(detail::error("set_blocking", detail::last_error(), "socket_mode_failed"));
#else
    const int flags = ::fcntl(socket, F_GETFL, 0);
    if (flags < 0)
        return std::unexpected(detail::error("set_blocking", detail::last_error(), "socket_mode_failed"));
    const int updated = blocking ? (flags & ~O_NONBLOCK) : (flags | O_NONBLOCK);
    if (updated != flags && ::fcntl(socket, F_SETFL, updated) < 0)
        return std::unexpected(detail::error("set_blocking", detail::last_error(), "socket_mode_failed"));
#endif
    return {};
}

Result<void, NetError> tcp_restore_listener_mode(detail::NativeSocket socket
#ifndef _WIN32
    , int flags
#endif
) {
#ifdef _WIN32
    return tcp_set_blocking(socket, true);
#else
    if (::fcntl(socket, F_SETFL, flags) < 0)
        return std::unexpected(detail::error("accept_until", detail::last_error(), "socket_mode_failed"));
    return {};
#endif
}

// Returns readiness or a bounded wait expiration. The caller rechecks both
// cancellation and the absolute deadline after every wait.
Result<bool, NetError> tcp_wait_readable(detail::NativeSocket socket, int milliseconds) {
#ifdef _WIN32
    fd_set readers;
    FD_ZERO(&readers);
    FD_SET(socket, &readers);
    timeval timeout{};
    timeout.tv_sec = milliseconds / 1000;
    timeout.tv_usec = (milliseconds % 1000) * 1000;
    const int result = ::select(0, &readers, nullptr, nullptr, &timeout);
#else
    pollfd descriptor{};
    descriptor.fd = socket;
    descriptor.events = POLLIN;
    const int result = ::poll(&descriptor, 1, milliseconds);
    if (result > 0 && (descriptor.revents & POLLNVAL))
        return std::unexpected(detail::error("accept_until", EBADF, "network_error"));
#endif
    if (result < 0) {
        const int error = detail::last_error();
        if (tcp_interrupted(error)) return false;
        return std::unexpected(detail::error("accept_until", error));
    }
    return result > 0;
}

} // namespace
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
Result<TcpStream, NetError> Listener::accept_until(
    std::chrono::steady_clock::time_point deadline, std::stop_token stop) {
    using Clock = std::chrono::steady_clock;
    if (!impl_ || impl_->socket==detail::invalid_socket) return std::unexpected(detail::error("accept_until", 0, "closed"));
    if (stop.stop_requested()) return std::unexpected(detail::error("accept_until", 0, "cancelled"));
    if (Clock::now() >= deadline) return std::unexpected(detail::error("accept_until", 0, "timeout"));

    const auto listener = impl_->socket;
#ifndef _WIN32
    const int original_flags = ::fcntl(listener, F_GETFL, 0);
    if (original_flags < 0)
        return std::unexpected(detail::error("accept_until", detail::last_error(), "socket_mode_failed"));
#endif
    auto nonblocking = tcp_set_blocking(listener, false);
    if (!nonblocking) return std::unexpected(nonblocking.error());

    // Restore even if allocation or error construction throws. If restoration
    // fails, close the listener so it cannot escape in an unexpected mode.
    struct Restore {
        Listener& owner;
        detail::NativeSocket socket;
#ifndef _WIN32
        int flags;
#endif
        bool active = true;
        Result<void, NetError> finish() {
            auto result = tcp_restore_listener_mode(socket
#ifndef _WIN32
                , flags
#endif
            );
            active = false;
            if (!result) (void)owner.close();
            return result;
        }
        ~Restore() {
            if (!active) return;
#ifdef _WIN32
            u_long mode = 0;
            if (::ioctlsocket(socket, FIONBIO, &mode) != 0) (void)owner.close();
#else
            if (::fcntl(socket, F_SETFL, flags) < 0) (void)owner.close();
#endif
        }
    } restore{*this, listener
#ifndef _WIN32
        , original_flags
#endif
    };

    auto accept_ready = [&]() -> Result<TcpStream, NetError> {
        constexpr auto quantum = std::chrono::milliseconds(50);
        for (;;) {
            if (stop.stop_requested()) return std::unexpected(detail::error("accept_until", 0, "cancelled"));
            const auto now = Clock::now();
            if (now >= deadline) return std::unexpected(detail::error("accept_until", 0, "timeout"));
            // Compare before subtracting so even time_point::max() is safe.
            const auto wait = deadline > now + quantum ? quantum :
                std::chrono::ceil<std::chrono::milliseconds>(deadline - now);
            auto ready = tcp_wait_readable(listener, static_cast<int>(wait.count()));
            if (!ready) return std::unexpected(ready.error());
            if (!ready.value()) continue;
            if (stop.stop_requested() || Clock::now() >= deadline) continue;
            TcpSocketOwner socket(::accept(listener, nullptr, nullptr));
            if (socket.socket == detail::invalid_socket) {
                const int error = detail::last_error();
                if (tcp_would_block(error) || tcp_interrupted(error)) continue;
#ifdef __linux__
                if (error == ECONNABORTED || error == EPROTO) continue;
#endif
                return std::unexpected(detail::error("accept_until", error));
            }
            // Winsock can inherit nonblocking mode from the listener. Explicitly
            // clear it on every platform before transferring the accepted socket.
            auto blocking = tcp_set_blocking(socket.socket, true);
            if (!blocking) return std::unexpected(blocking.error());
            auto impl=std::make_unique<TcpStream::Impl>();
            impl->socket=socket.release();
            return TcpStream(std::move(impl));
        }
    };
    auto result = accept_ready();
    auto restored = restore.finish();
    if (!restored) return std::unexpected(restored.error());
    return result;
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
