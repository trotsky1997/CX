#include <cx/ipc/local_service_registration.hpp>
#include <cassert>
namespace rpc=cx::model::capnp::rpc;
struct Echo final:rpc::Capability {
    std::expected<cx::Buffer,rpc::Error> call(std::uint64_t,std::uint16_t,cx::Bytes input,std::stop_token)override{
        return cx::Buffer::copy(input);
    }
};
int main(){
    using namespace cx::ipc;
    LocalCapnpService service(2);
    auto echo=std::make_shared<Echo>();
    assert(service.add("local","echo",{1,0},echo));
    assert(!service.add("local","echo",{1,1},echo));
    assert(service.lookup("local","echo")->interface_id==1);
    assert(!service.lookup("local","other"));
}
