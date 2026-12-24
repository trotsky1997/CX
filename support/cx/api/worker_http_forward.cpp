// SPDX-License-Identifier: Apache-2.0
#include "worker_http_forward.hpp"
#include <cx/api/worker_endpoint.hpp>

#include <algorithm>
#include <array>
#include <cctype>
#include <memory>
#include <stop_token>
#include <string>
#include <string_view>
#include <vector>

namespace cx::api {
namespace {

bool iequals(std::string_view left, std::string_view right) {
    if (left.size() != right.size()) return false;
    for (std::size_t i = 0; i < left.size(); ++i) {
        const auto a = static_cast<unsigned char>(left[i]);
        const auto b = static_cast<unsigned char>(right[i]);
        if (std::tolower(a) != std::tolower(b)) return false;
    }
    return true;
}

std::vector<std::string> connection_tokens(const cx::http::Headers& headers) {
    std::vector<std::string> result;
    for (const auto value : headers.all("Connection")) {
        std::size_t start = 0;
        while (start <= value.size()) {
            const auto comma = value.find(',', start);
            const auto end = comma == std::string_view::npos ? value.size() : comma;
            auto first = start;
            auto last = end;
            while (first < last && std::isspace(static_cast<unsigned char>(value[first]))) ++first;
            while (last > first && std::isspace(static_cast<unsigned char>(value[last - 1]))) --last;
            if (first < last) result.emplace_back(value.substr(first, last - first));
            if (comma == std::string_view::npos) break;
            start = comma + 1;
        }
    }
    return result;
}

bool hop_by_hop(std::string_view name, const std::vector<std::string>& nominated) {
    static constexpr std::string_view fixed[] = {
        "Connection", "Keep-Alive", "Proxy-Connection", "Proxy-Authenticate", "Proxy-Authorization",
        "TE", "Trailer", "Transfer-Encoding", "Upgrade", "Content-Length", "Host"
    };
    for (const auto item : fixed) if (iequals(name, item)) return true;
    for (const auto& item : nominated) if (iequals(name, item)) return true;
    return false;
}

std::expected<cx::http::Headers, cx::http::HeaderError> end_to_end_headers(const cx::http::Headers& input) {
    cx::http::Headers output;
    const auto nominated = connection_tokens(input);
    for (const auto& field : input.entries()) {
        if (hop_by_hop(field.name, nominated)) continue;
        if (auto added = output.append(field.name, field.value); !added) return std::unexpected(added.error());
    }
    return output;
}

bool valid_origin_target(std::string_view target) {
    if (target.empty() || target.front() != '/' || target.find('#') != std::string_view::npos)
        return false;
    for (const unsigned char c : target) if (c <= 0x20 || c == 0x7f) return false;
    return true;
}

struct ForwardCancellation {
    struct Notify {
        std::stop_source* destination;
        void operator()() const noexcept { destination->request_stop(); }
    };

    std::stop_source source;
    std::stop_callback<Notify> request;
    std::stop_callback<Notify> parent;

    ForwardCancellation(std::stop_token request_token, std::stop_token parent_token)
        : request(request_token, Notify{&source}), parent(parent_token, Notify{&source}) {}
};

cx::http::Response error_response(unsigned status, std::string reason) {
    cx::http::Response response;
    response.status = status;
    response.reason = std::move(reason);
    return response;
}

} // namespace

cx::http::Response forward_worker_http(const cx::net::Endpoint& endpoint,
                                       const cx::http::Request& request,
                                       cx::http::ClientOptions options) {
    if (!valid_origin_target(request.target))
        return error_response(400, "Bad Request");
    if (!is_bound_worker_endpoint(endpoint))
        return error_response(403, "Forbidden");

    std::array<char, 64> formatted{};
    const auto format = endpoint.format_into(formatted);
    if (format.required == 0 || format.required > formatted.size())
        return error_response(502, "Bad Gateway");

    std::string url_text = "http://";
    url_text.append(formatted.data(), format.written);
    url_text.append(request.target);
    if (request.headers.first("Upgrade")) return error_response(501, "Not Implemented");
    const auto text = cx::TextView::check(url_text);
    if (!text) return error_response(400, "Bad Request");
    auto url = cx::http::Url::parse(*text);
    if (!url) return error_response(400, "Bad Request");

    cx::http::Request outgoing;
    outgoing.method = request.method;
    outgoing.target = request.target;
    outgoing.version = "HTTP/1.1";
    outgoing.body = request.body;
    auto headers = end_to_end_headers(request.headers);
    if (!headers) return error_response(431, "Request Header Fields Too Large");
    outgoing.headers = std::move(*headers);
    auto cancellation = std::make_shared<ForwardCancellation>(request.cancellation, options.cancellation);
    outgoing.cancellation = options.cancellation = cancellation->source.get_token();
    options.stream_event_responses = true;

    auto result = cx::http::request(*url, std::move(outgoing), std::move(options));
    if (!result) return error_response(502, "Bad Gateway");

    auto response = std::move(*result);
    if (response.status == 101) return error_response(502, "Bad Gateway");
    auto received_headers = end_to_end_headers(response.headers);
    if (!received_headers) return error_response(502, "Bad Gateway");
    response.headers = std::move(*received_headers);
    if (response.stream) {
        auto producer = std::move(response.stream->producer);
        response.stream->producer = [producer = std::move(producer), cancellation = std::move(cancellation)]() {
            if (cancellation->source.stop_requested())
                return cx::http::ChunkResult(std::unexpected(cx::http::ProducerError{"Worker response cancelled", 0}));
            return producer();
        };
    }
    response.websocket.reset();
    return response;
}

} // namespace cx::api
