#pragma once
#include <cx/ipc/capnp_service_registry.hpp>
#include <map>
#include <optional>
#include <string>
namespace cx::ipc {
class NamedCapnpServiceRouter {
    const CapnpServiceRegistry& registry_;
    std::size_t limit_;
    std::map<std::pair<std::string,std::string>,CapnpMethodId> methods_;
public:
    explicit NamedCapnpServiceRouter(const CapnpServiceRegistry& registry,std::size_t limit=128)
        :registry_(registry),limit_(limit){}
    bool bind(std::string service,std::string name,CapnpMethodId method);
    bool remove(std::string_view service,std::string_view name);
    std::optional<CapnpMethodId> lookup(std::string_view service,std::string_view name)const;
    RegistryResult<Frame> dispatch(const Frame&,std::string_view service,std::string_view name,
        FrameLimits={},std::stop_token={})const;
};
}
