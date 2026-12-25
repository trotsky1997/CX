// SPDX-License-Identifier: Apache-2.0
#include <cx/model/capnp_dynamic_path.hpp>
#include <cassert>
#include <iostream>
namespace schema=cx::model::capnp::schema;
namespace dynamic=cx::model::capnp::dynamic;
namespace wire=cx::model::capnp::impl;
using P=dynamic::PathElement;
int main() {
    std::optional<cx::json::value> union_owned,list_owned,element_owned;
    std::size_t bytes=0,scalar_visits=0,union_visits=0,element_visits=0,list_visits=0,limited_visits=0;
    {
        auto document=schema::parse(R"(@0xabcdef1234567890;
          struct Child { count @0 :UInt32 = 7; note @1 :Text; }
          struct Root { items @0 :List(Child); unrelated @1 :List(UInt64);
            union { idle @2 :Void; selected @3 :Child; }
          })");
        assert(document);
        auto layout=schema::layout_document(*document);assert(layout);
        auto json=cx::json::parse(R"({"items":[{"note":"first"},{"count":9,"note":"second"}],"unrelated":[1,2,3,4,5,6,7,8,9,10],"selected":{"count":42,"note":"active"}})");
        assert(json);
        auto frame=dynamic::encode(*json,*layout,"Root");assert(frame);
        bytes=frame->size();
        const auto& root_layout=layout->structures.back();
        assert(root_layout.name=="Root" && root_layout.discriminant_bit_offset && root_layout.fields[3].discriminant);
        auto reader=wire::Reader::parse(*frame);assert(reader);
        auto root=reader->root().as_struct();assert(root);
        assert(*root->scalar<std::uint16_t>(*root_layout.discriminant_bit_offset)==*root_layout.fields[3].discriminant);
        auto selected_wire=root->pointer(root_layout.fields[3].pointer_index).as_struct();assert(selected_wire);
        assert(*selected_wire->scalar<std::uint32_t>(0,7)==42);
        auto list_wire=root->pointer(root_layout.fields[0].pointer_index).as_list();
        assert(list_wire && list_wire->element_size()==wire::ElementSize::composite && list_wire->size()==2);
        auto query=[&](std::vector<P> path,std::size_t budget,std::size_t& visits) {
            dynamic::Options opts;opts.max_values=budget;
            dynamic::WireQueryStats stats;
            auto value=dynamic::query_wire(frame->bytes(),*layout,"Root",path,opts,&stats);
            assert(value && stats.visited_values==budget);visits=stats.visited_values;
            return std::move(*value);
        };
        auto scalar=query({std::string("selected"),std::string("count")},3,scalar_visits);
        assert(scalar.integer()==42);
        union_owned=query({std::string("selected")},4,union_visits);
        element_owned=query({std::string("items"),std::size_t(1)},5,element_visits);
        list_owned=query({std::string("items")},8,list_visits);
        dynamic::Options opts;opts.max_values=3;dynamic::WireQueryStats stats;
        const std::vector<P> union_path{std::string("selected")};
        auto limited=dynamic::query_wire(frame->bytes(),*layout,"Root",union_path,opts,&stats);
        assert(!limited && limited.error().code==dynamic::PathErrorCode::limit &&
               limited.error().element==0 && stats.visited_values==3);
        limited_visits=stats.visited_values;
        auto reject=[&](std::vector<P> path,dynamic::PathErrorCode code,std::size_t index) {
            auto value=dynamic::query_wire(frame->bytes(),*layout,"Root",path);
            assert(!value && value.error().code==code && value.error().element==index);
        };
        reject({std::string("idle")},dynamic::PathErrorCode::unknown_field,0);
        reject({std::string("items"),std::size_t(2)},dynamic::PathErrorCode::out_of_range,1);
        reject({std::string("selected"),std::string("count"),std::string("child")},dynamic::PathErrorCode::wrong_kind,2);
        auto original=dynamic::decode_path(frame->bytes(),*layout,"Root",union_path);
        assert(original && original->at("note").string()=="active");
    }
    assert(union_owned && union_owned->at("count").integer()==42 && union_owned->at("note").string()=="active" &&
           union_owned->as<cx::json::object>().size()==2);
    assert(element_owned && element_owned->at("count").integer()==9 && element_owned->at("note").string()=="second");
    assert(list_owned && list_owned->as<cx::json::array>().size()==2 &&
           list_owned->as<cx::json::array>()[0].at("count").integer()==7);
    std::cout<<"PASS Capnp direct wire active union and structure list subtree selection\n"
             <<"Observed wire_bytes="<<bytes<<" scalar_visits="<<scalar_visits
             <<" union_subtree_visits="<<union_visits<<" element_subtree_visits="<<element_visits
             <<" list_subtree_visits="<<list_visits<<" limited_visits="<<limited_visits
             <<" stable_path_errors=3 owning_subtrees=3\n";
}
