#pragma once
// SPDX-License-Identifier: Apache-2.0

#ifndef CX_HTTP_BUILDING_MODULE
#include <cx/http/exchange.hpp>
#include <chrono>
#include <cstddef>
#include <filesystem>
#include <optional>
#include <string>
#endif

namespace cx::http {

inline constexpr std::size_t max_tls_redirects_cap = 10;
inline constexpr std::chrono::milliseconds max_tls_timeout_cap{86'400'000};

struct TlsOptions {
    std::optional<std::filesystem::path> ca_bundle;
    std::chrono::milliseconds connect_timeout{10'000};
    std::chrono::milliseconds total_timeout{30'000};
    bool follow_redirects = false;
    std::size_t max_redirects = 5;
    std::optional<std::string> proxy;
    bool allow_env_proxy = false;
};

struct TlsClientOptions {
    ClientOptions client;
    TlsOptions tls;
    HeaderOptions response_headers;
    std::size_t max_response_bytes = 16u * 1024u * 1024u;
    std::size_t max_status_line_bytes = 8192;
};

[[nodiscard]] bool tls_supported() noexcept;

Result<Response, ExchangeError> request_tls(const Url& url,
                                            Request request,
                                            TlsClientOptions options = {});

} // namespace cx::http
