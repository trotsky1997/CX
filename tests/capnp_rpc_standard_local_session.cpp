// SPDX-License-Identifier: Apache-2.0
#include <cx/model/capnp_rpc_standard_local_session.hpp>

#include <cassert>
#include <memory>
#include <iostream>
#include <stop_token>
#include <utility>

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
            cx::Bytes parameters, std::stop_token stop) override {
        if (stop.stop_requested())
            return std::unexpected(rpc::Error{rpc::ErrorCode::cancelled, "Canceled"});
        if (interface_id != 7 || method != 1)
            return std::unexpected(rpc::Error{rpc::ErrorCode::unsupported_method, "Unknown method"});
        auto request = bind::decode_model<Number>(parameters);
        if (!request) return std::unexpected(rpc::Error{rpc::ErrorCode::failed, "Invalid request"});
        ++calls;
        auto response = bind::encode_model(Number{request->value + 1});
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
        std::uint64_t interface_id,std::uint16_t method,cx::Bytes parameters,std::stop_token stop) override {
        if(stop.stop_requested())
            return std::unexpected(rpc::Error{rpc::ErrorCode::cancelled,"Canceled"});
        if(interface_id!=8||method!=1||!bind::decode_model<Number>(parameters))
            return std::unexpected(rpc::Error{rpc::ErrorCode::unsupported_method,"Unknown factory method"});
        ++calls;
        standard::ExportedCallResult result;
        result.root_capability=true;
        result.capabilities.push_back(child_);
        return result;
    }
};

standard::Payload payload(std::uint32_t value){
    auto bytes=bind::encode_model(Number{value});assert(bytes);
    standard::Payload p;p.content=std::move(*bytes);return p;
}
void acquired_capability_calls(){
    rpc::CapabilityTable table(4);
    auto child=std::make_shared<Increment>();auto child_id=table.insert(child);assert(child_id);
    auto factory=std::make_shared<Factory>(*child_id);auto factory_id=table.insert(factory);assert(factory_id);
    standard::StandardLocalSession::Limits limits;limits.client.max_pending=1;
    standard::StandardLocalSession session(table,*factory_id,limits);
    auto& client=session.client();
    auto idle=client.submit_to_bootstrap(8,1,payload(0));
    assert(!idle&&idle.error().code==standard::ClientErrorCode::not_ready);
    assert(client.bootstrap());
    auto early=client.submit_to_bootstrap(8,1,payload(0));assert(early);
    assert(client.pending()==1&&session.queued()==2);
    auto full=client.submit_to_bootstrap(8,1,payload(0));
    assert(!full&&full.error().code==standard::ClientErrorCode::busy);
    auto undelivered=session.pump(0);assert(undelivered&&*undelivered==0&&factory->calls==0);
    auto bootstrap_delivered=session.pump(32);assert(bootstrap_delivered);
    assert(client.state()==standard::StandardClient::State::ready&&factory->calls==1);
    auto result=client.consume(*early);
    assert(result&&result->content_is_capability&&result->capabilities.size()==1);
    const auto acquired=result->capabilities.front().id;
    auto direct=client.submit_to(acquired,7,1,payload(89));assert(direct);
    auto waiting=client.consume(*direct);
    assert(!waiting&&waiting.error().code==standard::ClientErrorCode::not_ready);
    auto direct_delivered=session.pump(32);assert(direct_delivered);
    auto answer=client.consume(*direct);assert(answer);
    auto number=bind::decode_model<Number>(answer->content.bytes());
    assert(number&&number->value==90&&child->calls==1);
    auto canceled=client.submit_to(acquired,7,1,payload(100));assert(canceled);
    assert(client.cancel(*canceled));
    auto drained=session.pump(32);assert(drained);
    assert(!client.consume(*canceled));
    assert(!client.release(acquired,2)); // one caller-owned result reference
    assert(client.release(acquired));
    auto released=session.pump(32);assert(released);
    auto gone=client.submit_to(acquired,7,1,payload(0));
    assert(!gone&&gone.error().code==standard::ClientErrorCode::invalid_message);
    assert(client.pending()==0&&session.queued()==0);
    session.close();
    assert(session.closed()&&table.resolve(*child_id)&&table.resolve(*factory_id)&&number->value==90);
    std::cout<<"PASS local acquired capability and pending bootstrap\n"
             <<"Observed bootstrap_messages="<<*bootstrap_delivered<<" factory_calls="<<factory->calls
             <<" direct_delivery_messages="<<*direct_delivered<<" direct_value="<<number->value
             <<" child_callbacks="<<child->calls<<" canceled_drain_messages="<<*drained
             <<" release_messages="<<*released<<" pending_limit=1 excessive_release=1"
             <<" rejected_after_release=1 final_pending="<<client.pending()<<" final_queue="<<session.queued()<<"\n";
}

