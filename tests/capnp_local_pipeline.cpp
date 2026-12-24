// SPDX-License-Identifier: Apache-2.0
#include <cx/model/capnp_local_pipeline.hpp>

#include <cstdlib>
#include <memory>
#include <stdexcept>
#include <utility>

namespace {

using namespace cx::model::capnp::rpc;

void require(bool condition) {
    if (!condition) std::abort();
}

constexpr std::uint64_t interface_id = 42;

class TestCapability final : public Capability {
public:
    unsigned calls = 0;

    std::expected<cx::Buffer, Error> call(
        std::uint64_t iface, std::uint16_t method, cx::Bytes parameters,
        std::stop_token stop) override {
        ++calls;
        if (stop.stop_requested())
            return std::unexpected(Error{ErrorCode::cancelled, "cancelled"});
        if (iface != interface_id || !parameters.empty() || method > 2)
            return std::unexpected(Error{ErrorCode::unsupported_method, "unsupported"});
        return cx::Buffer{};
    }
};

LocalPipelineCall make_call(CapabilityId capability, std::uint16_t method) {
    return {capability, interface_id, method, cx::Buffer{}};
}

void test_chain() {
    CapabilityTable table(4);
    auto first = std::make_shared<TestCapability>();
    auto second = std::make_shared<TestCapability>();
    auto a = table.insert(first);
    auto b = table.insert(second);
    require(a.has_value() && b.has_value());
    LocalRpcSession session(table);
    LocalPipeline pipeline(session, 3);
    auto root = pipeline.submit(make_call(*a, 0));
    require(root.has_value());
    unsigned callbacks = 0;
    auto child = pipeline.then(*root, [&](QuestionResult result)
        -> std::expected<LocalPipelineCall, Error> {
        require(result.state == QuestionState::fulfilled);
        auto bytes = std::move(result).take_buffer();
        require(bytes.size() == 0);
        ++callbacks;
        return make_call(*b, 1);
    });
    require(child.has_value());
    auto leaf = pipeline.then(*child, [&](QuestionResult result)
        -> std::expected<LocalPipelineCall, Error> {
        require(result.state == QuestionState::fulfilled);
        ++callbacks;
        return make_call(*a, 2);
    });
    require(leaf.has_value());
    require(!pipeline.consume(*root));
    require(!pipeline.then(*root, [](QuestionResult) -> std::expected<LocalPipelineCall, Error> {
        return std::unexpected(Error{ErrorCode::failed, "unused"});
    }));
    auto over_limit = pipeline.submit(make_call(*a, 0));
    require(!over_limit && over_limit.error().code == ErrorCode::limit);
    require(pipeline.pump(0) == 0 && first->calls == 0);
    require(pipeline.pump(1) == 1 && first->calls == 1 && callbacks == 1);
    require(pipeline.pump(1) == 1 && second->calls == 1 && callbacks == 2);
    require(pipeline.pump(1) == 1 && first->calls == 2);
    auto result = pipeline.consume(*leaf);
    require(result.has_value() && result->state == QuestionState::fulfilled);
    require(!pipeline.consume(*leaf) && pipeline.size() == 0);
    pipeline.close();
    require(!session.closed());
}

void test_cancellation() {
    CapabilityTable table(2);
    auto capability = std::make_shared<TestCapability>();
    auto id = table.insert(capability);
    require(id.has_value());
    LocalRpcSession session(table);
    LocalPipeline pipeline(session);
    auto root = pipeline.submit(make_call(*id, 0));
    require(root.has_value());
    unsigned callbacks = 0;
    auto continuation = [&](QuestionResult) -> std::expected<LocalPipelineCall, Error> {
        ++callbacks;
        return make_call(*id, 1);
    };
    auto child = pipeline.then(*root, continuation);
    require(child.has_value());
    auto leaf = pipeline.then(*child, continuation);
    require(leaf.has_value());
    require(pipeline.cancel(*root).has_value());
    require(pipeline.pump(10) == 0 && callbacks == 0 && capability->calls == 0);
    auto result = pipeline.consume(*leaf);
    require(result.has_value() && result->state == QuestionState::cancelled);
    require(pipeline.size() == 0 && session.pending() == 0);

    root = pipeline.submit(make_call(*id, 0));
    require(root.has_value());
    child = pipeline.then(*root, continuation);
    require(child.has_value());
    require(pipeline.cancel(*child).has_value());
    result = pipeline.consume(*child);
    require(result.has_value() && result->state == QuestionState::cancelled);
    require(pipeline.pump(1) == 1 && callbacks == 0);
    result = pipeline.consume(*root);
    require(result.has_value() && result->state == QuestionState::fulfilled);
}

void test_failure_and_close() {
    CapabilityTable table(2);
    auto capability = std::make_shared<TestCapability>();
    auto id = table.insert(capability);
    require(id.has_value());
    LocalRpcSession session(table);
    {
        LocalPipeline pipeline(session);
        unsigned callbacks = 0;
        auto root = pipeline.submit(make_call(*id, 9));
        require(root.has_value());
        auto child = pipeline.then(*root, [&](QuestionResult)
            -> std::expected<LocalPipelineCall, Error> {
            ++callbacks;
            return make_call(*id, 1);
        });
        require(child.has_value());
        require(pipeline.pump(5) == 1 && callbacks == 0);
        auto result = pipeline.consume(*child);
        require(result.has_value() && result->state == QuestionState::rejected);

        root = pipeline.submit(make_call(*id, 0));
        require(root.has_value());
        child = pipeline.then(*root, [](QuestionResult)
            -> std::expected<LocalPipelineCall, Error> {
            throw std::runtime_error("continuation failed");
        });
        require(child.has_value());
        require(pipeline.pump(5) == 1);
        result = pipeline.consume(*child);
        require(result.has_value() && result->state == QuestionState::rejected);

        root = pipeline.submit(make_call(*id, 0));
        require(root.has_value());
        child = pipeline.then(*root, [](QuestionResult)
            -> std::expected<LocalPipelineCall, Error> {
            return std::unexpected(Error{ErrorCode::failed, "unused"});
        });
        require(child.has_value());
        pipeline.close();
        require(pipeline.closed() && pipeline.size() == 0 && session.pending() == 0);
        require(!pipeline.submit(make_call(*id, 0)));
        pipeline.close();
    }
    require(!session.closed());
    require(table.release(*id).has_value());
    require(!table.resolve(*id));
}

} // namespace

int main() {
    test_chain();
    test_cancellation();
    test_failure_and_close();
}
