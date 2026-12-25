// SPDX-License-Identifier: Apache-2.0
#include <cx/model/capnp_rpc_standard_client.hpp>
#include <cx/model/capnp_rpc_standard_dispatch.hpp>
#include <cassert>
#include <deque>
#include <memory>
#include <iostream>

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
    int calls = 0;
    std::expected<cx::Buffer, rpc::Error> call(std::uint64_t interface_id, std::uint16_t method,
            cx::Bytes parameters, std::stop_token) override {
        if (interface_id != 7 || method != 1)
            return std::unexpected(rpc::Error{rpc::ErrorCode::unsupported_method, "Unknown method"});
        auto number = bind::decode_model<Number>(parameters);
        if (!number) return std::unexpected(rpc::Error{rpc::ErrorCode::failed, "Invalid request"});
        ++calls;
        auto response = bind::encode_model(Number{number->value + 1});
        if (!response) return std::unexpected(rpc::Error{rpc::ErrorCode::failed, "Encoding failed"});
        return std::move(*response);
    }
};
class Factory final : public standard::ExportingCapability {
    rpc::CapabilityId child_;
public:
    unsigned calls=0;
    explicit Factory(rpc::CapabilityId child):child_(child){}
    std::expected<standard::ExportedCallResult,rpc::Error> call_exported(
        std::uint64_t interface_id,std::uint16_t method,cx::Bytes parameters,std::stop_token) override {
        if(interface_id!=8||method!=1||!bind::decode_model<Number>(parameters))
            return std::unexpected(rpc::Error{rpc::ErrorCode::unsupported_method,"Unknown factory method"});
        ++calls;
        standard::ExportedCallResult result;
        result.root_capability=true;
        result.capabilities.push_back(child_);
        return result;
    }
};
using Queue = std::deque<cx::Buffer>;
bool enqueue(Queue& queue, const standard::Message& message) {
    auto bytes = standard::encode_message(message);
    if (!bytes) return false;
    queue.push_back(std::move(*bytes));
    return true;
}
template<class Peer>
void drain(Queue& queue, Peer& peer) {
    while (!queue.empty()) {
        auto bytes = std::move(queue.front());
        queue.pop_front();
        auto message = standard::decode_message(bytes.bytes());
        assert(message);
        auto received = peer.receive(std::move(*message));
        assert(received);
    }
}
standard::Payload number_payload(std::uint32_t value) {
    auto bytes = bind::encode_model(Number{value});
    assert(bytes);
    standard::Payload payload;
    payload.content = std::move(*bytes);
    return payload;
}

void typed_calls() {
    rpc::CapabilityTable table(4);
    auto capability = std::make_shared<Increment>();
    auto registered = table.insert(capability);
    assert(registered);
    Queue client_to_server, server_to_client;
    standard::StandardServer server(table, *registered,
        [&](const auto& message) { return enqueue(server_to_client, message); });
    standard::StandardClient client(
        [&](const auto& message) { return enqueue(client_to_server, message); });

    assert(client.bootstrap());
    drain(client_to_server, server);
    assert(server.pending() == 1 && server.exports() == 1);
    drain(server_to_client, client);
    drain(client_to_server, server);
    assert(server.pending() == 0 && server.exports() == 1);

    auto question = client.submit(7, 1, number_payload(41));
    assert(question);
    drain(client_to_server, server);
    drain(server_to_client, client);
    auto answer = client.consume(*question);
    assert(answer);
    auto number = bind::decode_model<Number>(answer->content.bytes());
    assert(number && number->value == 42 && capability->calls == 1);
    drain(client_to_server, server);

    auto wrong = client.submit(7, 2, number_payload(1));
    assert(wrong);
    drain(client_to_server, server);
    drain(server_to_client, client);
    auto error = client.consume(*wrong);
    assert(!error && error.error().code == standard::ClientErrorCode::remote);
    drain(client_to_server, server);
    assert(server.pending() == 0);

    client.close();
    drain(client_to_server, server);
    assert(server.exports() == 0);
    server.close();
    assert(table.resolve(*registered));
}

