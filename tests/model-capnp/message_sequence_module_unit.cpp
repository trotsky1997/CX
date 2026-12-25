// SPDX-License-Identifier: Apache-2.0
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <stdexcept>
#include <type_traits>
#include <utility>
#include <vector>
import cx.model.capnp;

namespace wire=cx::model::capnp;
static void require(bool condition,const char* message) {
    if(!condition) throw std::runtime_error(message);
}
static auto frame(std::uint64_t value,bool packed) {
    wire::Builder builder;
    auto root=builder.root().init_struct({1,0});
    require(bool(root)&&bool(root->set_scalar<std::uint64_t>(0,value)),"module builder scalar");
    auto message=builder.finish();
    require(bool(message),"module frame");
    if(packed) {
        auto compressed=wire::pack(message->bytes());
        require(bool(compressed),"module packing");
        return std::move(*compressed);
    }
    return std::move(*message);
}
static auto join(const auto& a,const auto& b,bool partial=false) {
    using Buffer=std::remove_cvref_t<decltype(a)>;
    auto av=a.bytes(),bv=b.bytes();
    if(partial) bv=bv.first(bv.size()-1);
    std::vector<std::byte> bytes(av.begin(),av.end());
    bytes.insert(bytes.end(),bv.begin(),bv.end());
    // Infer the owning transport type through exported Builder; no Capnp headers.
    return Buffer::copy(bytes);
}
static std::uint64_t scalar(const auto& buffer) {
    auto reader=wire::Reader::parse(buffer);
    require(bool(reader),"module reader");
    auto root=reader->root().as_struct();
    require(bool(root),"module reader root");
    auto v=root->template scalar<std::uint64_t>(0);
    require(bool(v),"module reader value");
    return *v;
}
int main() {
    unsigned frames=0,partial=0,limits=0,owned=0;
    for(bool packed:{false,true}) {
        auto first=frame(123,packed),second=frame(456,packed);
        {
            wire::MessageSequence sequence(join(first,second),packed,{},2);
            auto a=sequence.next(), b=sequence.next();
            require(a&&*a&&b&&*b&&scalar(**a)==123&&scalar(**b)==456,"module two frame values");
            auto end=sequence.next();
            require(end&&!*end&&sequence.count()==2&&sequence.retained_bytes()==0,"module clean EOF");
            frames+=2;
        }
        auto survivor=[&] {
            wire::MessageSequence sequence(join(first,second,true),packed);
            auto a=sequence.next();
            require(a&&*a&&sequence.count()==1,"module partial first success");
            auto end=sequence.next();
            require(!end&&end.error().kind==(packed?wire::ErrorCode::invalid_packed:wire::ErrorCode::truncated),"module partial final diagnostic");
            require(sequence.retained_bytes()==0,"module partial terminal release");
            ++partial;
            return std::move(**a);
        }();
        require(scalar(survivor)==123,"module owning result"); ++owned;
        {
            wire::MessageSequence sequence(join(first,second),packed,{},1);
            auto a=sequence.next();
            auto end=sequence.next();
            require(a&&*a&&scalar(**a)==123&&!end&&end.error().kind==wire::ErrorCode::limit&&sequence.count()==1,"module count limit");
            ++limits;
        }
    }
    require(frames==4&&partial==2&&limits==2&&owned==2,"module workflow counts");
    std::cout<<"PASS public cx.model.capnp MessageSequence import workflow\n"
             <<"Observed frames="<<frames<<" partial="<<partial<<" limits="<<limits<<" owned="<<owned<<"\n";
}
