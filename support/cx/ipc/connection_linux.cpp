// SPDX-License-Identifier: Apache-2.0
#include "endpoint.hpp"

#if defined(__linux__)
#include <algorithm>
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>
#include <utility>

namespace cx::ipc {
namespace {
using Clock = std::chrono::steady_clock;
constexpr auto cancel_slice = std::chrono::milliseconds(20);

Error sys_error(const char* op, int e = errno) {
    ErrorCode code = ErrorCode::system;
    switch (e) {
    case ENOENT: code = ErrorCode::not_found; break;
    case EEXIST: case EADDRINUSE: code = ErrorCode::already_exists; break;
    case EACCES: case EPERM: code = ErrorCode::permission; break;
    case EAGAIN: code = ErrorCode::would_block; break;
    case EINTR: code = ErrorCode::interrupted; break;
    case ETIMEDOUT: code = ErrorCode::timeout; break;
    case ENAMETOOLONG: code = ErrorCode::limit; break;
    case EBADF: case ENOTCONN: case EPIPE: code = ErrorCode::closed; break;
    default: break;
    }
    return {code, op, std::strerror(e), e};
}
Error invalid_path(const char* message) { return {ErrorCode::invalid_endpoint, "endpoint", message, 0}; }
Error timed_out(const char* op) { return {ErrorCode::timeout, op, "operation deadline expired", ETIMEDOUT}; }
Error cancelled(const char* op) { return {ErrorCode::interrupted, op, "operation stopped", EINTR}; }
Result<sockaddr_un> address_of(const Endpoint& ep) {
    if (ep.kind != EndpointKind::unix_socket)
        return std::unexpected(Error{ErrorCode::unsupported, "endpoint", "Linux supports filesystem Unix sockets only", 0});
    if (ep.address.empty() || ep.address.front() != '/' || ep.address.find('\0') != std::string::npos)
        return std::unexpected(invalid_path("Unix socket requires an absolute filesystem path"));
    sockaddr_un addr{};
    addr.sun_family = AF_UNIX;
    if (ep.address.size() >= sizeof(addr.sun_path))
        return std::unexpected(Error{ErrorCode::limit, "endpoint", "Unix socket path is too long", ENAMETOOLONG});
    std::memcpy(addr.sun_path, ep.address.c_str(), ep.address.size() + 1);
    return addr;
}
int make_socket() { return ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0); }
int poll_timeout(Clock::time_point deadline) {
    auto left = deadline - Clock::now();
    if (left <= Clock::duration::zero()) return 0;
    auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(left);
    if (ms < left) ++ms;
    return static_cast<int>(std::min(ms, cancel_slice).count());
}
Clock::time_point make_deadline(std::chrono::milliseconds d) {
    const auto now = Clock::now();
    if (d <= std::chrono::milliseconds::zero()) return now;
    const auto room = Clock::time_point::max() - now;
    return d >= std::chrono::duration_cast<std::chrono::milliseconds>(room)
        ? Clock::time_point::max() : now + d;
}
Result<bool> wait_ready(int fd, short events, Clock::time_point deadline, std::stop_token stop, const char* op) {
    for (;;) {
        if (stop.stop_requested()) return std::unexpected(cancelled(op));
        const int ms = poll_timeout(deadline);
        if (ms == 0) return std::unexpected(timed_out(op));
        pollfd pfd{fd, events, 0};
        const int rc = ::poll(&pfd, 1, ms);
        if (rc < 0) {
            if (errno == EINTR) continue;
            return std::unexpected(sys_error("poll"));
        }
        if (rc == 0) continue;
        return true;
    }
}
Result<Peer> peer_for(int fd, bool same_user) {
    ucred cred{}; socklen_t n = sizeof(cred);
    if (::getsockopt(fd, SOL_SOCKET, SO_PEERCRED, &cred, &n) < 0) return std::unexpected(sys_error("getsockopt(SO_PEERCRED)"));
    if (same_user && cred.uid != ::geteuid())
        return std::unexpected(Error{ErrorCode::permission, "peer", "peer effective user does not match", EACCES});
    Peer p; p.process_id = static_cast<std::uint64_t>(cred.pid); p.user_id = static_cast<std::uint64_t>(cred.uid); p.group_id = static_cast<std::uint64_t>(cred.gid);
    p.principal = "uid:" + std::to_string(cred.uid);
    return p;
}
}

struct Connection::Impl { int fd = -1; bool same_user = true; bool write_shutdown = false; };
struct Listener::Impl { int fd = -1; std::string path; dev_t dev{}; ino_t ino{}; bool owns_path = false; bool same_user = true; };

