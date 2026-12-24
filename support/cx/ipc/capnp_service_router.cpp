#include "capnp_service_router.hpp"
namespace cx::ipc {
bool NamedCapnpServiceRouter::bind(std::string service,std::string name,CapnpMethodId method){
    if(service.empty()||name.empty()||!method.interface_id||methods_.size()>=limit_)return false;
    return methods_.emplace(std::make_pair(std::move(service),std::move(name)),method).second;
}
bool NamedCapnpServiceRouter::remove(std::string_view service,std::string_view name){
    return methods_.erase({std::string(service),std::string(name)})!=0;
}
std::optional<CapnpMethodId> NamedCapnpServiceRouter::lookup(std::string_view service,std::string_view name)const{
    auto found=methods_.find({std::string(service),std::string(name)});
    if(found==methods_.end())return std::nullopt;return found->second;
}
RegistryResult<Frame> NamedCapnpServiceRouter::dispatch(const Frame& request,std::string_view service,
        std::string_view name,FrameLimits limits,std::stop_token stop)const{
    auto method=lookup(service,name);
    if(!method)return std::unexpected(RegistryError{RegistryDiagnostic{RegistryFault::missing,{}}});
    return registry_.dispatch(request,*method,limits,stop);
}
}
