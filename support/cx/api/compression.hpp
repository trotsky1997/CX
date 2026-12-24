// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <cx/api/app.hpp>
#include <cx/http/compression_filter.hpp>
#include <utility>

namespace cx::api {
struct CompressionOptions {
    cx::http::CompressionFilterOptions filter{};
    bool skip_content_range = true;
};

inline cx::http::Middleware compression_middleware(CompressionOptions options = {}) {
    return [options=std::move(options)](const cx::http::Request& request,
           const cx::http::Handler& next) -> cx::http::Response {
        auto response=next(request);
        if(response.stream || response.status==101 ||
           (options.skip_content_range && response.headers.first("Content-Range")))
            return response;
        return cx::http::apply_compression_filter(request,std::move(response),options.filter);
    };
}
} // namespace cx::api
