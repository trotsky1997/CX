// SPDX-License-Identifier: Apache-2.0
#include <cx/model/capnp_dynamic_path.hpp>
#include <cassert>
#include <iostream>
namespace schema=cx::model::capnp::schema;
namespace dynamic=cx::model::capnp::dynamic;
using P=dynamic::PathElement;
int main() {
    auto document=schema::parse(R"(@0xabcdef1234567890;
      struct Child { count @0 :UInt32 = 7; note @1 :Text; }
      struct Root { items @0 :List(Child); other @1 :List(UInt64); absent @2 :Child;
        union { idle @3 :Void; selected @4 :Child; }
      })");
    assert(document);
    auto layout=schema::layout_document(*document);
    assert(layout);
    auto json=cx::json::parse(R"({"items":[{"note":"one"},{"count":42,"note":"two"}],"other":[1,2,3,4,5,6,7,8],"idle":null})");
    assert(json);
    auto message=dynamic::encode(*json,*layout,"Root");
    assert(message);
    const std::vector<P> path{std::string("items"),std::size_t(1),std::string("count")};
    dynamic::Options options;options.max_values=4;
    dynamic::WireQueryStats stats;
    auto result=dynamic::query_wire(message->bytes(),*layout,"Root",path,options,&stats);
    assert(result && result->integer()==42 && stats.visited_values==4);
    const auto visits=stats.visited_values;
    options.max_values=3;
    auto limited=dynamic::query_wire(message->bytes(),*layout,"Root",path,options,&stats);
    assert(!limited && limited.error().code==dynamic::PathErrorCode::limit &&
           limited.error().element==2 && stats.visited_values==3);
    auto failure=[&](std::vector<P> path,dynamic::PathErrorCode code,std::size_t element) {
        auto r=dynamic::query_wire(message->bytes(),*layout,"Root",path);
        assert(!r && r.error().code==code && r.error().element==element);
    };
    failure({std::string("items"),std::size_t(2)},dynamic::PathErrorCode::out_of_range,1);
    failure({std::string("items"),std::size_t(0),std::string("missing")},dynamic::PathErrorCode::unknown_field,2);
    failure({std::string("absent"),std::string("count")},dynamic::PathErrorCode::missing_value,1);
    failure({std::string("selected")},dynamic::PathErrorCode::unknown_field,0);
    failure({std::string("items"),std::size_t(1),std::string("count"),std::string("next")},dynamic::PathErrorCode::wrong_kind,3);
    const std::vector<P> default_path{std::string("items"),std::size_t(0),std::string("count")};
    auto default_value=dynamic::query_wire(message->bytes(),*layout,"Root",default_path);
    assert(default_value && default_value->integer()==7);
    auto direct_existing=dynamic::decode_path(message->bytes(),*layout,"Root",path);
    assert(direct_existing && direct_existing->integer()==42);
    std::cout<<"PASS Capnp direct wire query structured errors and value visits\n"
             <<"Observed wire_bytes="<<message->size()<<" selected_value=42 selected_visits="<<visits
             <<" limited_visits="<<stats.visited_values<<" structured_path_errors=5 default_value=7\n";
}
