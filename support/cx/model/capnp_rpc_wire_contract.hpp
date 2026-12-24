// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "capnp.hpp"
#include <variant>
#include <vector>
#include <string>

namespace cx::model::capnp::rpc::standard {
namespace wire=::cx::model::capnp::impl;
// Cap'n Proto rpc.capnp message arm ordinals. Transport is supplied explicitly.
enum class MessageKind : std::uint16_t { unimplemented=0,abort=1,call=2,returned=3,finish=4,resolve=5,release=6,bootstrap=8 };
enum class TargetKind : std::uint8_t { imported, promised_answer };
struct Target {
    TargetKind kind=TargetKind::imported;
    std::uint32_t id=0;
    // getPointerField transforms; an empty sequence names the answer itself.
    std::vector<std::uint16_t> pointer_fields;
};
enum class CapabilityKind : std::uint8_t { none, sender_hosted, sender_promise, receiver_hosted, receiver_answer };
struct CapabilityDescriptor {
    CapabilityKind kind=CapabilityKind::none;
    std::uint32_t id=0;
    std::vector<std::uint16_t> pointer_fields;
};
struct Payload {
    // For ordinary content, this is an owning unpacked single-message pointer
    // material with the content as its root. Capabilities carry an index instead.
    ::cx::Buffer content;
    bool content_is_capability=false;
    std::uint32_t capability_index=0;
    std::vector<CapabilityDescriptor> capabilities;
};
struct Bootstrap { std::uint32_t question=0; };
struct Finish { std::uint32_t question=0; bool release_result_caps=true; bool early_cancellation_workaround=true; };
struct Release { std::uint32_t id=0, reference_count=0; };
struct Call {
    std::uint32_t question=0;
    Target target;
    std::uint64_t interface_id=0;
    std::uint16_t method_id=0;
    bool no_promise_pipelining=false;
    Payload parameters;
};
struct RemoteException { std::string reason; std::uint16_t type=0; };
enum class ReturnKind : std::uint8_t { results, exception, canceled };
struct Return {
    std::uint32_t answer=0;
    bool release_parameter_caps=true;
    bool no_finish_needed=false;
    ReturnKind kind=ReturnKind::results;
    Payload results;
    RemoteException exception;
};
using Message=std::variant<Bootstrap,Call,Return,Finish,Release,RemoteException>;
wire::Result<void> copy_rpc_content(wire::PointerReader,wire::PointerBuilder,std::size_t capability_count,wire::Limits={});
wire::Result<void> encode_promised_answer(wire::PointerBuilder,std::uint32_t,const std::vector<std::uint16_t>&);
wire::Result<Target> decode_promised_answer(wire::PointerReader);
// Each arm codec consumes its specific struct pointer. It does not own the
// enclosing message, infer an endpoint or dispatch a method by itself.
wire::Result<void> encode_bootstrap(wire::PointerBuilder,const Bootstrap&);
wire::Result<Bootstrap> decode_bootstrap(wire::PointerReader);
wire::Result<void> encode_finish(wire::PointerBuilder,const Finish&);
wire::Result<Finish> decode_finish(wire::PointerReader);
wire::Result<void> encode_release(wire::PointerBuilder,const Release&);
wire::Result<Release> decode_release(wire::PointerReader);
wire::Result<void> encode_target(wire::PointerBuilder,const Target&);
wire::Result<Target> decode_target(wire::PointerReader);
wire::Result<void> encode_payload(wire::PointerBuilder,const Payload&,wire::Limits={});
wire::Result<Payload> decode_payload(wire::PointerReader,wire::Limits={});
wire::Result<void> encode_exception(wire::PointerBuilder,const RemoteException&);
wire::Result<RemoteException> decode_exception(wire::PointerReader);
wire::Result<void> encode_call(wire::PointerBuilder,const Call&,wire::Limits={});
wire::Result<Call> decode_call(wire::PointerReader,wire::Limits={});
wire::Result<void> encode_return(wire::PointerBuilder,const Return&,wire::Limits={});
wire::Result<Return> decode_return(wire::PointerReader,wire::Limits={});
wire::Result<::cx::Buffer> encode_message(const Message&,wire::Limits={});
wire::Result<Message> decode_message(::cx::Bytes,wire::Limits={});
}