Connection::Connection() = default;
Connection::Connection(std::unique_ptr<Impl> p) : impl_(std::move(p)) {}
Connection::~Connection() { close(); }
Connection::Connection(Connection&&) noexcept = default;
Connection& Connection::operator=(Connection&& other) noexcept { if (this != &other) { close(); impl_ = std::move(other.impl_); } return *this; }
Result<Connection> Connection::connect(const Endpoint& ep, ConnectOptions options) {
    auto addr = address_of(ep); if (!addr) return std::unexpected(addr.error());
    int fd = make_socket(); if (fd < 0) return std::unexpected(sys_error("socket"));
    int flags = ::fcntl(fd, F_GETFL, 0);
    if (flags < 0 || ::fcntl(fd, F_SETFL, flags | O_NONBLOCK) < 0) { auto e = sys_error("fcntl"); ::close(fd); return std::unexpected(e); }
    int rc = ::connect(fd, reinterpret_cast<const sockaddr*>(&*addr), sizeof(sa_family_t) + std::strlen(addr->sun_path) + 1);
    if (rc < 0 && errno != EINPROGRESS) { auto e = sys_error("connect"); ::close(fd); return std::unexpected(e); }
    if (rc < 0) {
        pollfd pfd{fd, POLLOUT, 0};
        do { rc = ::poll(&pfd, 1, static_cast<int>(std::clamp<long long>(options.timeout.count(), 0, 2147483647))); } while (rc < 0 && errno == EINTR);
        if (rc == 0) { ::close(fd); return std::unexpected(timed_out("connect")); }
        if (rc < 0) { auto e = sys_error("poll"); ::close(fd); return std::unexpected(e); }
        int soerr = 0; socklen_t n = sizeof(soerr);
        if (::getsockopt(fd, SOL_SOCKET, SO_ERROR, &soerr, &n) < 0) { auto e = sys_error("getsockopt(SO_ERROR)"); ::close(fd); return std::unexpected(e); }
        if (soerr) { auto e = sys_error("connect", soerr); ::close(fd); return std::unexpected(e); }
    }
    if (::fcntl(fd, F_SETFL, flags & ~O_NONBLOCK) < 0) { auto e = sys_error("fcntl"); ::close(fd); return std::unexpected(e); }
    auto p = peer_for(fd, options.same_user); if (!p) { auto e = p.error(); ::close(fd); return std::unexpected(e); }
    auto impl = std::make_unique<Impl>(); impl->fd = fd; impl->same_user = options.same_user; return Connection(std::move(impl));
}
Result<std::size_t> Connection::read_some(::cx::MutableBytes out) {
    if (!open()) return std::unexpected(Error{ErrorCode::closed, "read", "connection is closed", EBADF});
    if (out.empty()) return std::size_t{0};
    ssize_t n; do { n = ::read(impl_->fd, out.data(), out.size()); } while (n < 0 && errno == EINTR);
    if (n < 0) return std::unexpected(sys_error("read")); return static_cast<std::size_t>(n);
}
Result<std::size_t> Connection::write_some(::cx::Bytes in) {
    if (!open() || impl_->write_shutdown) return std::unexpected(Error{ErrorCode::closed, "write", "connection write side is closed", EBADF});
    if (in.empty()) return std::size_t{0};
    ssize_t n; do { n = ::send(impl_->fd, in.data(), in.size(), MSG_NOSIGNAL); } while (n < 0 && errno == EINTR);
    if (n < 0) return std::unexpected(sys_error("send")); return static_cast<std::size_t>(n);
}
Result<std::size_t> Connection::read_some_for(::cx::MutableBytes out, std::chrono::milliseconds duration, std::stop_token stop) {
    if (!open()) return std::unexpected(Error{ErrorCode::closed, "read", "connection is closed", EBADF});
    if (out.empty()) return std::size_t{0};
    const auto deadline = make_deadline(duration);
    for (;;) {
        if (stop.stop_requested()) return std::unexpected(cancelled("read"));
        auto ready = wait_ready(impl_->fd, POLLIN, deadline, stop, "read"); if (!ready) return std::unexpected(ready.error());
        const auto n = ::recv(impl_->fd, out.data(), out.size(), MSG_DONTWAIT);
        if (n >= 0) return static_cast<std::size_t>(n);
        if (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK) continue;
        return std::unexpected(sys_error("recv"));
    }
}
Result<std::size_t> Connection::write_some_for(::cx::Bytes in, std::chrono::milliseconds duration, std::stop_token stop) {
    if (!open() || impl_->write_shutdown) return std::unexpected(Error{ErrorCode::closed, "write", "connection write side is closed", EBADF});
    if (in.empty()) return std::size_t{0};
    const auto deadline = make_deadline(duration);
    for (;;) {
        if (stop.stop_requested()) return std::unexpected(cancelled("write"));
        auto ready = wait_ready(impl_->fd, POLLOUT, deadline, stop, "write"); if (!ready) return std::unexpected(ready.error());
        const auto n = ::send(impl_->fd, in.data(), in.size(), MSG_DONTWAIT | MSG_NOSIGNAL);
        if (n >= 0) return static_cast<std::size_t>(n);
        if (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK) continue;
        return std::unexpected(sys_error("send"));
    }
}
Result<void> Connection::shutdown_write() noexcept {
    if (!open()) return std::unexpected(Error{ErrorCode::closed,"shutdown_write","connection is closed",EBADF});
    if (impl_->write_shutdown) return {};
    int rc;
    do { rc=::shutdown(impl_->fd,SHUT_WR); } while(rc<0 && errno==EINTR);
    if(rc<0) return std::unexpected(sys_error("shutdown_write"));
    impl_->write_shutdown=true;
    return {};
}
Result<Peer> Connection::peer() const {
    if (!open()) return std::unexpected(Error{ErrorCode::closed, "peer", "connection is closed", EBADF});
    return peer_for(impl_->fd, impl_->same_user);
}
bool Connection::open() const noexcept { return impl_ && impl_->fd >= 0; }
void Connection::close() noexcept { if (impl_ && impl_->fd >= 0) { ::close(impl_->fd); impl_->fd = -1; } }

