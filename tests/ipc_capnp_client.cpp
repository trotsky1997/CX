// SPDX-License-Identifier: Apache-2.0
#include <cx/ipc/capnp.hpp>
#include <cx/model/capnp_service_binding.hpp>
#include <chrono>
#include <filesystem>
#include <memory>
#include <stdexcept>
#include <thread>
namespace ipc=cx::ipc;
namespace rpc=cx::model::capnp::rpc;
namespace bind=cx::model::capnp::binding_impl;
using namespace std::chrono_literals;
namespace {
constexpr std::uint64_t iface=0x9e2b117100000001ULL;
struct Model {
    std::string text;
    static constexpr auto cx_capnp(){return bind::wire_schema(cx::model::capnp::impl::StructLayout{0,1},
        bind::pointer_field<&Model::text>(0,0,cx::model::field<&Model::text>("text")));}
};
void require(bool condition,const char* message){if(!condition)throw std::runtime_error(message);}
struct Pair {
    ipc::Listener listener;
    ipc::MessageStream client,peer;
};
Pair local_pair(){
    static std::size_t sequence=0;
    const auto suffix=std::to_string(std::chrono::steady_clock::now().time_since_epoch().count())+"-"+std::to_string(++sequence);
#ifdef _WIN32
    auto endpoint=ipc::Endpoint::named_pipe("cx-capnp-client-"+suffix);
#else
    auto endpoint=ipc::Endpoint::unix_socket((std::filesystem::temp_directory_path()/("cx-capnp-"+suffix)).string());
#endif
    require(bool(endpoint),"local endpoint");
    auto listener=ipc::Listener::listen(*endpoint);require(bool(listener),"local listener");
    auto connection=ipc::Connection::connect(*endpoint,{2s,true});require(bool(connection),"explicit local connection");
    auto accepted=listener->accept_for(2s);require(bool(accepted),"accept explicit peer");
    return {std::move(*listener),ipc::MessageStream{std::move(*connection)},ipc::MessageStream{std::move(*accepted)}};
}
ipc::CapnpClient make_client(Pair& pair,std::chrono::milliseconds timeout=2s){
    ipc::CapnpClientOptions options;options.session.timeout=timeout;options.requests.max_pending=4;
    auto client=ipc::CapnpClient::from_stream(std::move(pair.client),options);require(bool(client),"owning Capnp client");
    return std::move(*client);
}
cx::Buffer encode(std::string text){auto image=bind::encode_model(Model{std::move(text)});require(bool(image),"model encode");return std::move(*image);}
ipc::Frame receive(ipc::MessageStream& peer){auto frame=peer.receive_for(2s);require(bool(frame)&&bool(*frame),"local request frame");return std::move(**frame);}
void reply(ipc::MessageStream& peer,const ipc::Frame& request,std::string text){
    auto method=ipc::decode_capnp_session_message(request.payload.bytes());require(bool(method),"session envelope");
    auto image=encode(std::move(text));auto envelope=ipc::encode_capnp_session_message(method->method,image.bytes());
    require(bool(envelope),"reply envelope");
    require(bool(peer.send_for({ipc::FrameKind::response,ipc::PayloadFormat::capnp,request.id,std::move(*envelope)},2s)),"reply send");
}
void reordered_owned_results(){
    auto pair=local_pair();auto client=make_client(pair);auto payload=encode("request");
    auto a=client.submit({iface,0},payload.bytes()),b=client.submit({iface,0},payload.bytes());
    require(bool(a)&&bool(b)&&*a!=*b,"correlated IDs");
    auto pending=client.take(*a);require(bool(pending)&&!*pending,"not yet complete");
    auto request_a=receive(pair.peer),request_b=receive(pair.peer);
    reply(pair.peer,request_b,"second");reply(pair.peer,request_a,"first");
    require(bool(client.pump())&&bool(client.pump()),"pump reversed responses");
    require(client.pending()==0&&client.retained()==2&&client.retained_bytes()>0,"retained owners");
    auto moved=std::move(client);require(!client.open()&&moved.open(),"move owns stable multiplexer references");
    moved.close();moved.close();
    auto second=moved.take(*b),first=moved.take(*a);
    require(bool(second)&&bool(*second)&&bool(first)&&bool(*first),"completed buffers survive close");
    auto decoded=bind::decode_model<Model>((**first).bytes());require(bool(decoded)&&decoded->text=="first","first correlation");
    decoded=bind::decode_model<Model>((**second).bytes());require(bool(decoded)&&decoded->text=="second","second correlation");
    require(moved.retained()==0&&moved.retained_bytes()==0,"take releases retained budget");
    auto consumed=moved.take(*a);require(bool(consumed)&&!*consumed,"single consumption");
}
void cancellation_late_reply_and_close(){
    auto pair=local_pair();auto client=make_client(pair);auto payload=encode("cancel");
    auto id=client.submit({iface,0},payload.bytes());require(bool(id),"pending call");auto request=receive(pair.peer);
    std::stop_source stop;stop.request_stop();
    require(!client.pump(stop.get_token())&&client.open()&&client.pending()==1,"stopped wait preserves calls");
    require(!client.cancel(*id,stop.get_token())&&client.pending()==1,"pre-cancelled operation does not remove correlation");
    auto cancelled=client.cancel(*id);require(bool(cancelled)&&*cancelled,"explicit call cancellation");
    auto cancel=receive(pair.peer);require(cancel.kind==ipc::FrameKind::cancel&&cancel.id==*id,"actual cancellation frame");
    auto terminal=client.take(*id);require(!terminal,"cancel result");
    auto* diagnostic=std::get_if<ipc::SessionDiagnostic>(&terminal.error());
    require(diagnostic&&diagnostic->fault==ipc::SessionFault::cancelled,"cancel diagnostic");
    auto next=client.submit({iface,0},payload.bytes());require(bool(next)&&*next!=*id,"new stable ID");auto fresh=receive(pair.peer);
    reply(pair.peer,request,"late");reply(pair.peer,fresh,"fresh");
    require(bool(client.pump())&&client.pending()==1,"late cancelled response discarded");
    require(bool(client.pump()),"fresh response");auto answer=client.take(*next);require(bool(answer)&&bool(*answer),"fresh payload");
    auto decoded=bind::decode_model<Model>((**answer).bytes());require(bool(decoded)&&decoded->text=="fresh","late reply cannot complete another call");
    auto abandoned=client.submit({iface,0},payload.bytes());require(bool(abandoned),"abandoned call");
    client.close();require(!client.take(*abandoned)&&!client.open(),"close ends pending calls");
}
void real_service_session_and_call(){
    auto pair=local_pair();auto client=make_client(pair);
    rpc::CapabilityTable table{1};
    auto registered=rpc::register_service(table,rpc::make_service_method<iface,0,Model,Model>(
        [](Model value,std::stop_token)->std::expected<Model,rpc::Error>{return Model{"service:"+value.text};}));
    require(bool(registered),"service registration");
    auto owner=std::make_shared<rpc::CapabilityRef>(std::move(*registered));
    rpc::LocalDispatcher dispatcher{table};ipc::CapnpServiceRegistry registry{dispatcher};
    require(bool(registry.add({owner->id(),iface,0},owner)),"registry owns capability");
    std::optional<ipc::SessionError> server_error;
    std::jthread worker([&]{
        ipc::CapnpServiceSession session{pair.peer,registry};
        auto missing=session.serve_next();
        if(missing){server_error=ipc::SessionDiagnostic{ipc::SessionFault::wrong_kind,{}};return;}
        auto* diagnostic=std::get_if<ipc::SessionDiagnostic>(&missing.error());
        if(!diagnostic||diagnostic->fault!=ipc::SessionFault::missing_method){server_error=missing.error();return;}
        auto served=session.serve_next();if(!served)server_error=served.error();
    });
    auto absent=encode("absent");auto rejected=client.call({iface,9},absent.bytes());
    require(!rejected,"missing application method returns error response");
    auto* rejected_call=std::get_if<ipc::SessionDiagnostic>(&rejected.error());
    require(rejected_call&&rejected_call->fault==ipc::SessionFault::remote_error&&client.open(),"remote method error preserves session");
    auto request=encode("normal");auto response=client.call({iface,0},request.bytes());
    worker.join();require(!server_error&&bool(response),"real caller/session roundtrip");
    auto decoded=bind::decode_model<Model>(response->bytes());require(bool(decoded)&&decoded->text=="service:normal","typed owning application response");
    require(client.retained()==0&&client.pending()==0,"call consumes its result");
}
void stopped_call_sends_cancel(){
    auto pair=local_pair();auto client=make_client(pair);auto payload=encode("stop waiting");
    std::stop_source stop;bool saw_cancel=false;
    std::jthread peer([&]{
        auto request=receive(pair.peer);
        stop.request_stop();
        auto frame=receive(pair.peer);
        saw_cancel=frame.kind==ipc::FrameKind::cancel&&frame.id==request.id;
    });
    auto result=client.call({iface,0},payload.bytes(),stop.get_token());
    peer.join();require(!result&&saw_cancel,"stopped call emits real cancel frame");
    auto* diagnostic=std::get_if<ipc::SessionDiagnostic>(&result.error());
    require(diagnostic&&diagnostic->fault==ipc::SessionFault::cancelled&&client.open()&&client.retained()==0,"stop consumes only its terminal result");
}
void terminal_peer_and_deadline(){
    auto pair=local_pair();auto client=make_client(pair);auto request=encode("unanswered");
    auto id=client.submit({iface,0},request.bytes());require(bool(id),"EOF pending request");
    pair.peer.close();auto pumped=client.pump();require(!pumped&&!client.open(),"EOF closes correlation owner");
    auto failed=client.take(*id);require(!failed&&std::get_if<ipc::Error>(&failed.error()),"per-call EOF error");
    auto waiting=local_pair();auto timed=make_client(waiting,5ms);
    auto expired=timed.call({iface,0},request.bytes());require(!expired,"finite response deadline");
    auto* fault=std::get_if<ipc::SessionDiagnostic>(&expired.error());
    require(fault&&fault->fault==ipc::SessionFault::deadline&&!timed.open()&&timed.retained()==0,"deadline ends owned request");
}
}
int main(){reordered_owned_results();cancellation_late_reply_and_close();real_service_session_and_call();stopped_call_sends_cancel();terminal_peer_and_deadline();}
