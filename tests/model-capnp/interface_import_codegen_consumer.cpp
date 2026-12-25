// SPDX-License-Identifier: Apache-2.0
#include "generated_imported_interface.hpp"
#include <cassert>
#include <cstdint>
#include <iostream>
#include <utility>

namespace cp=cx::model::capnp;
using Api=sample::Service;
int main(){
    static_assert(Api::call_ordinal==0);
    Api::call_Request request;
    request.items.resize(2);
    request.items[0].value=17;request.items[1].value=25;
    auto bytes=cp::encode_model(request);assert(bytes);
    auto reader=cp::Reader::parse(*bytes);assert(reader);
    auto root=reader->root().as_struct();assert(root);
    auto rows=root->pointer(0).as_list();
    assert(rows&&rows->size()==2&&rows->element_size()==cp::ElementSize::composite);
    auto a=rows->structure(0),b=rows->structure(1);
    assert(a&&b&&a->scalar<std::uint32_t>(0).value()==17&&b->scalar<std::uint32_t>(0).value()==25);
    auto owned=cp::decode_model<Api::call_Request>(bytes->bytes());assert(owned);
    const auto request_bytes=bytes->size();
    Api::call_Results result;
    result.accepted=static_cast<decltype(result.accepted)>(1);
    auto response=cp::encode_model(result);assert(response);
    auto response_reader=cp::Reader::parse(*response);assert(response_reader);
    auto response_root=response_reader->root().as_struct();
    assert(response_root&&response_root->scalar<std::uint16_t>(0).value()==1);
    auto decoded=cp::decode_model<Api::call_Results>(response->bytes());assert(decoded);
    const auto response_bytes=response->size();
    // Stop using borrowing Reader views before releasing the original input buffers.
    bytes->clear();response->clear();
    assert(owned->items.size()==2&&owned->items[0].value+owned->items[1].value==42);
    assert(static_cast<std::uint16_t>(decoded->accepted)==1);
    std::cout<<"PASS actual generated imported request/result consumer\n"
             <<"Observed request_bytes="<<request_bytes<<" response_bytes="<<response_bytes
             <<" imported_rows="<<owned->items.size()<<" values=17,25 enum_ordinal=1 owning_after_release=2\n";
}
