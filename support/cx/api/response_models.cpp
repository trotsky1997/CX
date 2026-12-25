// SPDX-License-Identifier: Apache-2.0
#include <cx/api/response_models.hpp>

#include <algorithm>
#include <utility>

namespace cx::api {
namespace {

bool same_media_type(std::string_view first, std::string_view second) noexcept {
    if (first == second) return true;
    // Bare media type names are ASCII case-insensitive. Do not fold
    // parameter values, which may be case-sensitive.
    if (first.find(';') != first.npos || second.find(';') != second.npos)
        return false;
    return cx::http::detail::ascii_iequals(first, second);
}

} // namespace

void declare_response_model(RouteSpec& route, unsigned status,
                            std::string description, BodySpec body) {
    auto response = std::find_if(route.responses.begin(), route.responses.end(),
        [status](const ResponseSpec& item) { return item.status == status; });
    if (response == route.responses.end()) {
        route.responses.push_back(ResponseSpec{status, std::move(description), std::move(body)});
        return;
    }

    response->description = std::move(description);
    if (response->body && same_media_type(response->body->media_type, body.media_type)) {
        response->body = std::move(body);
        return;
    }
    auto representation = std::find_if(response->additional_bodies.begin(),
        response->additional_bodies.end(),
        [&body](const BodySpec& item) { return same_media_type(item.media_type, body.media_type); });
    if (representation != response->additional_bodies.end()) {
        *representation = std::move(body);
    } else if (!response->body) {
        response->body = std::move(body);
    } else {
        response->additional_bodies.push_back(std::move(body));
    }
}

void declare_empty_response(RouteSpec& route, unsigned status, std::string description) {
    auto response = std::find_if(route.responses.begin(), route.responses.end(),
        [status](const ResponseSpec& item) { return item.status == status; });
    if (response == route.responses.end()) {
        route.responses.push_back(ResponseSpec{status, std::move(description), std::nullopt});
        return;
    }
    response->description = std::move(description);
    response->body.reset();
    response->additional_bodies.clear();
}

bool declare_response_header(RouteSpec& route, unsigned status, ResponseHeaderSpec header) {
    auto response = std::find_if(route.responses.begin(), route.responses.end(),
        [status](const ResponseSpec& item) { return item.status == status; });
    if (response == route.responses.end()) return false;
    auto existing = std::find_if(response->headers.begin(), response->headers.end(),
        [&header](const ResponseHeaderSpec& item) {
            return cx::http::detail::ascii_iequals(item.name, header.name);
        });
    if (existing == response->headers.end())
        response->headers.push_back(std::move(header));
    else
        *existing = std::move(header);
    return true;
}

} // namespace cx::api
