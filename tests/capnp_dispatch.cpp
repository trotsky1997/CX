// SPDX-License-Identifier: Apache-2.0
#include <cx/model/capnp_dispatch.hpp>

#include <cassert>
#include <memory>
#include <stop_token>
#include <string_view>
#include <unordered_map>

using namespace cx::model::capnp::rpc;

namespace {
constexpr std::uint64_t interface_id = 0x1122334455667788ULL;
constexpr std::uint16_t echo_method = 7;
constexpr CapabilityId known_id{3, 1};
constexpr CapabilityId missing_id{9, 1};

Error make_error(ErrorCode code, const char* message) { return Error{code, message}; }

class Echo final : public Capability {
public:
    std::expected<cx::Buffer, Error> call(std::uint64_t interface,
        std::uint16_t method, cx::Bytes request, std::stop_token stop) override {
        if (stop.stop_requested())
            return std::unexpected(make_error(ErrorCode::cancelled, "cancelled"));
        if (interface != interface_id || method != echo_method)
            return std::unexpected(make_error(ErrorCode::unsupported_method, "unsupported method"));
        auto response = cx::Buffer::copy(request);
        for (auto& byte : response.bytes())
            byte = static_cast<std::byte>(std::to_integer<unsigned char>(byte) ^ 0x20U);
        return response;
    }
};

class LocalTable final : public CapabilityTable {
    std::unordered_map<std::uint32_t, std::shared_ptr<Capability>> entries_;
public:
    LocalTable() { entries_.emplace(known_id.slot, std::make_shared<Echo>()); }
    std::expected<std::shared_ptr<Capability>, Error> resolve(CapabilityId id) override {
        auto it = entries_.find(id.slot);
        if (it == entries_.end() || id.generation != 1)
            return std::unexpected(make_error(ErrorCode::invalid_capability, "unknown capability"));
        return it->second;
    }
};
}

int main() {
    LocalTable table;
    LocalDispatcher dispatcher(table, {.max_request_bytes = 4, .max_response_bytes = 4});
    const std::byte input[] = {std::byte{'a'}, std::byte{'b'}};
    auto result = dispatcher.dispatch(known_id, interface_id, echo_method, input);
    assert(result && result->size() == 2);
    assert(std::to_integer<char>(result->bytes()[0]) == 'A');
    assert(std::to_integer<char>(result->bytes()[1]) == 'B');

    auto unknown = dispatcher.dispatch(missing_id, interface_id, echo_method, input);
    assert(!unknown && unknown.error().code == ErrorCode::invalid_capability);

    auto rejected = dispatcher.dispatch(known_id, interface_id, 99, input);
    assert(!rejected && rejected.error().code == ErrorCode::unsupported_method);

    std::stop_source cancelled;
    cancelled.request_stop();
    auto stopped = dispatcher.dispatch(known_id, interface_id, echo_method, input, cancelled.get_token());
    assert(!stopped && stopped.error().code == ErrorCode::cancelled);

    const std::byte oversized[] = {std::byte{1}, std::byte{2}, std::byte{3}, std::byte{4}, std::byte{5}};
    auto too_large = dispatcher.dispatch(known_id, interface_id, echo_method, oversized);
    assert(!too_large && too_large.error().code == ErrorCode::limit);
}