void caller_owned_exports(){
    rpc::CapabilityTable table(4);
    auto child=std::make_shared<Increment>();auto child_id=table.insert(child);assert(child_id);
    auto factory=std::make_shared<Factory>(*child_id);auto factory_id=table.insert(factory);assert(factory_id);
    Queue outgoing,incoming;
    std::size_t sent_bytes=0,finish_messages=0,release_messages=0;
    standard::StandardServer server(table,*factory_id,[&](const auto& message){
        if(!enqueue(outgoing,message))return false;
        sent_bytes+=outgoing.back().size();return true;
    });
    standard::StandardClient client([&](const auto& message){
        if(std::holds_alternative<standard::Finish>(message))++finish_messages;
        if(std::holds_alternative<standard::Release>(message))++release_messages;
        if(!enqueue(incoming,message))return false;
        sent_bytes+=incoming.back().size();return true;
    });
    assert(client.bootstrap());
    drain(incoming,server);assert(server.pending()==1&&server.exports()==1);
    drain(outgoing,client);drain(incoming,server);
    assert(server.pending()==0&&server.exports()==1);
    auto acquire=[&] {
        auto q=client.submit(8,1,number_payload(0));assert(q);
        drain(incoming,server);
        assert(server.pending()==1&&server.exports()==2);
        drain(outgoing,client);auto result=client.consume(*q);
        assert(result&&result->content_is_capability&&result->capabilities.size()==1);
        drain(incoming,server);
        assert(server.pending()==0&&server.exports()==2);
        return std::move(*result);
    };
    auto first=acquire(),second=acquire();
    const auto wire_id=first.capabilities.front().id;
    assert(wire_id==second.capabilities.front().id&&factory->calls==2);
    assert(client.release(wire_id));drain(incoming,server);
    assert(server.exports()==2); // another consumed result retains the same wire identity.
    auto q=client.submit_to(wire_id,7,1,number_payload(41));assert(q);
    drain(incoming,server);assert(server.pending()==1);
    drain(outgoing,client);auto answer=client.consume(*q);assert(answer);
    auto number=bind::decode_model<Number>(answer->content.bytes());
    assert(number&&number->value==42&&child->calls==1);
    drain(incoming,server);assert(server.pending()==0&&server.exports()==2);
    assert(client.release(wire_id));drain(incoming,server);
    assert(server.exports()==1); // released exactly the final caller-owned reference.
    assert(!client.submit_to(wire_id,7,1,number_payload(0)));
    client.close();drain(incoming,server);
    assert(server.pending()==0&&server.exports()==0&&incoming.empty()&&outgoing.empty());
    server.close();
    assert(table.resolve(*child_id)&&table.resolve(*factory_id)&&number->value==42);
    assert(first.capabilities.front().id==wire_id&&second.capabilities.front().id==wire_id);
    std::cout<<"PASS actual caller-owned StandardServer root export and release\n"
             <<"Observed wire_bytes="<<sent_bytes<<" reused_wire_id="<<wire_id
             <<" factory_calls="<<factory->calls<<" direct_calls="<<child->calls
             <<" direct_value="<<number->value<<" finish_messages="<<finish_messages
             <<" release_messages="<<release_messages<<" final_pending="<<server.pending()
             <<" final_exports="<<server.exports()<<" owner_results=2\n";
}

void bootstrap_answer_target() {
    rpc::CapabilityTable table(2);
    auto registered = table.insert(std::make_shared<Increment>());
    assert(registered);
    Queue outgoing;
    standard::StandardServer server(table, *registered,
        [&](const auto& message) { return enqueue(outgoing, message); });
    assert(server.receive(standard::Message{standard::Bootstrap{5}}));
    standard::Call call;
    call.question = 6;
    call.target = {standard::TargetKind::promised_answer, 5, {}};
    call.interface_id = 7;
    call.method_id = 1;
    call.parameters = number_payload(2);
    assert(server.receive(standard::Message{std::move(call)}));
    auto bootstrap = standard::decode_message(outgoing.front().bytes());
    assert(bootstrap && std::get<standard::Return>(*bootstrap).results.content_is_capability);
    outgoing.pop_front();
    auto result = standard::decode_message(outgoing.front().bytes());
    assert(result);
    const auto& returned = std::get<standard::Return>(*result);
    auto number = bind::decode_model<Number>(returned.results.content.bytes());
    assert(number && number->value == 3);
    assert(server.receive(standard::Message{standard::Finish{6, true}}));
    assert(server.receive(standard::Message{standard::Finish{5, true}}));
    assert(server.pending() == 0 && server.exports() == 0);
}
}

int main() {
    typed_calls();
    bootstrap_answer_target();
    caller_owned_exports();
}
