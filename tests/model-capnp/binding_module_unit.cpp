// SPDX-License-Identifier: Apache-2.0
#include <cstdint>
#include <iostream>
#include <stdexcept>
#include <string>
#include <utility>
#include <variant>
#include <vector>
import cx.model.capnp.binding;

namespace cp=cx::model::capnp;
struct Child {
    std::uint32_t score=7;
    std::string name;
    static constexpr auto cx_capnp() {
        return cp::wire_schema({1,1},
            cp::scalar_field(0,0,cx::model::field<&Child::score>("score").range(0,100),7U),
            cp::pointer_field(1,0,cx::model::field<&Child::name>("name").length(1,32)));
    }
    bool operator==(const Child&) const=default;
};
struct Record {
    std::uint64_t id=42;
    std::string title;
    std::vector<Child> children;
    static constexpr auto cx_capnp() {
        return cp::wire_schema({1,2},
            cp::scalar_field(0,0,cx::model::field<&Record::id>("id"),std::uint64_t{42}),
            cp::pointer_field(1,0,cx::model::field<&Record::title>("title").length(1,32)),
            cp::pointer_field(2,1,cx::model::field<&Record::children>("children").length(0,4)));
    }
    bool operator==(const Record&) const=default;
};
static void require(bool v,const char* reason){if(!v)throw std::runtime_error(reason);}
int main(){
    const Record original{42,"aggregate",{{7,"one"},{10,"two"}}};
    std::size_t bytes=0,rows=0,owned=0;
    for(bool packed:{false,true}){
        cp::CodecOptions options;options.packed=packed;
        auto surviving=[&]{
            auto encoded=cp::encode_model(original,options);
            require(bool(encoded),"typed encoding");bytes+=encoded->size();
            auto decoded=cp::decode_model<Record>(encoded->bytes(),options);
            require(decoded&&*decoded==original,"typed roundtrip");
            // Inspect the actual unpacked message independent from typed decoding.
            auto wire_frame=packed?cp::unpack(encoded->bytes()).value():encoded->clone();
            auto read=cp::Reader::parse(wire_frame);
            require(bool(read),"wire frame");
            auto root=read->root().as_struct();
            require(root&&root->scalar<std::uint64_t>(0).value()==0&&root->scalar<std::uint64_t>(0,42).value()==42,"default XOR");
            auto list=root->pointer(1).as_list();
            require(list&&list->size()==2&&list->element_size()==cp::ElementSize::composite,"real structure list");
            auto first=list->structure(0),second=list->structure(1);
            require(first&&second&&first->scalar<std::uint32_t>(0).value()==0&&second->scalar<std::uint32_t>(0,7).value()==10,"independent child defaults");
            require(first->pointer(0).text().value()=="one"&&second->pointer(0).text().value()=="two","independent Text");
            rows+=list->size();
            return std::move(*decoded);
        }();
        require(surviving==original,"owning model beyond input");
        ++owned;
    }
    auto rejected=cp::encode_model(Record{42,"",{{101,""}}});
    require(!rejected&&rejected.error().errors.size()>=3,"aggregate field validation");
    require(std::get<std::string>(rejected.error().errors.front().loc.front())=="title","ordinary error path");
    cp::CodecOptions limited;limited.model.max_errors=1;
    auto bounded=cp::encode_model(Record{42,"",{{101,""}}},limited);
    require(!bounded&&bounded.error().errors.size()==1&&bounded.error().truncated,"explicit max errors");
    std::cout<<"PASS public cx.model.capnp.binding typed aggregate module\n"
             <<"Observed transport_bytes="<<bytes<<" native_composite_rows="<<rows
             <<" owning_models="<<owned<<" aggregate_errors="<<rejected.error().errors.size()
             <<" bounded_errors="<<bounded.error().errors.size()<<" default_xor=0\n";
}
