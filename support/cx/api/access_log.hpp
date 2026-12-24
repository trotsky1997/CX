// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cx/http/middleware.hpp>
#include <cx/logging/logger.hpp>
#include <cstddef>
#include <expected>
#include <memory>
#include <string>

namespace cx::api {

enum class AccessLogError { missing_logger, invalid_options };

struct AccessLogOptions {
    std::string category="cx.api.access";
    cx::logging::Level success=cx::logging::Level::info;
    cx::logging::Level client_error=cx::logging::Level::warn;
    cx::logging::Level server_error=cx::logging::Level::error;
    bool include_path=true;
    std::size_t max_path_bytes=2048;
};

// Measures handler/middleware completion, including response status and
// whether the returned body is streamed. The logger is shared by the owned
// middleware. Sink failures never change application responses.
std::expected<cx::http::Middleware,AccessLogError> access_log(
    std::shared_ptr<cx::logging::Logger> logger,AccessLogOptions options={});

} // namespace cx::api
