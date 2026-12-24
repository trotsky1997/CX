// SPDX-License-Identifier: Apache-2.0
#include "negotiate_response.hpp"
#include <span>

#include <algorithm>
#include <string_view>
#include <utility>

namespace cx::api {
namespace {

bool has_vary_accept(const cx::http::Headers& headers) {
    for (const auto value : headers.all("Vary")) {
        std::size_t begin = 0;
        while (begin <= value.size()) {
            const auto end = value.find(',', begin);
            auto token = value.substr(begin, end == std::string_view::npos ? value.size() - begin : end - begin);
            while (!token.empty() && (token.front() == ' ' || token.front() == '\t')) token.remove_prefix(1);
            while (!token.empty() && (token.back() == ' ' || token.back() == '\t')) token.remove_suffix(1);
            if (token == "*" || (token.size() == 6 &&
                (token[0] == 'A' || token[0] == 'a') &&
                (token[1] == 'C' || token[1] == 'c') &&
                (token[2] == 'C' || token[2] == 'c') &&
                (token[3] == 'E' || token[3] == 'e') &&
                (token[4] == 'P' || token[4] == 'p') &&
                (token[5] == 'T' || token[5] == 't'))) return true;
            if (end == std::string_view::npos) break;
            begin = end + 1;
        }
    }
    return false;
}

void add_vary_accept(cx::http::Response& response) {
    if (!has_vary_accept(response.headers)) {
        const auto existing = response.headers.first("Vary");
        std::string value;
        if (existing) {
            value.assign(*existing);
            if (!value.empty()) value += ", ";
            value += "Accept";
            response.headers.set("Vary", value);
        } else {
            response.headers.set("Vary", "Accept");
        }
    }
}

cx::http::Response not_acceptable() {
    cx::http::Response response;
    response.status = 406;
    response.headers.set("Content-Type", "application/problem+json");
    constexpr std::string_view body=R"({"type":"about:blank","title":"Not Acceptable","status":406})";
    const auto bytes=std::as_bytes(std::span(body.data(),body.size()));
    response.body.assign(bytes.begin(),bytes.end());
    return response;
}

} // namespace

std::expected<void, AppError> add_negotiated_response(
    App& app, RouteSpec route,
    std::vector<NegotiatedResponseRepresentation> representations,
    unsigned status, std::string description,
    cx::http::NegotiationOptions options) {
    if (representations.empty()) {
        return std::unexpected(AppError{AppErrorCode::invalid_metadata, "at least one response representation is required", std::nullopt});
    }

    std::vector<cx::http::MediaType> media_types;
    media_types.reserve(representations.size());
    for (const auto& representation : representations) {
        if (representation.handler) {
            auto parsed = cx::http::parse_media_type(representation.body.media_type);
            if (!parsed) {
                return std::unexpected(AppError{AppErrorCode::invalid_metadata, "invalid response media type: " + representation.body.media_type, std::nullopt});
            }
            media_types.push_back(std::move(*parsed));
        } else {
            return std::unexpected(AppError{AppErrorCode::empty_handler, "empty negotiated response handler", std::nullopt});
        }
    }

    ResponseSpec response_spec;
    response_spec.status = status;
    response_spec.description = std::move(description);
    response_spec.body = representations.front().body;
    for (std::size_t i = 1; i < representations.size(); ++i)
        response_spec.additional_bodies.push_back(representations[i].body);
    route.responses.push_back(std::move(response_spec));

    Handler adapter = [representations = std::move(representations), media_types = std::move(media_types), options](const RequestContext& context) mutable {
        const auto accept = context.header("Accept").value_or(std::string_view{});
        auto selected = cx::http::negotiate_media(accept, media_types, options);
        if (!selected || !*selected) {
            auto response = not_acceptable();
            add_vary_accept(response);
            return response;
        }

        const auto index = (*selected)->index;
        auto response = representations[index].handler(context);
        response.headers.set("Content-Type", representations[index].body.media_type);
        add_vary_accept(response);
        return response;
    };

    return app.add(std::move(route), std::move(adapter));
}

} // namespace cx::api
