// SPDX-License-Identifier: Apache-2.0
#include <cx/model/capnp_rpc_standard_dispatch.hpp>
#include <cx/model/capnp_rpc_standard_local_session.hpp>
#include <array>
#include <cassert>
#include <cstddef>
#include <memory>
#include <vector>

namespace capnp = cx::model::capnp;
namespace bind = capnp::binding_impl;
namespace rpc = capnp::rpc;
namespace standard = rpc::standard;

namespace {
struct Number {
    std::uint32_t value = 0;
    static constexpr auto cx_capnp() {
        return bind::wire_schema(capnp::impl::StructLayout{1, 0},
            bind::scalar_field<&Number::value>(0, 0, cx::model::field<&Number::value>("value")));
    }
};

class Increment final : public rpc::Capability {
public:
    unsigned calls = 0;
    std::expected<cx::Buffer, rpc::Error> call(std::uint64_t interface_id, std::uint16_t method,
            cx::Bytes parameters, std::stop_token) override {
        if (interface_id != 7 || method != 1)
            return std::unexpected(rpc::Error{rpc::ErrorCode::unsupported_method, "Unknown method"});
        auto number = bind::decode_model<Number>(parameters);
        if (!number) return std::unexpected(rpc::Error{rpc::ErrorCode::failed, "Invalid request"});
        ++calls;
        auto encoded = bind::encode_model(Number{number->value + 1});
        if (!encoded) return std::unexpected(rpc::Error{rpc::ErrorCode::failed, "Encoding failed"});
        return std::move(*encoded);
    }
};

class Factory final : public standard::ExportingCapability {
    rpc::CapabilityId child_;
public:
    explicit Factory(rpc::CapabilityId child) : child_(child) {}
    std::expected<standard::ExportedCallResult, rpc::Error> call_exported(
            std::uint64_t interface_id, std::uint16_t method, cx::Bytes, std::stop_token) override {
        if (interface_id != 8 || method != 1)
            return std::unexpected(rpc::Error{rpc::ErrorCode::unsupported_method, "Unknown method"});
        capnp::impl::Builder builder;
        auto root=builder.root().init_struct({1,1});
        if(!root || !root->set_scalar<std::uint32_t>(0,42))
            return std::unexpected(rpc::Error{rpc::ErrorCode::failed,"Result struct encoding failed"});
        auto field=root->pointer(0);
        if(!field || !field->set_capability_index(0))
            return std::unexpected(rpc::Error{rpc::ErrorCode::failed,"Result capability encoding failed"});
        auto encoded=builder.finish();
        if(!encoded) return std::unexpected(rpc::Error{rpc::ErrorCode::failed,"Encoding failed"});
        standard::ExportedCallResult result;
        result.content = std::move(*encoded);
        result.capabilities.push_back(child_);
        return result;
    }
};

standard::Payload number_payload(std::uint32_t value) {
    auto encoded = bind::encode_model(Number{value});
    assert(encoded);
    standard::Payload result;
    result.content = std::move(*encoded);
    return result;
}

standard::Call factory_call(std::uint32_t question, bool no_pipeline = false) {
    standard::Call call;
    call.question = question;
    call.target = {standard::TargetKind::promised_answer, 1, {}};
    call.interface_id = 8;
    call.method_id = 1;
    call.no_promise_pipelining = no_pipeline;
    return call;
}

standard::Call child_call(std::uint32_t question, std::uint32_t parent,
                          std::vector<std::uint16_t> path) {
    standard::Call call;
    call.question = question;
    call.target = {standard::TargetKind::promised_answer, parent, std::move(path)};
    call.interface_id = 7;
    call.method_id = 1;
    call.parameters = number_payload(41);
    return call;
}

void promised_answers() {
    rpc::CapabilityTable table(8);
    auto child = std::make_shared<Increment>();
    auto child_id = table.insert(child);
    assert(child_id);
    auto factory_id = table.insert(std::make_shared<Factory>(*child_id));
    assert(factory_id);
    std::vector<cx::Buffer> outgoing;
    standard::StandardServer server(table, *factory_id, [&](const standard::Message& message) {
        auto bytes = standard::encode_message(message);
        if (!bytes) return false;
        outgoing.push_back(std::move(*bytes));
        return true;
    });
    auto receive = [&](standard::Message message) {
        auto result = server.receive(message);
        assert(result);
    };
    auto take_return = [&](std::uint32_t question) {
        assert(outgoing.size() == 1);
        auto message = standard::decode_message(outgoing.front().bytes());
        assert(message && std::holds_alternative<standard::Return>(*message));
        auto result = std::move(std::get<standard::Return>(*message));
        assert(result.answer == question);
        outgoing.clear();
        return result;
    };

    receive(standard::Bootstrap{1});
    assert(take_return(1).kind == standard::ReturnKind::results);
    receive(factory_call(2));
    auto parent = take_return(2);
    assert(parent.kind == standard::ReturnKind::results);
    assert(parent.results.capabilities.size() == 1);
    const std::vector<std::uint16_t> path{0};
    auto selected = standard::select_result_capability(parent.results, path);
    assert(selected && selected->descriptor_index == 0);

    // The parent remains outstanding while the child call is dispatched.
    receive(child_call(3, 2, path));
    auto result = take_return(3);
    assert(result.kind == standard::ReturnKind::results);
    auto number = bind::decode_model<Number>(result.results.content.bytes());
    assert(number && number->value == 42 && child->calls == 1);

    receive(child_call(4, 2, {1}));
    assert(take_return(4).kind == standard::ReturnKind::exception);
    receive(child_call(5, 2, {0, 0}));
    assert(take_return(5).kind == standard::ReturnKind::exception);
    assert(child->calls == 1);

    receive(standard::Finish{2, true});
    receive(child_call(6, 2, path));
    assert(take_return(6).kind == standard::ReturnKind::exception);
    assert(child->calls == 1);

    receive(factory_call(7, true));
    assert(take_return(7).kind == standard::ReturnKind::results);
    receive(child_call(8, 7, path));
    assert(take_return(8).kind == standard::ReturnKind::exception);
    assert(child->calls == 1);

    for (auto question : {3u, 4u, 5u, 6u, 7u, 8u, 1u})
        receive(standard::Finish{question, true});
    assert(server.pending() == 0 && server.exports() == 0);
    server.close();
    assert(server.closed());
    assert(table.resolve(*child_id) && table.resolve(*factory_id));
}
void local_promised_answers() {
    rpc::CapabilityTable table(8);
    auto child=std::make_shared<Increment>();
    auto child_id=table.insert(child);
    assert(child_id);
    auto factory=table.insert(std::make_shared<Factory>(*child_id));
    assert(factory);
    standard::StandardLocalSession session(table,*factory);
    auto& client=session.client();
    assert(client.bootstrap() && session.pump(16));
    assert(client.state()==standard::StandardClient::State::ready);
    auto parent=client.submit(8,1,number_payload(0));
    assert(parent);
    const std::array<std::uint16_t,1> path{0};
    auto child_call=client.submit_pipelined(*parent,path,7,1,number_payload(41));
    assert(child_call);
    const auto pending=client.consume(*child_call);
    assert(!pending && pending.error().code==standard::ClientErrorCode::not_ready);
    assert(session.pump(32));
    auto answer=client.consume(*child_call);
    assert(answer);
    auto number=bind::decode_model<Number>(answer->content.bytes());
    assert(number && number->value==42 && child->calls==1);
    auto factory_result=client.consume(*parent);
    assert(factory_result && factory_result->capabilities.size()==1);
    assert(client.release(factory_result->capabilities.front().id));
    assert(session.pump(32));
    assert(!client.submit_pipelined(*parent,path,7,1,number_payload(0)));
    session.close();
    assert(table.resolve(*child_id) && table.resolve(*factory));
}
}

int main() {
    promised_answers();
    local_promised_answers();
}
