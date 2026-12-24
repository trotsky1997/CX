#include <cx/ipc/capnp_service_router.hpp>
#include <cassert>
int main(){
    namespace rpc=cx::model::capnp::rpc;using namespace cx::ipc;
    rpc::CapabilityTable table(1);rpc::LocalDispatcher dispatcher(table);CapnpServiceRegistry registry(dispatcher);
    NamedCapnpServiceRouter router(registry,2);
    assert(router.bind("build","compile",{1,2}));
    assert(!router.bind("build","compile",{1,3}));
    auto method=router.lookup("build","compile");assert(method&&method->method_id==2);
    assert(!router.dispatch({},"build","missing"));
    assert(router.remove("build","compile")&&!router.lookup("build","compile"));
}
