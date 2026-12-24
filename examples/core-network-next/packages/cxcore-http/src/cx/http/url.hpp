#pragma once
// SPDX-License-Identifier: Apache-2.0

#ifndef CX_HTTP_BUILDING_MODULE
#include "cx/core/prelude.hpp"
#endif

#include <cstdint>
#include <string>
#include <string_view>

namespace cx::http {

enum class UrlError {
    invalid_input,
    unsupported_scheme,
    invalid_authority,
    invalid_host,
    invalid_port,
};

class Url {
public:
    static Result<Url, UrlError> parse(TextView input);

    std::string_view scheme() const& noexcept { return scheme_; }
    std::string_view scheme() const&& = delete;
    std::string_view host() const& noexcept { return host_; }
    std::string_view host() const&& = delete;
    std::string_view path() const& noexcept { return path_; }
    std::string_view path() const&& = delete;
    std::string_view query() const& noexcept { return query_; }
    std::string_view query() const&& = delete;
    std::string_view fragment() const& noexcept { return fragment_; }
    std::string_view fragment() const&& = delete;
    std::uint16_t port() const noexcept { return port_; }
    bool explicit_port() const noexcept { return explicit_port_; }
    bool secure() const noexcept { return secure_; }
    std::string request_target() const;

private:
    std::string scheme_;
    std::string host_;
    std::string path_;
    std::string query_;
    std::string fragment_;
    std::uint16_t port_ = 80;
    bool explicit_port_ = false;
    bool secure_ = false;
};

} // namespace cx::http
