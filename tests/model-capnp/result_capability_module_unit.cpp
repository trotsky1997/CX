// SPDX-License-Identifier: Apache-2.0
#include <array>
#include <cstdint>
#include <iostream>
#include <stdexcept>
#include <utility>
#include <variant>
import cx.model.capnp.standard.rpc;

namespace cp=cx::model::capnp;
namespace standard=cp::rpc::standard;
static void require(bool condition,const char* reason){
    if(!condition) throw std::runtime_error(reason);
}
int main(){
    standard::Payload owned;
    std::size_t wire_bytes=0;
    {
        cp::Builder builder;
        auto root=builder.root().init_struct({1,2});
        require(root&&root->set_scalar<std::uint32_t>(0,42),"ordinary return value");
        auto slot=root->pointer(0);
        require(slot&&slot->set_capability_index(0),"declared return capability");
        auto frame=builder.finish();
        require(bool(frame),"owning local return content");
        standard::Return reply;
        reply.answer=7;
        reply.results.content=std::move(*frame);
        reply.results.capabilities.push_back({standard::CapabilityKind::sender_hosted,73,{}});
        standard::Message message=std::move(reply);
        auto encoded=standard::encode_message(message);
        require(bool(encoded),"encode actual standard Return");
        wire_bytes=encoded->size();
        auto decoded=standard::decode_message(encoded->bytes());
        require(bool(decoded),"decode actual standard Return");
        auto* ret=std::get_if<standard::Return>(&*decoded);
        require(ret&&ret->answer==7&&ret->results.capabilities.size()==1,"ordinary matching answer");
        owned=std::move(ret->results);
    }
    // All original frame and Message owners are gone; the decoded Payload owns its data.
    auto content=cp::Reader::parse(owned.content.bytes());
    require(bool(content),"surviving payload content");
    auto root=content->root().as_struct();
    require(root&&root->scalar<std::uint32_t>(0).value()==42,"original data still readable");
    require(root->pointer(0).capability_index().value()==0,"independent wire Reader index");
    std::array<std::uint16_t,1> field{0},empty_slot{1};
    auto selected=standard::select_result_capability(owned,field);
    require(selected&&selected->descriptor_index==0&&selected->sender_hosted_id==73,"select existing returned field");
    require(!standard::select_result_capability(owned,empty_slot),"ordinary absent field");
    require(!standard::select_result_capability(owned,{}),"no explicit root capability");
    standard::Payload root_owned;
    root_owned.content_is_capability=true;
    root_owned.capabilities.push_back({standard::CapabilityKind::sender_hosted,84,{}});
    auto root_selected=standard::select_result_capability(root_owned,{});
    require(root_selected&&root_selected->descriptor_index==0&&root_selected->sender_hosted_id==84,"explicit root selection");
    owned=standard::Payload{};root_owned=standard::Payload{};
    require(selected->sender_hosted_id==73&&root_selected->sender_hosted_id==84,"returned selection owns scalar metadata");
    std::cout<<"PASS public standard RPC caller-owned result selection module\n"
             <<"Observed wire_bytes="<<wire_bytes<<" returned_value=42 independent_reader_index=0"
             <<" field_descriptor=73 root_descriptor=84 absent_paths=2 owned_after_payload_release=2\n";
}
