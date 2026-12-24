// SPDX-License-Identifier: Apache-2.0
#include <cx/model/capnp_local_rpc.hpp>

#include <cassert>
#include <memory>

namespace {
using namespace cx::model::capnp::rpc;
class Echo final : public Capability {
public:
    std::expected<cx::Buffer, Error> call(std::uint64_t, std::uint16_t,
        cx::Bytes parameters, std::stop_token) override {
        return cx::Buffer::copy(parameters);
    }
};
}

void local_rpc_lifecycle_unit() {
    CapabilityTable table(2);
    auto inserted = table.insert(std::make_shared<Echo>());
    assert(inserted);
    LocalRpcSession session(table);
    auto first = session.submit(*inserted, 7, 1, cx::Buffer::copy({}));
    assert(first && session.pending() == 1);
    assert(session.pump(1) == 1);
    auto response = session.consume(*first);
    assert(response && response->state == QuestionState::fulfilled);

    auto second = session.submit(*inserted, 7, 2, cx::Buffer::copy({}));
    assert(second);
    assert(session.cancel(*second));
    assert(session.pump() == 0);
    session.close();
    assert(session.closed());
}