Listener::Listener() = default;
Listener::Listener(std::unique_ptr<Impl> p) : impl_(std::move(p)) {}
Listener::~Listener() { close(); }
Listener::Listener(Listener&&) noexcept = default;
Listener& Listener::operator=(Listener&& other) noexcept { if (this != &other) { close(); impl_ = std::move(other.impl_); } return *this; }
Result<Listener> Listener::listen(const Endpoint& ep, ListenOptions options) {
    auto addr = address_of(ep); if (!addr) return std::unexpected(addr.error());
    int fd = make_socket(); if (fd < 0) return std::unexpected(sys_error("socket"));
    const socklen_t len = static_cast<socklen_t>(sizeof(sa_family_t) + std::strlen(addr->sun_path) + 1);
    if (::bind(fd, reinterpret_cast<const sockaddr*>(&*addr), len) < 0) { auto e = sys_error("bind"); ::close(fd); return std::unexpected(e); }
    struct stat st{};
    if (::lstat(ep.address.c_str(), &st) < 0) { auto e = sys_error("lstat"); ::close(fd); return std::unexpected(e); }
    auto p = std::make_unique<Impl>(); p->fd = fd; p->path = ep.address; p->dev = st.st_dev; p->ino = st.st_ino; p->owns_path = true; p->same_user = options.same_user;
    if (::chmod(ep.address.c_str(), 0600) < 0) { auto e = sys_error("chmod"); Listener tmp(std::move(p)); tmp.close(); return std::unexpected(e); }
    if (::listen(fd, static_cast<int>(options.backlog ? options.backlog : 1)) < 0) { auto e = sys_error("listen"); Listener tmp(std::move(p)); tmp.close(); return std::unexpected(e); }
    return Listener(std::move(p));
}
Result<Connection> Listener::accept() {
    if (!open()) return std::unexpected(Error{ErrorCode::closed, "accept", "listener is closed", EBADF});
    int fd; do { fd = ::accept4(impl_->fd, nullptr, nullptr, SOCK_CLOEXEC); } while (fd < 0 && errno == EINTR);
    if (fd < 0) return std::unexpected(sys_error("accept4"));
    auto peer = peer_for(fd, impl_->same_user); if (!peer) { auto e = peer.error(); ::close(fd); return std::unexpected(e); }
    auto p = std::make_unique<Connection::Impl>(); p->fd = fd; p->same_user = impl_->same_user; return Connection(std::move(p));
}
Result<Connection> Listener::accept_for(std::chrono::milliseconds duration, std::stop_token stop) {
    if (!open()) return std::unexpected(Error{ErrorCode::closed, "accept", "listener is closed", EBADF});
    const auto deadline = make_deadline(duration);
    for (;;) {
        if (stop.stop_requested()) return std::unexpected(cancelled("accept"));
        auto ready = wait_ready(impl_->fd, POLLIN, deadline, stop, "accept"); if (!ready) return std::unexpected(ready.error());
        const int fd = ::accept4(impl_->fd, nullptr, nullptr, SOCK_CLOEXEC | SOCK_NONBLOCK);
        if (fd < 0) {
            if (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK) continue;
            return std::unexpected(sys_error("accept4"));
        }
        const int flags = ::fcntl(fd, F_GETFL, 0);
        if (flags < 0 || ::fcntl(fd, F_SETFL, flags & ~O_NONBLOCK) < 0) { auto e = sys_error("fcntl"); ::close(fd); return std::unexpected(e); }
        auto peer = peer_for(fd, impl_->same_user); if (!peer) { auto e = peer.error(); ::close(fd); return std::unexpected(e); }
        auto p = std::make_unique<Connection::Impl>(); p->fd = fd; p->same_user = impl_->same_user; return Connection(std::move(p));
    }
}
bool Listener::open() const noexcept { return impl_ && impl_->fd >= 0; }
void Listener::close() noexcept {
    if (!impl_) return;
    if (impl_->fd >= 0) { ::close(impl_->fd); impl_->fd = -1; }
    if (impl_->owns_path) {
        struct stat st{};
        if (::lstat(impl_->path.c_str(), &st) == 0 && st.st_dev == impl_->dev && st.st_ino == impl_->ino) ::unlink(impl_->path.c_str());
        impl_->owns_path = false;
    }
}
} // namespace cx::ipc
#else
#error "connection_linux.cpp is Linux-only"
#endif
