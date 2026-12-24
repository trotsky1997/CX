// SPDX-License-Identifier: Apache-2.0
#include <cx/api/idempotency.hpp>

#include <algorithm>
#include <map>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string_view>
#include <utility>
#include <vector>

namespace cx::api {
namespace {

using Clock = std::chrono::steady_clock;
using HeaderList = std::vector<std::pair<std::string, std::string>>;

char lower_ascii(char c) {
    return c >= 'A' && c <= 'Z' ? static_cast<char>(c + ('a' - 'A')) : c;
}

std::string lower_name(std::string_view name) {
    std::string result(name);
    for (char& c : result) c = lower_ascii(c);
    return result;
}

bool matches(const cx::http::Request& request, const IdempotencyOptions& options) {
    if (request.method != "POST" && request.method != "PUT" &&
        request.method != "PATCH" && request.method != "DELETE") return false;
    const auto path = std::string_view(request.target).substr(0, request.target.find('?'));
    for (const auto& prefix : options.prefixes) {
        if (prefix == "/") {
            if (path.starts_with('/')) return true;
        } else if (path == prefix ||
                   (path.starts_with(prefix) && path.size() > prefix.size() &&
                    path[prefix.size()] == '/')) return true;
    }
    return false;
}

bool valid_key(std::string_view key, std::size_t limit) {
    if (key.empty() || key.size() > limit) return false;
    for (unsigned char c : key) {
        if (c < 0x21 || c > 0x7e || c == ',') return false;
    }
    return true;
}

cx::http::Response failure(unsigned status, std::string reason) {
    cx::http::Response response;
    response.status = status;
    response.reason = std::move(reason);
    return response;
}

bool consume(std::size_t& remaining, std::size_t count) {
    if (count > remaining) return false;
    remaining -= count;
    return true;
}

struct Content {
    std::string method;
    std::string target;
    HeaderList headers;
    std::vector<std::byte> body;
    bool operator==(const Content&) const = default;
};

// Account for each stored header separately, including empty headers, so the
// byte limit also bounds the number of allocations and header records.
bool request_fits(const cx::http::Request& request, std::size_t limit) {
    if (!consume(limit, request.method.size()) || !consume(limit, request.target.size()) ||
        !consume(limit, request.body.size())) return false;
    for (const auto& header : request.headers.entries()) {
        if (!consume(limit, sizeof(HeaderList::value_type)) ||
            !consume(limit, header.name.size()) || !consume(limit, header.value.size())) return false;
    }
    return true;
}

Content capture(const cx::http::Request& request) {
    Content content{request.method, request.target, {}, request.body};
    for (const auto& header : request.headers.entries())
        content.headers.emplace_back(lower_name(header.name), header.value);
    // Preserve the order of repeated fields with the same name.
    std::stable_sort(content.headers.begin(), content.headers.end(),
        [](const auto& a, const auto& b) { return a.first < b.first; });
    return content;
}

// Completion objects can own one-shot work. Only accept a demonstrably empty
// completion, since copying a response does not make that work replayable.
template<class Completion>
bool empty_completion(const Completion& completion) {
    if constexpr (requires { completion.empty(); }) return completion.empty();
    else if constexpr (requires { completion.has_value(); }) return !completion.has_value();
    else if constexpr (requires { static_cast<bool>(completion); })
        return !static_cast<bool>(completion);
    else return false;
}

bool replayable(const cx::http::Response& response, std::size_t limit) {
    if (response.stream || response.websocket || !empty_completion(response.completion)) return false;
    if (!consume(limit, response.reason.size()) || !consume(limit, response.version.size()) ||
        !consume(limit, response.body.size())) return false;
    for (const auto& header : response.headers.entries()) {
        if (!consume(limit, sizeof(HeaderList::value_type)) ||
            !consume(limit, header.name.size()) || !consume(limit, header.value.size())) return false;
    }
    return true;
}

struct Entry {
    Content content;
    std::optional<cx::http::Response> response;
    Clock::time_point completed{};
};

struct State {
    explicit State(IdempotencyOptions opts) : options(std::move(opts)) {}
    IdempotencyOptions options;
    std::mutex mutex;
    std::map<std::string, Entry> entries;

    void expire(Clock::time_point now) {
        for (auto it = entries.begin(); it != entries.end();) {
            if (it->second.response && now - it->second.completed >= options.ttl)
                it = entries.erase(it);
            else ++it;
        }
    }
};

} // namespace

cx::http::Middleware idempotency(IdempotencyOptions options) {
    if (options.prefixes.empty() || !options.max_entries || !options.max_key_bytes ||
        !options.max_request_bytes || !options.max_response_bytes || options.ttl <= Clock::duration::zero())
        throw std::invalid_argument("invalid idempotency limits or prefixes");
    for (auto& prefix : options.prefixes) {
        if (prefix.empty() || prefix.front() != '/' || prefix.find_first_of("?#") != std::string::npos)
            throw std::invalid_argument("invalid idempotency prefix");
        while (prefix.size() > 1 && prefix.back() == '/') prefix.pop_back();
    }
    auto state = std::make_shared<State>(std::move(options));
    return [state](const cx::http::Request& request, const cx::http::Handler& next) -> cx::http::Response {
        if (!matches(request, state->options)) return next(request);
        std::optional<std::string> key;
        for (const auto& header : request.headers.entries()) {
            if (lower_name(header.name) != "idempotency-key") continue;
            if (key || !valid_key(header.value, state->options.max_key_bytes))
                return failure(400, "Bad Request");
            key = header.value;
        }
        if (!key) return next(request);
        if (!request_fits(request, state->options.max_request_bytes))
            return failure(503, "Service Unavailable");
        auto content = capture(request);
        {
            std::lock_guard lock(state->mutex);
            state->expire(Clock::now());
            auto found = state->entries.find(*key);
            if (found != state->entries.end()) {
                if (!(found->second.content == content) || !found->second.response)
                    return failure(409, "Conflict");
                return *found->second.response;
            }
            if (state->entries.size() >= state->options.max_entries)
                return failure(503, "Service Unavailable");
            state->entries.emplace(*key, Entry{std::move(content), std::nullopt, {}});
        }
        try {
            auto response = next(request);
            std::lock_guard lock(state->mutex);
            auto found = state->entries.find(*key);
            if (replayable(response, state->options.max_response_bytes)) {
                found->second.response = response;
                found->second.completed = Clock::now();
            } else {
                state->entries.erase(found);
            }
            return response;
        } catch (...) {
            std::lock_guard lock(state->mutex);
            state->entries.erase(*key);
            throw;
        }
    };
}

} // namespace cx::api
