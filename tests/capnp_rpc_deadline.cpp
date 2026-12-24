// SPDX-License-Identifier: Apache-2.0
#include <cx/model/capnp_rpc_deadline.hpp>

#include <cassert>
#include <chrono>
#include <memory>
#include <stop_token>
#include <utility>
#include <vector>

namespace {
using namespace cx::model::capnp::rpc;

constexpr std::uint64_t test_interface = 0x4358525043444c31ULL;
constexpr std::uint16_t test_method = 1;

class LocalEcho final : public Capability {
public:
    std::expected<::cx::Buffer, Error> call(
        std::uint64_t interface_id, std::uint16_t method_id,
        ::cx::Bytes parameters, std::stop_token stop) override {
        if (stop.stop_requested()) {
            return std::unexpected(Error{ErrorCode::cancelled, "Call stopped"});
        }
        if (interface_id != test_interface || method_id != test_method) {
            return std::unexpected(Error{ErrorCode::unsupported_method, "Unknown method"});
        }
        if (!parameters.empty()) {
            return std::unexpected(Error{ErrorCode::failed, "Expected empty request"});
        }
        return ::cx::Buffer{};
    }
};

} // namespace

int main() {
    CapabilityTable table(1);
    auto inserted = table.insert(std::make_shared<LocalEcho>());
    assert(inserted);
    LocalRpcSession session(table);

    std::vector<LocalRpcRequest> requests;
    requests.push_back(LocalRpcRequest{*inserted, test_interface, test_method, ::cx::Buffer{}});
    requests.push_back(LocalRpcRequest{*inserted, test_interface, test_method, ::cx::Buffer{}});

    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(1);
    auto outcomes = collect_local_rpc(session, requests, deadline, {}, 1);
    assert(outcomes.size() == 2);
    assert(outcomes[0].has_value());
    assert(outcomes[1].has_value());
    assert(outcomes[0]->empty());
    assert(outcomes[1]->empty());

    std::stop_source stopped;
    stopped.request_stop();
    std::vector<LocalRpcRequest> stopped_requests;
    stopped_requests.push_back(LocalRpcRequest{*inserted, test_interface, test_method, ::cx::Buffer{}});
    auto stopped_outcomes = collect_local_rpc(session, stopped_requests,
        std::chrono::steady_clock::now() + std::chrono::seconds(1), stopped.get_token());
    assert(stopped_outcomes.size() == 1);
    assert(!stopped_outcomes[0]);
    assert(stopped_outcomes[0].error().code == ErrorCode::cancelled);

    return 0;
}
