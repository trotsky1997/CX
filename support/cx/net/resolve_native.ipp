#include "native_common.ipp"
// SPDX-License-Identifier: Apache-2.0
// Private synchronous OS resolver implementation. Include only from resolve_native.cpp.

#include "cx/net/resolve.hpp"

#include <algorithm>
#include <array>
#include <string>
#include <string_view>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#else
#include <netdb.h>
#include <sys/socket.h>
#include <netinet/in.h>
#endif

namespace cx::net {
namespace detail {

inline ResolveError resolver_error(int code) noexcept {
    return {ResolveErrorCode::system_error, code};
}

#if defined(_WIN32)
inline std::wstring wide_host(std::string_view value, bool& ok) {
    ok = false;
    if (value.empty() || value.size() > static_cast<std::size_t>(INT_MAX)) return {};
    const int needed = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, value.data(),
                                           static_cast<int>(value.size()), nullptr, 0);
    if (needed <= 0) return {};
    std::wstring result(static_cast<std::size_t>(needed), L'\0');
    if (MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, value.data(),
                            static_cast<int>(value.size()), result.data(), needed) != needed)
        return {};
    ok = true;
    return result;
}
#endif

} // namespace detail

cx::Result<ResolveReport, ResolveError> resolve(cx::TextView host, std::uint16_t port,
                                                        ResolveOptions options) {
    const std::string_view host_view = host.utf8();
    if (host_view.empty() || host_view.find('\0') != std::string_view::npos)
        return std::unexpected(ResolveError{ResolveErrorCode::invalid_host, 0});

    ResolveReport report;
    report.endpoints.reserve(std::min<std::size_t>(options.max_results, 64));
#ifdef _WIN32
    using NativeAddressInfo = ADDRINFOW;
#else
    using NativeAddressInfo = addrinfo;
#endif
    int startup_error = 0;
    if (detail::init_error(startup_error)) return std::unexpected(detail::resolver_error(startup_error));
    NativeAddressInfo hints{};
    hints.ai_family = options.family
        ? (*options.family == AddressFamily::ipv4 ? AF_INET : AF_INET6)
        : AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;

    const std::string service = std::to_string(port);
    NativeAddressInfo* head = nullptr;
#if defined(_WIN32)
    bool converted = false;
    const std::wstring wide = detail::wide_host(host_view, converted);
    if (!converted) return std::unexpected(ResolveError{ResolveErrorCode::invalid_host, 0});
    const std::wstring wide_service(service.begin(), service.end());
    const int status = GetAddrInfoW(wide.c_str(), wide_service.c_str(), &hints, &head);
#else
    const std::string owned_host(host_view);
    const int status = getaddrinfo(owned_host.c_str(), service.c_str(), &hints, &head);
#endif
    if (status != 0) return std::unexpected(detail::resolver_error(status));

    struct ListGuard {
        NativeAddressInfo* value;
        ~ListGuard() {
#ifdef _WIN32
            if (value) FreeAddrInfoW(value);
#else
            if (value) freeaddrinfo(value);
#endif
        }
    } guard{head};

    for (const NativeAddressInfo* item = head; item; item = item->ai_next) {
        Endpoint endpoint;
        if (item->ai_family == AF_INET && item->ai_addrlen >= sizeof(sockaddr_in)) {
            const auto* address = reinterpret_cast<const sockaddr_in*>(item->ai_addr);
            std::array<std::byte, 4> bytes{};
            const auto* raw = reinterpret_cast<const unsigned char*>(&address->sin_addr);
            for (std::size_t i = 0; i < bytes.size(); ++i) bytes[i] = static_cast<std::byte>(raw[i]);
            endpoint = Endpoint::from_ipv4(bytes, ntohs(address->sin_port));
        } else if (item->ai_family == AF_INET6 && item->ai_addrlen >= sizeof(sockaddr_in6)) {
            const auto* address = reinterpret_cast<const sockaddr_in6*>(item->ai_addr);
            std::array<std::byte, 16> bytes{};
            const auto* raw = reinterpret_cast<const unsigned char*>(&address->sin6_addr);
            for (std::size_t i = 0; i < bytes.size(); ++i) bytes[i] = static_cast<std::byte>(raw[i]);
            endpoint = Endpoint::from_ipv6(bytes, ntohs(address->sin6_port), address->sin6_scope_id);
        } else {
            continue;
        }
        if (report.endpoints.size() == options.max_results) {
            report.truncated = true;
            break;
        }
        report.endpoints.push_back(endpoint);
    }
    return report;
}

} // namespace cx::net
