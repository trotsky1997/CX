// SPDX-License-Identifier: Apache-2.0
#include <cx/model/capnp_rpc_method_table_bridge.hpp>
#include <cx/model/capnp_dispatch.hpp>

#include <cassert>
#include <array>
#include <cstdint>
#include <limits>
#include <memory>
#include <stdexcept>
#include <stop_token>
#include <utility>

namespace {

namespace rpc = cx::model::capnp::rpc;
namespace dispatch = cx::model::capnp::interface_dispatch;

class RecordingCapability final : public rpc::Capability {
public:
    std::uint64_t last_interface = 0;
    std::uint16_t last_method = 0;
    unsigned calls = 0;

    std::expected<cx::Buffer, rpc::Error> call(
        std::uint64_t interface_id, std::uint16_t method_id,
        cx::Bytes, std::stop_token) override {
        last_interface = interface_id;
        last_method = method_id;
        ++calls;
        return cx::Buffer{};
    }
};

void test_empty_table() {
    rpc::MethodTableBridge bridge(dispatch::Table{});
    rpc::MethodTableBridge::Callback callback = [](auto, auto, auto, auto)
        -> std::expected<cx::Buffer, rpc::Error> { return cx::Buffer{}; };
    auto missing = bridge.resolve("Missing", "method");
    assert(!missing && missing.error().code == rpc::ErrorCode::unsupported_method);
    auto streaming = bridge.resolve("Missing", "method", true);
    assert(!streaming && streaming.error().code == rpc::ErrorCode::unsupported_method);
    auto unknown = bridge.bind(1, "Missing", std::uint16_t{0}, callback);
    assert(!unknown && unknown.error().code == rpc::ErrorCode::unsupported_method);
    assert(bridge.size() == 0 && !bridge.sealed());
    auto result = bridge.call(1, 0, {}, {});
    assert(!result && result.error().code == rpc::ErrorCode::unsupported_method);
    assert(bridge.sealed());
    auto closed = bridge.bind(1, "Missing", std::uint16_t{0}, callback);
    assert(!closed && closed.error().code == rpc::ErrorCode::closed);
}

// Exercise the bridge against every method in a caller-built dispatch table.
// This also permits the same tests to be used with generated schema fixtures.
void test_declared_methods(const dispatch::Table& table) {
    for (const auto& entry : table.entries()) {
        const auto& name = entry.declaring_interface;
        const auto ordinal = entry.method.ordinal;
        constexpr std::uint64_t id = 0x123456789abcdef0ULL;
        rpc::MethodTableBridge bridge(table);
        auto resolved = bridge.resolve(name, entry.method.name);
        assert(resolved && *resolved == ordinal);
        auto capability = std::make_shared<RecordingCapability>();
        std::weak_ptr<RecordingCapability> lifetime = capability;
        auto bound = bridge.bind(id, name, entry.method.name, capability);
        assert(bound && bridge.size() == 1);
        auto duplicate = bridge.bind(id, name, ordinal, capability);
        assert(!duplicate && duplicate.error().code == rpc::ErrorCode::invalid_capability);
        auto conflicting = bridge.bind(id + 1, name, ordinal, capability);
        assert(!conflicting && conflicting.error().code == rpc::ErrorCode::invalid_capability);
        auto stream = bridge.bind(id, name, ordinal, capability, true);
        assert(!stream && stream.error().code == rpc::ErrorCode::unsupported_method);
        capability.reset();
        assert(!lifetime.expired());
        auto response = bridge.call(id, ordinal, {}, {});
        assert(response);
        {
            auto retained = lifetime.lock();
            assert(retained && retained->calls == 1);
            assert(retained->last_interface == id && retained->last_method == ordinal);
        }
        auto wrong = bridge.call(id + 1, ordinal, {}, {});
        assert(!wrong && wrong.error().code == rpc::ErrorCode::unsupported_method);
        auto late = bridge.bind(id, name, ordinal, lifetime.lock());
        assert(!late && late.error().code == rpc::ErrorCode::closed);

        rpc::MethodTableBridge callbacks(table);
        unsigned calls = 0;
        auto callback = [&](std::uint64_t actual_id, std::uint16_t actual_ordinal,
                            cx::Bytes, std::stop_token)
            -> std::expected<cx::Buffer, rpc::Error> {
            assert(actual_id == id && actual_ordinal == ordinal);
            ++calls;
            return cx::Buffer{};
        };
        auto registered = callbacks.bind(id, name, ordinal, callback);
        assert(registered);
        std::stop_source stop;
        stop.request_stop();
        auto cancelled = callbacks.call(id, ordinal, {}, stop.get_token());
        assert(!cancelled && cancelled.error().code == rpc::ErrorCode::cancelled && calls == 0);
        assert(callbacks.call(id, ordinal, {}, {}) && calls == 1);

        rpc::MethodTableBridge throwing(table);
        auto throws = throwing.bind(id, name, ordinal,
            rpc::MethodTableBridge::Callback{[](auto, auto, auto, auto)
                -> std::expected<cx::Buffer, rpc::Error> {
                throw std::runtime_error("test failure");
            }});
        assert(throws);
        auto failed = throwing.call(id, ordinal, {}, {});
        assert(!failed && failed.error().code == rpc::ErrorCode::failed);
    }
}

} // namespace

int main() {
    test_empty_table();
    namespace model=cx::model::capnp::interface_model;
    model::Interface base;base.name="Base";
    model::Method ping;ping.name="ping";ping.ordinal=0;base.methods.push_back(ping);
    model::Interface child;child.name="Child";child.extends={"Base"};
    model::Method reset;reset.name="reset";reset.ordinal=0;child.methods.push_back(reset);
    model::Method read;read.name="read";read.ordinal=1;child.methods.push_back(read);
    model::Document document;document.file_id=0xcab1e00000000001ULL;document.declaration=child;
    const std::array declarations{base,child};auto table=dispatch::build(document,declarations);
    assert(table&&table->entries().size()==3);
    test_declared_methods(*table);
    rpc::MethodTableBridge bridge(*table);std::stop_source stop;
    auto registered=bridge.bind(9,"Child","read",rpc::MethodTableBridge::Callback{
        [&](auto,auto,auto,auto)->std::expected<cx::Buffer,rpc::Error>{stop.request_stop();return cx::Buffer{};}});
    assert(registered);
    auto cancelled=bridge.call(9,1,{},stop.get_token());
    assert(!cancelled&&cancelled.error().code==rpc::ErrorCode::cancelled);
}
