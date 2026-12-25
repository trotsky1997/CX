// SPDX-License-Identifier: Apache-2.0
#include <cx/model/capnp_capability_table.hpp>
#include <cassert>
#include <iostream>
#include <type_traits>
#include <utility>

using namespace cx::model::capnp::rpc;
struct Dummy:Capability {
    unsigned* destroyed;
    explicit Dummy(unsigned& count):destroyed(&count){}
    ~Dummy() override { ++*destroyed; }
    std::expected<cx::Buffer,Error> call(std::uint64_t,std::uint16_t,cx::Bytes,std::stop_token) override {
        return cx::Buffer{};
    }
};
int main(){
    static_assert(!std::is_copy_constructible_v<CapabilityReferenceLease>);
    static_assert(!std::is_copy_assignable_v<CapabilityReferenceLease>);
    static_assert(std::is_nothrow_move_constructible_v<CapabilityReferenceLease>);
    static_assert(std::is_nothrow_move_assignable_v<CapabilityReferenceLease>);
    unsigned destroyed=0;
    CapabilityTable table(2);
    CapabilityRefs refs(table,2,2); // Caller-owned refs outlive every lease.
    auto a=table.insert(std::make_shared<Dummy>(destroyed));
    auto b=table.insert(std::make_shared<Dummy>(destroyed)); assert(a&&b);
    auto ra=refs.export_capability(1,*a), rb=refs.export_capability(2,*b); assert(ra&&rb);
    assert(table.release(*a)&&table.release(*b)); // relinquish original table owners.
    assert(destroyed==0);
    {
        auto first=CapabilityReferenceLease::retain(refs,*ra), second=CapabilityReferenceLease::retain(refs,*rb);
        assert(first&&second&&first->resolve().value()==*a&&second->resolve().value()==*b);
        assert(refs.reference_count(*ra).value()==2&&refs.reference_count(*rb).value()==2);
        CapabilityReferenceLease moved=std::move(*second);
        assert(!second->resolve()&&moved.resolve().value()==*b&&refs.reference_count(*rb).value()==2);
        *first=std::move(moved); // releases first's stored lease exactly once.
        assert(!moved.resolve()&&first->resolve().value()==*b);
        assert(refs.reference_count(*ra).value()==1&&refs.reference_count(*rb).value()==2);
        assert(refs.release(*ra)&&destroyed==1);
        assert(refs.release(*rb)&&destroyed==1&&first->resolve().value()==*b);
        assert(refs.reference_count(*rb).value()==1);
    } // b's final retained logical ref, observed actual object destruction.
    assert(destroyed==2&&!refs.resolve(*rb));
    auto stale=CapabilityReferenceLease::retain(refs,*rb);
    assert(!stale&&stale.error().code==ErrorCode::invalid_capability);
    auto c=table.insert(std::make_shared<Dummy>(destroyed)); assert(c);
    auto rc=refs.export_capability(2,*c); assert(rc&&rc->generation!=rb->generation);
    assert(table.release(*c));
    {
        auto lease=CapabilityReferenceLease::retain(refs,*rc); assert(lease);
        assert(lease->resolve().value()==*c&&refs.reference_count(*rc).value()==2);
        assert(lease->release()&&lease->release()&&!lease->resolve());
        assert(refs.reference_count(*rc).value()==1&&destroyed==2);
    }
    assert(refs.release(*rc)&&destroyed==3&&refs.export_count()==0);
    std::cout<<"PASS local move-only capability lease lifecycle\n"
             <<"Observed objects_destroyed="<<destroyed<<" moved_from_empty=2"
             <<" stale_generation="<<rb->generation<<" replacement_generation="<<rc->generation
             <<" explicit_release_repeat=1 remaining_exports="<<refs.export_count()<<"\n";
}
