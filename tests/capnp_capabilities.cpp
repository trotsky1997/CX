// SPDX-License-Identifier: Apache-2.0
#include <cx/model/capnp_capabilities.hpp>

#include <cassert>
#include <memory>
#include <stop_token>
#include <string>

namespace {
using namespace cx::model::capnp::rpc;

class LocalEcho final : public Capability {
public:
    std::expected<::cx::Buffer, Error> call(
        std::uint64_t interface_id, std::uint16_t method_id,
        ::cx::Bytes parameters, std::stop_token stop) override {
        if (stop.stop_requested())
            return std::unexpected(Error{ErrorCode::cancelled, "Call cancelled"});
        if (interface_id != 42 || method_id != 7)
            return std::unexpected(Error{ErrorCode::unsupported_method, "Unknown local method"});
        return ::cx::Buffer(parameters.begin(), parameters.end());
    }
};

void lifecycle_and_reuse() {
    CapabilityTable table(1);
    auto local = std::make_shared<LocalEcho>();
    auto id = table.insert(local);
    assert(id);
    assert(table.retain(*id));
    assert(table.release(*id));
    assert(table.resolve(*id));
    assert(table.release(*id));
    assert(!table.resolve(*id));

    auto replacement = table.insert(std::make_shared<LocalEcho>());
    assert(replacement);
    assert(replacement->slot == id->slot);
    assert(replacement->generation != id->generation);
    assert(!table.resolve(*id));
}

void limit_close_and_local_call() {
    CapabilityTable table(1);
    auto id = table.insert(std::make_shared<LocalEcho>());
    assert(id);
    auto full = table.insert(std::make_shared<LocalEcho>());
    assert(!full && full.error().code == ErrorCode::limit);

    const std::string input = "local";
    auto capability = table.resolve(*id);
    assert(capability);
    auto result = (*capability)->call(42, 7,
        ::cx::Bytes(reinterpret_cast<const std::byte*>(input.data()), input.size()), {});
    assert(result);
    assert(result->size() == input.size());
    for (std::size_t i = 0; i < input.size(); ++i)
        assert(std::to_integer<char>((*result)[i]) == input[i]);

    table.close();
    assert(table.closed());
    assert(!table.resolve(*id));
    assert(!table.insert(std::make_shared<LocalEcho>()));
}
} // namespace

int main() {
    lifecycle_and_reuse();
    limit_close_and_local_call();
}
