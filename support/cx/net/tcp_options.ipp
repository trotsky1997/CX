// SPDX-License-Identifier: Apache-2.0
// Private socket option implementations included after tcp_native.ipp.

#include <chrono>
#include <limits>
#include <utility>

#ifndef _WIN32
#include <netinet/tcp.h>
#include <sys/time.h>
#endif

namespace cx::net {
namespace {

Result<void, NetError> set_tcp_socket_timeout(
    detail::NativeSocket socket,
    int option,
    const char* operation,
    std::chrono::milliseconds timeout) {
    if (timeout < std::chrono::milliseconds::zero()) {
        return std::unexpected(detail::error(operation, 0, "invalid_timeout"));
    }

    const auto ms = timeout.count();
#ifdef _WIN32
    if (std::cmp_greater(ms, std::numeric_limits<DWORD>::max())) {
        return std::unexpected(detail::error(operation, 0, "invalid_timeout"));
    }
    const DWORD value = static_cast<DWORD>(ms);
    if (::setsockopt(
            socket,
            SOL_SOCKET,
            option,
            reinterpret_cast<const char*>(&value),
            static_cast<int>(sizeof(value))) != 0) {
        return std::unexpected(detail::error(operation, detail::last_error(), "socket_option_failed"));
    }
#else
    struct timeval tv {};
    using SecT = decltype(tv.tv_sec);
    using UsecT = decltype(tv.tv_usec);
    const auto secs = ms / 1000;
    const auto rem_ms = ms % 1000;
    if (std::cmp_greater(secs, std::numeric_limits<SecT>::max()) ||
        std::cmp_greater(rem_ms * 1000, std::numeric_limits<UsecT>::max())) {
        return std::unexpected(detail::error(operation, 0, "invalid_timeout"));
    }
    tv.tv_sec = static_cast<SecT>(secs);
    tv.tv_usec = static_cast<UsecT>(rem_ms * 1000);
    if (::setsockopt(
            socket,
            SOL_SOCKET,
            option,
            &tv,
            static_cast<socklen_t>(sizeof(tv))) != 0) {
        return std::unexpected(detail::error(operation, detail::last_error(), "socket_option_failed"));
    }
#endif
    return {};
}

} // namespace

Result<void, NetError> TcpStream::set_read_timeout(std::chrono::milliseconds timeout) {
    if (!impl_ || impl_->socket == detail::invalid_socket) {
        return std::unexpected(detail::error("set_read_timeout", 0, "closed"));
    }
    return set_tcp_socket_timeout(impl_->socket, SO_RCVTIMEO, "set_read_timeout", timeout);
}

Result<void, NetError> TcpStream::set_write_timeout(std::chrono::milliseconds timeout) {
    if (!impl_ || impl_->socket == detail::invalid_socket) {
        return std::unexpected(detail::error("set_write_timeout", 0, "closed"));
    }
    return set_tcp_socket_timeout(impl_->socket, SO_SNDTIMEO, "set_write_timeout", timeout);
}

Result<void, NetError> TcpStream::set_nodelay(bool enabled) {
    if (!impl_ || impl_->socket == detail::invalid_socket) {
        return std::unexpected(detail::error("set_nodelay", 0, "closed"));
    }
    const int value = enabled ? 1 : 0;
#ifdef _WIN32
    if (::setsockopt(
            impl_->socket,
            IPPROTO_TCP,
            TCP_NODELAY,
            reinterpret_cast<const char*>(&value),
            static_cast<int>(sizeof(value))) != 0) {
        return std::unexpected(detail::error("set_nodelay", detail::last_error(), "socket_option_failed"));
    }
#else
    if (::setsockopt(
            impl_->socket,
            IPPROTO_TCP,
            TCP_NODELAY,
            &value,
            static_cast<socklen_t>(sizeof(value))) != 0) {
        return std::unexpected(detail::error("set_nodelay", detail::last_error(), "socket_option_failed"));
    }
#endif
    return {};
}

} // namespace cx::net