void local_typed_calls() {
    rpc::CapabilityTable table(4);
    auto service = std::make_shared<Increment>();
    auto id = table.insert(service);
    assert(id);
    standard::StandardLocalSession session(table, *id);
    auto& client = session.client();
    auto bootstrap = client.bootstrap();
    assert(bootstrap);
    assert(session.queued() == 1);
    auto zero = session.pump(0);
    assert(zero && *zero == 0 && session.queued() == 1);
    auto first = session.pump(1);
    assert(first && *first == 1);
    assert(client.state() == standard::StandardClient::State::bootstrapping);
    auto rest = session.pump(16);
    assert(rest && *rest == 2);
    assert(client.state() == standard::StandardClient::State::ready);

    standard::TypedStandardClient<Number, Number> typed(client,
        [](standard::Payload payload) -> standard::ClientResult<Number> {
            auto decoded = bind::decode_model<Number>(payload.content.bytes());
            if (!decoded) return std::unexpected(standard::ClientError{
                standard::ClientErrorCode::encoding, "Invalid response"});
            return *decoded;
        });
    auto question = typed.submit(7, 1, Number{41});
    assert(question);
    auto pending = typed.consume(*question);
    assert(!pending && pending.error().code == standard::ClientErrorCode::not_ready);
    std::stop_source stop;
    stop.request_stop();
    auto stopped = session.pump(16, stop.get_token());
    assert(!stopped && stopped.error().code == standard::ClientErrorCode::canceled);
    assert(session.queued() == 1 && service->calls == 0);
    auto delivered = session.pump(16);
    assert(delivered && *delivered == 2);
    auto answer = typed.consume(*question);
    assert(answer && answer->value == 42 && service->calls == 1);
    auto finish = session.pump(16);
    assert(finish);

    auto wrong = typed.submit(7, 2, Number{1});
    assert(wrong);
    auto processed = session.pump(16);
    assert(processed);
    auto rejected = typed.consume(*wrong);
    assert(!rejected && rejected.error().code == standard::ClientErrorCode::remote);
    auto cleaned = session.pump(16);
    assert(cleaned);
    session.close();
    assert(session.closed() && session.queued() == 0);
    assert(table.resolve(*id));
    auto closed = session.pump(1);
    assert(!closed && closed.error().code == standard::ClientErrorCode::closed);
}

void cancel_pending() {
    rpc::CapabilityTable table(2);
    auto service = std::make_shared<Increment>();
    auto id = table.insert(service);
    assert(id);
    standard::StandardLocalSession session(table, *id);
    auto boot = session.client().bootstrap();
    assert(boot);
    auto ready = session.pump(16);
    assert(ready);
    auto bytes = bind::encode_model(Number{3});
    assert(bytes);
    standard::Payload payload;
    payload.content = std::move(*bytes);
    auto question = session.client().submit(7, 1, std::move(payload));
    assert(question);
    auto canceled = session.client().cancel(*question);
    assert(canceled);
    auto drained = session.pump(16);
    assert(drained);
    auto result = session.client().consume(*question);
    assert(!result);
    session.close();
    assert(table.resolve(*id));
}

void bounded_transport() {
    rpc::CapabilityTable table(2);
    auto id = table.insert(std::make_shared<Increment>());
    assert(id);
    standard::StandardLocalSession::Limits limits;
    limits.max_queued_bytes = 0;
    standard::StandardLocalSession session(table, *id, limits);
    auto boot = session.client().bootstrap();
    assert(!boot);
    auto pumped = session.pump(1);
    assert(!pumped && pumped.error().code == standard::ClientErrorCode::transport);
    assert(session.closed() && session.queued() == 0);
    assert(table.resolve(*id));
}
}

int main() {
    acquired_capability_calls();
    local_typed_calls();
    cancel_pending();
    bounded_transport();
}
