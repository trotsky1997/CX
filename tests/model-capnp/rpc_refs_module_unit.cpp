// SPDX-License-Identifier: Apache-2.0
#include <cstdint>
#include <expected>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <stop_token>
import cx.model.capnp.rpc;

namespace cp=cx::model::capnp;
namespace rpc=cx::model::capnp::rpc;
struct Number {
    std::uint32_t value{};
    static constexpr auto cx_capnp(){
        return cp::wire_schema({1,0},cp::scalar_field(0,0,cx::model::field<&Number::value>("value")));
    }
};
static void require(bool condition,const char* reason){
    if(!condition)throw std::runtime_error(reason);
}
int main(){
    constexpr std::uint64_t iface=7;
    unsigned calls=0;
    auto make=[&]{
        return rpc::make_service_method<iface,1,Number,Number>(
            [&](Number request,std::stop_token)->std::expected<Number,rpc::Error>{
                ++calls;return Number{request.value+1};
            });
    };
    rpc::CapabilityTable table(1);
    rpc::CapabilityRefs refs(table,1,1);
    auto method=make();
    std::weak_ptr<rpc::Capability> first_owner=method;
    auto cap=table.insert(method);require(bool(cap),"first capability");
    method.reset();
    auto imported=refs.import_capability(3,*cap,2),exported=refs.export_capability(3,*cap);
    require(imported&&exported&&refs.import_count()==1&&refs.export_count()==1,"direction-scoped same local ID");
    require(refs.lookup(rpc::ReferenceDirection::import_,3).value()==*imported&&refs.lookup(rpc::ReferenceDirection::export_,3).value()==*exported,"exact reference lookup");
    require(refs.reference_count(*imported).value()==2&&refs.reference_count(*exported).value()==1,"logical counts");
    require(bool(table.release(*cap))&&!first_owner.expired(),"connection retains target");
    require(bool(refs.retain(*imported))&&refs.reference_count(*imported).value()==3,"retain logical owner");
    require(bool(refs.release(*imported,3))&&!first_owner.expired(),"other direction keeps target");
    auto stale=refs.resolve(*imported);
    require(!stale&&stale.error().code==rpc::ErrorCode::invalid_capability,"released reference not resolvable");
    // An ordinary currently held local reference dispatches a typed request.
    rpc::LocalDispatcher dispatcher(table);
    auto current=refs.resolve(*exported);require(bool(current),"live local reference");
    auto input=cp::encode_model(Number{41});require(bool(input),"native request");
    auto response=dispatcher.dispatch(*current,iface,1,input->bytes());
    require(bool(response),"native local dispatch");
    auto answer=cp::decode_model<Number>(response->bytes());
    require(answer&&answer->value==42&&calls==1,"actual native owned answer");
    require(bool(refs.release(*exported))&&first_owner.expired(),"last binding releases object");
    auto replacement=make();
    std::weak_ptr<rpc::Capability> replacement_owner=replacement;
    auto next=table.insert(replacement);require(bool(next),"new local object");replacement.reset();
    auto rebound=refs.import_capability(3,*next);
    require(rebound&&rebound->generation!=imported->generation,"same local ID new generation");
    require(!refs.resolve(*imported)&&refs.resolve(*rebound).value()==*next,"old and new references remain distinct");
    require(bool(table.release(*next))&&!replacement_owner.expired(),"replacement table ownership");
    refs.close();refs.close();
    require(refs.closed()&&refs.import_count()==0&&refs.export_count()==0&&replacement_owner.expired(),"close releases remaining owner");
    require(answer->value==42,"owning result survives capability closure");
    std::cout<<"PASS public cx.model.capnp.rpc reference lifecycle module\n"
             <<"Observed imported_exported=2 logical_retain_count=3 dispatch_calls="<<calls
             <<" owned_after_close="<<answer->value<<" old_generation="<<imported->generation
             <<" new_generation="<<rebound->generation<<" distinct_objects_released=2 final_refs=0\n";
}
