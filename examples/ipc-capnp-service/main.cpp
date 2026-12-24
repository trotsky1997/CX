// SPDX-License-Identifier: Apache-2.0
#include <cx/ipc/capnp.hpp>
#include <cx/model/capnp_service_binding.hpp>
#include <cx/model/capnp_schema_tools.hpp>
#include <array>
#include <iostream>
#include <memory>
namespace ipc=cx::ipc;
namespace rpc=cx::model::capnp::rpc;
namespace bind=cx::model::capnp::binding_impl;
namespace schema=cx::model::capnp::schema;
namespace dynamic=cx::model::capnp::dynamic;
namespace {
constexpr std::uint64_t interface_id=0x8f342d1100000001ULL;
constexpr std::uint16_t method_id=0;
struct GreetingRequest{
    std::string name;
    static constexpr auto cx_capnp(){return bind::wire_schema(cx::model::capnp::impl::StructLayout{0,1},
        bind::pointer_field<&GreetingRequest::name>(0,0,cx::model::field<&GreetingRequest::name>("name")));}
};
struct GreetingResponse{
    std::vector<std::string> messages;
    static constexpr auto cx_capnp(){return bind::wire_schema(cx::model::capnp::impl::StructLayout{0,1},
        bind::pointer_field<&GreetingResponse::messages>(0,0,cx::model::field<&GreetingResponse::messages>("messages")));}
};
int fail(const ipc::Error& error){std::cerr<<error.operation<<": "<<error.message<<'\n';return 1;}
int fail(const ipc::ServiceError& error){
    if(auto* e=std::get_if<ipc::Error>(&error))return fail(*e);
    if(auto* e=std::get_if<rpc::Error>(&error)){std::cerr<<e->message<<'\n';return 1;}
    std::cerr<<"local Capnp service could not complete the operation\n";return 1;
}
int fail(const ipc::RegistryError& error){
    if(auto* e=std::get_if<ipc::ServiceError>(&error))return fail(*e);
    std::cerr<<"local method registry rejected the operation\n";return 1;
}
int fail(const ipc::SessionError& error){
    if(auto* e=std::get_if<ipc::Error>(&error))return fail(*e);
    if(auto* e=std::get_if<ipc::ServiceError>(&error))return fail(*e);
    if(auto* e=std::get_if<ipc::RegistryError>(&error))return fail(*e);
    switch(std::get<ipc::SessionDiagnostic>(error).fault){
        case ipc::SessionFault::cancelled:std::cerr<<"local call cancelled\n";break;
        case ipc::SessionFault::deadline:std::cerr<<"local call deadline exceeded\n";break;
        case ipc::SessionFault::remote_error:std::cerr<<"local service rejected the call\n";break;
        default:std::cerr<<"invalid or incomplete local Capnp session\n";break;
    }
    return 1;
}
ipc::CapnpClientOptions options(){
    ipc::CapnpClientOptions o;o.session.frames={4096,4};o.session.max_message_bytes=4000;
    o.requests={4,8192,4096};return o;
}
int server(const ipc::Endpoint& endpoint){
    rpc::CapabilityTable table{1};
    auto method=rpc::make_service_method<interface_id,method_id,GreetingRequest,GreetingResponse>(
        [](GreetingRequest request,std::stop_token)->std::expected<GreetingResponse,rpc::Error>{
            if(request.name.empty()||request.name.size()>128)
                return std::unexpected(rpc::Error{rpc::ErrorCode::failed,"name must contain 1 to 128 bytes"});
            return GreetingResponse{{"Hello, "+request.name+"!","An owning response from an explicitly selected local service."}};
        });
    auto capability=rpc::register_service(table,std::move(method));
    if(!capability)return fail(ipc::ServiceError{capability.error()});
    auto owner=std::make_shared<rpc::CapabilityRef>(std::move(*capability));
    rpc::LocalDispatcher dispatcher{table};ipc::CapnpServiceRegistry registry{dispatcher};
    auto added=registry.add({owner->id(),interface_id,method_id},owner);if(!added)return fail(added.error());
    auto listener=ipc::Listener::listen(endpoint);if(!listener)return fail(listener.error());
    std::cout<<"Waiting for one explicitly connected local client\n";
    auto connection=listener->accept_for(std::chrono::seconds{30});if(!connection)return fail(connection.error());
    ipc::MessageStream stream{std::move(*connection),options().session.frames};
    ipc::CapnpServiceSession session{stream,registry,options().session};
    for(unsigned request=0;request<2;++request){auto reply=session.serve_next();if(!reply)return fail(reply.error());}
    stream.close();return 0;
}
int client(const ipc::Endpoint& endpoint){
    auto connection=ipc::Connection::connect(endpoint);if(!connection)return fail(connection.error());
    auto session=ipc::CapnpClient::from_stream(ipc::MessageStream{std::move(*connection),options().session.frames},options());
    if(!session)return fail(session.error());
    std::array<std::uint64_t,2> ids;
    for(std::size_t i=0;i<ids.size();++i){
        auto request=bind::encode_model(GreetingRequest{"local developer "+std::to_string(i+1)});
        if(!request)throw std::runtime_error("cannot encode greeting request");
        auto id=session->submit({interface_id,method_id},request->bytes());if(!id)return fail(id.error());ids[i]=*id;
    }
    while(session->pending()){auto received=session->pump();if(!received)return fail(received.error());}
    session->close(); // Completed payloads remain independently owned until taken.
    auto document=schema::parse("@0xa7e61d8900000001; struct GreetingResponse { messages @0 :List(Text); }");
    if(!document)throw std::runtime_error(document.error().message);
    auto computed=schema::layout_document(*document);if(!computed)throw std::runtime_error(computed.error().message);
    auto layout=std::make_shared<const schema::LayoutDocument>(std::move(*computed));
    const std::array<dynamic::ListPathStep,1> path{{{std::string("messages"),0}}};
    for(auto id:ids){
        auto response=session->take(id);if(!response)return fail(response.error());
        if(!*response)throw std::runtime_error("missing completed greeting response");
        dynamic::DynamicListStream cursor{(**response).bytes(),layout,"GreetingResponse",path};
        while(auto item=cursor.next()){
            if(!*item)throw std::runtime_error(item->error().message);
            std::cout<<(**item).string()<<'\n';
        }
    }
    return 0;
}
}
int main(int argc,char** argv){
    if(argc!=3||(std::string_view(argv[1])!="server"&&std::string_view(argv[1])!="client")){
        std::cerr<<"usage: cx-ipc-capnp-service <server|client> <explicit-local-endpoint>\n";return 2;
    }
    try{
#ifdef _WIN32
        auto endpoint=ipc::Endpoint::named_pipe(argv[2]);
#else
        auto endpoint=ipc::Endpoint::unix_socket(argv[2]);
#endif
        if(!endpoint)return fail(endpoint.error());
        return std::string_view(argv[1])=="server"?server(*endpoint):client(*endpoint);
    }catch(const std::exception& error){std::cerr<<error.what()<<'\n';return 1;}
}
