#include "local_service_registration.hpp"
#include <algorithm>
namespace cx::ipc {
struct LocalCapnpService::State {
    capnp_rpc::CapabilityTable table;
    capnp_rpc::LocalDispatcher dispatcher;
    CapnpServiceRegistry registry;
    NamedCapnpServiceRouter names;
    explicit State(std::size_t n):table(n),dispatcher(table),registry(dispatcher,n),names(registry,n){}
};
LocalCapnpService::LocalCapnpService(std::size_t capacity):state_(std::make_unique<State>(capacity)){}
LocalCapnpService::~LocalCapnpService(){stop();running_.reset();}
Result<void> LocalCapnpService::add(std::string service,std::string method,CapnpMethodId id,
                                   std::shared_ptr<capnp_rpc::Capability> capability){
    if(running_||!capability||service.empty()||method.empty()||!id.interface_id)
        return std::unexpected(Error{ErrorCode::system,"register","invalid local service registration"});
    if(state_->names.lookup(service,method))
        return std::unexpected(Error{ErrorCode::system,"register","duplicate service method name"});
    auto token=state_->table.insert(capability);
    if(!token)return std::unexpected(Error{ErrorCode::limit,"register",token.error().message});
    auto added=state_->registry.add({*token,id.interface_id,id.method_id},capability);
    if(!added){(void)state_->table.release(*token);return std::unexpected(Error{ErrorCode::system,"register","method registration failed"});}
    if(!state_->names.bind(std::move(service),std::move(method),id)){
        (void)state_->registry.remove(id);(void)state_->table.release(*token);
        return std::unexpected(Error{ErrorCode::system,"register","name registration failed"});
    }
    return {};
}
std::optional<CapnpMethodId> LocalCapnpService::lookup(std::string_view service,std::string_view method)const{
    return state_->names.lookup(service,method);
}
Result<void> LocalCapnpService::start(Listener listener,LocalCapnpServiceOptions options){
    if(running_||!listener.open()||!options.max_requests_per_connection)
        return std::unexpected(Error{ErrorCode::system,"start","invalid local service configuration"});
    options.service.max_in_flight=1;
    try{
        running_=std::make_unique<ServiceLifecycleContext>(std::move(listener),
            [state=state_.get(),options](Connection& connection,std::stop_token token,ServiceClock::time_point deadline)->Result<void>{
                MessageStream stream(std::move(connection),options.session.frames);
                for(std::size_t i=0;i<options.max_requests_per_connection;++i){
                    if(token.stop_requested())return {};
                    const auto remaining=std::chrono::duration_cast<std::chrono::milliseconds>(deadline-ServiceClock::now());
                    if(remaining.count()<=0)return std::unexpected(Error{ErrorCode::timeout,"service","deadline reached"});
                    auto session_options=options.session;
                    session_options.timeout=std::min(session_options.timeout,remaining);
                    CapnpServiceSession session(stream,state->registry,session_options);
                    auto result=session.serve_next(token);
                    if(result)continue;
                    if(const auto* diagnostic=std::get_if<SessionDiagnostic>(&result.error())){
                        if(diagnostic->fault==SessionFault::unexpected_eof||diagnostic->fault==SessionFault::cancelled)return {};
                    }
                    if(const auto* error=std::get_if<Error>(&result.error()))return std::unexpected(*error);
                    return std::unexpected(Error{ErrorCode::system,"service","Capnp session failed"});
                }
                return {};
            },options.service);
        return {};
    }catch(const std::exception& error){
        return std::unexpected(Error{ErrorCode::system,"start",error.what()});
    }
}
void LocalCapnpService::stop() noexcept{if(running_)running_->request_stop();}
LocalServiceReport LocalCapnpService::wait(){return running_?running_->wait():LocalServiceReport{};}
}
