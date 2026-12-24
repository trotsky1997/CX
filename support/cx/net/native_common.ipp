#pragma once
#include <cx/net/endpoint.hpp>
#include <cx/net/error.hpp>
#include <cstring>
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


} // namespace cx::net
