// SPDX-License-Identifier: Apache-2.0
#include <cx/model/capnp_local_pipeline.hpp>
#include <cx/model/capnp.hpp>
#include <iostream>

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

namespace wire=cx::model::capnp;
cx::Buffer encode(std::uint64_t value) {
    wire::Builder builder;
    auto root=builder.root().init_struct({1,0});
    require(bool(root)&&bool(root->set_scalar<std::uint64_t>(0,value)));
    auto result=builder.finish(); require(bool(result)); return std::move(*result);
}
std::uint64_t decode(cx::Bytes bytes) {
    auto reader=wire::Reader::parse(bytes); require(bool(reader));
    auto root=reader->root().as_struct(); require(bool(root));
    return root->scalar<std::uint64_t>(0).value();
}
class NativeIncrement final : public Capability {
public:
    unsigned calls=0;
    std::expected<cx::Buffer, Error> call(std::uint64_t iface,std::uint16_t method,cx::Bytes parameters,
        std::stop_token) override {
        require(iface==interface_id&&method==1);
        ++calls;
        return encode(decode(parameters)+1);
    }
};
void test_native_owning_chain_with_parallel_root() {
    CapabilityTable table(2);
    auto increment=std::make_shared<NativeIncrement>(); auto id=table.insert(increment); require(bool(id));
    LocalRpcSession session(table);
    LocalPipeline pipeline(session,4);
    auto root=pipeline.submit(LocalPipelineCall{*id,interface_id,1,encode(10)});
    auto parallel=pipeline.submit(LocalPipelineCall{*id,interface_id,1,encode(100)});
    require(root&&parallel);
    unsigned callbacks=0;
    auto follow=[&](QuestionResult result)->std::expected<LocalPipelineCall,Error>{
        require(result.state==QuestionState::fulfilled);
        auto parent=std::move(result).take_buffer();
        const auto value=decode(parent.bytes());
        require(value==11+callbacks); ++callbacks;
        return LocalPipelineCall{*id,interface_id,1,std::move(parent)};
    };
    auto child=pipeline.then(*root,follow); require(bool(child));
    auto leaf=pipeline.then(*child,follow); require(bool(leaf));
    auto full=pipeline.submit(LocalPipelineCall{*id,interface_id,1,encode(999)});
    require(!full&&full.error().code==ErrorCode::limit);
    require(!pipeline.consume(*root));
    require(pipeline.pump(1)==1&&increment->calls==1&&callbacks==1);
    // A parallel active root is still pending; consuming it prematurely cannot
    // publish a rejection or lose its question while pumping another root.
    require(!pipeline.consume(*parallel)&&session.pending()==2);
    require(pipeline.pump(1)==1&&increment->calls==2);
    auto parallel_reply=pipeline.consume(*parallel); require(parallel_reply&&parallel_reply->state==QuestionState::fulfilled);
    auto parallel_owned=std::move(*parallel_reply).take_buffer();
    require(decode(parallel_owned.bytes())==101&&!pipeline.consume(*parallel));
    require(pipeline.pump(1)==1&&increment->calls==3&&callbacks==2);
    require(pipeline.pump(1)==1&&increment->calls==4);
    auto reply=pipeline.consume(*leaf); require(reply&&reply->state==QuestionState::fulfilled);
    auto owned=std::move(*reply).take_buffer(); require(decode(owned.bytes())==13);
    require(!pipeline.consume(*leaf)&&!pipeline.consume(*root)&&pipeline.size()==0&&session.pending()==0);
    auto cancelled=pipeline.submit(LocalPipelineCall{*id,interface_id,1,encode(20)}); require(bool(cancelled));
    auto follower=pipeline.then(*cancelled,follow);require(bool(follower));
    require(bool(pipeline.cancel(*cancelled))&&pipeline.pump(10)==0&&increment->calls==4&&callbacks==2);
    auto c=pipeline.consume(*follower);require(c&&c->state==QuestionState::cancelled);
    require(pipeline.size()==0&&session.pending()==0);
    std::cout<<"PASS local owning pipeline with interleaved root\n"
             <<"Observed dispatch="<<increment->calls<<" callbacks="<<callbacks
             <<" chain_final="<<decode(owned.bytes())<<" independent_final="<<decode(parallel_owned.bytes())
             <<" queue_limit=1 cancelled_chain=1 remaining_jobs="<<pipeline.size()<<" pending="<<session.pending()<<"\n";
}
} // namespace

int main() {
    test_chain();
    test_cancellation();
    test_failure_and_close();
    test_native_owning_chain_with_parallel_root();
}
