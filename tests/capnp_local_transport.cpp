// SPDX-License-Identifier: Apache-2.0
#include <cx/model/capnp_local_transport.hpp>
#include <cx/model/capnp_rpc_refs.hpp>
#include <cx/model/capnp_questions.hpp>
#include <cx/model/capnp_dispatch.hpp>
#include <cx/model/capnp.hpp>
#include <iostream>

#include <cassert>
#include <cstddef>
#include <optional>
#include <utility>

using cx::model::capnp::rpc::ReceiveStatus;
using cx::model::capnp::rpc::SendStatus;
namespace rpc=cx::model::capnp::rpc;
namespace wire=cx::model::capnp;
static cx::Buffer frame(std::uint64_t value){
    wire::Builder builder;auto object=builder.root().init_struct({1,0});
    assert(object&&object->set_scalar<std::uint64_t>(0,value));
    auto bytes=builder.finish();assert(bytes);return std::move(*bytes);
}
static std::uint64_t read(cx::Bytes bytes){
    auto reader=wire::Reader::parse(bytes);assert(reader);
    auto root=reader->root().as_struct();assert(root);return root->scalar<std::uint64_t>(0).value();
}
struct Increment:rpc::Capability {
    unsigned& calls;
    unsigned& destroyed;
    Increment(unsigned& a,unsigned& b):calls(a),destroyed(b){}
    ~Increment() override{++destroyed;}
    std::expected<cx::Buffer,rpc::Error> call(std::uint64_t iface,std::uint16_t method,cx::Bytes data,std::stop_token)override{
        assert(iface==7&&method==1);++calls;
        return frame(read(data)+1);
    }
};
static void local_owned_workflow(){
    unsigned calls=0,destroyed=0;
    rpc::CapabilityTable table(1);
    auto id=table.insert(std::make_shared<Increment>(calls,destroyed));assert(id);
    rpc::CapabilityRefs refs(table,1,1);
    auto exported=refs.export_capability(1,*id),imported=refs.import_capability(1,*id);assert(exported&&imported);
    assert(table.release(*id)&&destroyed==0);
    rpc::Questions questions(2);
    auto first=questions.create(),cancelled=questions.create();assert(first&&cancelled);
    assert(!questions.create()&&questions.cancel(*cancelled)&&!questions.take(*cancelled));
    std::size_t bytes=frame(10).size();
    auto [client,server]=rpc::make_local_pair(1,bytes);
    assert(client.try_send(frame(10)).status==SendStatus::sent);
    auto full=client.try_send(frame(20));assert(full.status==SendStatus::full&&full.rejected&&read(full.rejected->bytes())==20);
    auto arrived=server.try_receive();assert(arrived.status==ReceiveStatus::received&&arrived.message);
    rpc::LocalDispatcher dispatcher(table);
    auto cap=refs.resolve(*exported);assert(cap&&*cap==*id);
    auto reply=dispatcher.dispatch(*cap,7,1,arrived.message->bytes());assert(reply&&read(reply->bytes())==11);
    assert(server.try_send(std::move(*reply)).status==SendStatus::sent);
    auto returned=client.try_receive();assert(returned.status==ReceiveStatus::received&&returned.message);
    // Question identity is maintained by this local caller, not encoded by LocalEndpoint.
    assert(questions.fulfill(*first,std::move(*returned.message)));
    auto done=questions.take(*first);assert(done&&done->state==rpc::QuestionState::fulfilled);
    auto owned=std::move(*done).take_buffer();assert(read(owned.bytes())==11&&!questions.take(*first));
    assert(client.try_send(std::move(*full.rejected)).status==SendStatus::sent);
    client.close();
    auto drained=server.try_receive();assert(drained.status==ReceiveStatus::received&&read(drained.message->bytes())==20);
    assert(server.try_receive().status==ReceiveStatus::peer_closed);
    auto after=server.try_send(frame(30));assert(after.status==SendStatus::peer_closed&&after.rejected&&read(after.rejected->bytes())==30);
    questions.close();assert(!questions.create()&&questions.pending()==0);
    refs.close();assert(destroyed==1&&!table.resolve(*id)&&calls==1);
    std::cout<<"PASS paired local owned transport and dispatch lifecycle\n"
             <<"Observed per_frame_bytes="<<bytes<<" dispatched="<<calls<<" response_value="<<read(owned.bytes())
             <<" full_recovered_value="<<read(drained.message->bytes())<<" peer_rejected_value="<<read(after.rejected->bytes())
             <<" question_cancel=1 question_budget=1 destroyed="<<destroyed<<" pending="<<questions.pending()<<"\n";
}

int main() {
    auto [a, b] = cx::model::capnp::rpc::make_local_pair(1, 4);
    auto binary = cx::Buffer::with_size(3);
    binary.bytes()[0] = std::byte{0};
    binary.bytes()[1] = std::byte{0xff};
    binary.bytes()[2] = std::byte{0x41};
    auto sent = a.try_send(std::move(binary));
    assert(sent.status == SendStatus::sent && !sent.rejected);
    assert(a.try_receive().status == ReceiveStatus::empty);
    auto received = b.try_receive();
    assert(received.status == ReceiveStatus::received && received.message);
    assert(received.message->size() == 3);
    assert(received.message->bytes()[0] == std::byte{0});
    assert(received.message->bytes()[1] == std::byte{0xff});
    assert(received.message->bytes()[2] == std::byte{0x41});

    assert(a.try_send(cx::Buffer::with_size(2)).status == SendStatus::sent);
    auto rejected = cx::Buffer::with_size(3);
    rejected.bytes()[0] = std::byte{0x11};
    rejected.bytes()[1] = std::byte{0x22};
    rejected.bytes()[2] = std::byte{0x33};
    auto full = a.try_send(std::move(rejected));
    assert(full.status == SendStatus::full && full.rejected);
    assert(full.rejected->size() == 3 && full.rejected->bytes()[2] == std::byte{0x33});
    assert(b.try_receive().status == ReceiveStatus::received);
    assert(a.try_send(std::move(*full.rejected)).status == SendStatus::sent);
    assert(b.try_receive().status == ReceiveStatus::received);

    assert(a.try_send(cx::Buffer::with_size(1)).status == SendStatus::sent);
    a.close();
    auto drained = b.try_receive();
    assert(drained.status == ReceiveStatus::received && drained.message->size() == 1);
    assert(b.try_receive().status == ReceiveStatus::peer_closed);
    auto after_close = a.try_send(cx::Buffer::with_size(1));
    assert(after_close.status == SendStatus::closed && after_close.rejected);
    auto peer_reject = b.try_send(cx::Buffer::with_size(1));
    assert(peer_reject.status == SendStatus::peer_closed && peer_reject.rejected);
    local_owned_workflow();
}
