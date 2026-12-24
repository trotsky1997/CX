// SPDX-License-Identifier: Apache-2.0
#include <cx/model/capnp_rpc_batch.hpp>
#include <cassert>

namespace rpc=cx::model::capnp::rpc;
struct Echo final:rpc::Capability {
    std::expected<cx::Buffer,rpc::Error> call(std::uint64_t,std::uint16_t,cx::Bytes bytes,std::stop_token) override {
        return cx::Buffer::copy(bytes);
    }
};
int main() {
    rpc::ServiceRouter router(2);
    assert(router.add(7,1,std::make_shared<Echo>()));
    std::vector<rpc::BatchCall> calls;
    calls.push_back({7,1,cx::Buffer::with_size(3)});
    calls.push_back({7,2,{}});
    auto result=rpc::call_batch(router,std::move(calls));
    assert(result&&result->size()==2);
    assert((*result)[0]&&(*result)[0]->size()==3);
    assert(!(*result)[1]&&(*result)[1].error().code==rpc::ErrorCode::unsupported_method);
}

