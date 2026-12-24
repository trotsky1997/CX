#pragma once
// SPDX-License-Identifier: Apache-2.0

#ifndef CX_NET_BUILDING_MODULE
#include "cx/net/endpoint.hpp"
#include <optional>
#include <vector>
#endif

namespace cx::net {

struct ResolveOptions {
    std::size_t max_results = 64;
    std::optional<AddressFamily> family;
};

enum class ResolveErrorCode : std::uint8_t { invalid_host, system_error };

struct ResolveError {
    ResolveErrorCode code = ResolveErrorCode::system_error;
    int system_code = 0;
};

struct ResolveReport {
    std::vector<Endpoint> endpoints;
    bool truncated = false;
};

cx::Result<ResolveReport, ResolveError> resolve(cx::TextView host, std::uint16_t port,
                                                 ResolveOptions options = {});

} // namespace cx::net
