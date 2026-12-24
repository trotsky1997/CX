#pragma once
#include "capnp_rpc_refs.hpp"
#include <utility>
namespace cx::model::capnp::rpc {
// A retained logical reference to one connection-local capability. The
// connection's reference table outlives its leases.
class CapabilityReferenceLease {
    CapabilityRefs* refs_=nullptr;
    RemoteCapabilityRef reference_{};
    CapabilityReferenceLease(CapabilityRefs& refs,RemoteCapabilityRef ref):refs_(&refs),reference_(ref){}
public:
    CapabilityReferenceLease()=default;
    CapabilityReferenceLease(const CapabilityReferenceLease&)=delete;
    CapabilityReferenceLease& operator=(const CapabilityReferenceLease&)=delete;
    CapabilityReferenceLease(CapabilityReferenceLease&& other)noexcept:
        refs_(std::exchange(other.refs_,nullptr)),reference_(other.reference_){}
    CapabilityReferenceLease& operator=(CapabilityReferenceLease&& other)noexcept{
        if(this!=&other){release_noexcept();refs_=std::exchange(other.refs_,nullptr);reference_=other.reference_;}
        return *this;
    }
    ~CapabilityReferenceLease(){release_noexcept();}
    static std::expected<CapabilityReferenceLease,Error> retain(CapabilityRefs& refs,RemoteCapabilityRef ref){
        auto retained=refs.retain(ref);
        if(!retained)return std::unexpected(retained.error());
        return CapabilityReferenceLease(refs,ref);
    }
    std::expected<CapabilityId,Error> resolve()const{
        return refs_?refs_->resolve(reference_):std::unexpected(Error{ErrorCode::invalid_capability,"Empty capability lease"});
    }
    std::expected<void,Error> release(){
        if(!refs_)return {};
        auto result=refs_->release(reference_);
        if(result)refs_=nullptr;
        return result;
    }
private:
    void release_noexcept()noexcept{if(refs_){(void)refs_->release(reference_);refs_=nullptr;}}
};
}
