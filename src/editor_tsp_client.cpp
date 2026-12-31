// SPDX-License-Identifier: Apache-2.0
#include "editor_tsp_client.hpp"
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <ostream>
#include <stdexcept>
#include <string>
#include <utility>

namespace cx::editor {
namespace {

bool has_id(const Json& value) {
    return value.is_object() && value.contains("id");
}

std::optional<std::uint64_t> snapshot_value(const Json& value) {
    if (value.is_number_unsigned()) return value.get<std::uint64_t>();
    if (value.is_number_integer()) {
        const auto number = value.get<std::int64_t>();
        if (number >= 0) return static_cast<std::uint64_t>(number);
    }
    if (value.is_object()) {
        for (const char* key : {"snapshot", "snapshotId", "version"}) {
            auto it = value.find(key);
            if (it != value.end()) {
                auto found = snapshot_value(*it);
                if (found) return found;
            }
        }
    }
    return std::nullopt;
}

bool method_is(const Json& message, const char* method) {
    const auto it = message.find("method");
    return it != message.end() && it->is_string() && it->get<string>() == method;
}

} // namespace

TypeClient::TypeClient(std::istream& input, std::ostream& output)
    : TypeClient(input, output, Options{}) {}

TypeClient::TypeClient(std::istream& input, std::ostream& output, Options options)
    : input_(&input), output_(&output), options_(std::move(options)) {
    if (options_.max_skipped_messages == 0)
        throw std::invalid_argument("max_skipped_messages must be positive");
}

Json TypeClient::request(const string& method, const Json& params) {
    if (next_id_ == std::numeric_limits<std::uint64_t>::max())
        throw std::overflow_error("editor TSP request id space exhausted");
    const std::uint64_t id = next_id_++;
    Json message = {{"jsonrpc", "2.0"}, {"id", id}, {"method", method}, {"params", params}};
    write_message(*output_, message, options_.wire);
    if (!*output_) throw std::runtime_error("failed to write editor protocol request");

    std::size_t skipped = 0;
    for (;;) {
        auto incoming = read_message(*input_, options_.wire);
        if (!incoming) throw std::runtime_error("editor protocol stream closed before response");
        const Json& response = *incoming;
        if (method_is(response, "$/snapshotChanged")) {
            const Json* p = response.contains("params") ? &response["params"] : nullptr;
            snapshot_ = p ? snapshot_value(*p) : std::nullopt;
            throw StaleSnapshot("editor snapshot changed while request was in flight", true, snapshot_);
        }
        if (has_id(response)) {
            const Json& response_id = response["id"];
            if (response_id != Json(id)) {
                throw std::runtime_error("received a response for a different editor protocol request id");
            }
            if (response.contains("error")) {
                const Json& error = response["error"];
                if (!error.is_object() || !error.contains("code") || !error["code"].is_number_integer())
                    throw std::runtime_error("editor protocol returned a malformed RPC error");
                const int code = error["code"].get<int>();
                const string message_text = error.value("message", string("editor protocol request failed"));
                Json data = error.value("data", Json(nullptr));
                if (code == -32802) {
                    snapshot_ = snapshot_value(data);
                    throw StaleSnapshot(message_text, false, snapshot_);
                }
                throw RpcFault(code, message_text, std::move(data));
            }
            if (!response.contains("result"))
                throw std::runtime_error("editor protocol response has neither result nor error");
            Json result = response["result"];
            if (method == "tsp/getSnapshot" || method == "tsp/negotiate") {
                if (auto seen = snapshot_value(result)) snapshot_ = seen;
            }
            return result;
        }
        if (response.contains("method") && response["method"].is_string()) {
            notification(response["method"].get<string>(), response.value("params", Json::object()));
            if (++skipped > options_.max_skipped_messages)
                throw std::runtime_error("too many notifications while waiting for editor protocol response");
            continue;
        }
        throw std::runtime_error("received malformed editor protocol message");
    }
}

void TypeClient::notification(const string& method, const Json& params) {
    if (method == "$/snapshotChanged") snapshot_ = snapshot_value(params);
    notifications_.push_back(Notification{method, params});
}

std::optional<TypeClient::Notification> TypeClient::take_notification() {
    if (notification_head_ == notifications_.size()) {
        notifications_.clear();
        notification_head_ = 0;
        return std::nullopt;
    }
    Notification result = std::move(notifications_[notification_head_++]);
    if (notification_head_ == notifications_.size()) {
        notifications_.clear();
        notification_head_ = 0;
    }
    return result;
}

Json TypeClient::initialize(const Json& params) { return request("initialize", params); }
void TypeClient::initialized(const Json& params) {
    Json message = {{"jsonrpc", "2.0"}, {"method", "initialized"}, {"params", params}};
    write_message(*output_, message, options_.wire);
    if (!*output_) throw std::runtime_error("failed to write editor initialized notification");
}
Json TypeClient::negotiate(const Json& params) { return request("tsp/negotiate", params); }
Json TypeClient::get_snapshot(const Json& params) { return request("tsp/getSnapshot", params); }
Json TypeClient::computed(const Json& params) { return request("tsp/computed", params); }
Json TypeClient::declared(const Json& params) { return request("tsp/declared", params); }
Json TypeClient::expected(const Json& params) { return request("tsp/expected", params); }
Json TypeClient::search_paths(const Json& params) { return request("tsp/searchPaths", params); }
Json TypeClient::import_query(const Json& params) { return request("tsp/importQuery", params); }

} // namespace cx::editor
