#include <cx/model/capnp_capability_table.hpp>
#include <cassert>
using namespace cx::model::capnp::rpc;
struct Dummy:Capability{
    std::expected<cx::Buffer,Error> call(std::uint64_t,std::uint16_t,cx::Bytes,std::stop_token)override{return cx::Buffer{};}
};
int main(){
    CapabilityTable table(2);auto id=table.insert(std::make_shared<Dummy>());assert(id);
    CapabilityRefs refs(table,2,2);auto reference=refs.export_capability(1,*id);assert(reference);
    {auto lease=CapabilityReferenceLease::retain(refs,*reference);assert(lease&&lease->resolve());assert(*refs.reference_count(*reference)==2);}
    assert(*refs.reference_count(*reference)==1);assert(refs.release(*reference));assert(!refs.resolve(*reference));
}
