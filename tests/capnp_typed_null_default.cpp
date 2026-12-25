// SPDX-License-Identifier: Apache-2.0
#include <cx/model.hpp>
#include <cx/model/capnp_model_aliases.hpp>
#include <cassert>
#include <iostream>
namespace schema=cx::model::capnp::schema;
namespace wire=cx::model::capnp::impl;
struct Child {
    std::uint32_t count=0;
    static constexpr auto cx_fields() {
        return std::tuple{cx::model::field<&Child::count>("count")};
    }
};
struct Parent {
    std::optional<Child> child;
    std::optional<std::string> note;
    static constexpr auto cx_fields() {
        return std::tuple{cx::model::field<&Parent::child>("child"),cx::model::field<&Parent::note>("note")};
    }
};
int main() {
    constexpr std::uint64_t id=0xabcdef1234567890ULL;
    auto child=schema::describe_model_fields<Child>({"Child",id},schema::field_options<&Child::count>(0));
    auto root=schema::describe_model_fields<Parent>({"Parent",id},
        schema::field_model<&Parent::child>(0,{"Child",{}}),schema::field_options<&Parent::note>(1));
    auto binding=schema::bind_model_descriptions(root,{child});
    assert(binding);
    auto bad_child=schema::describe_model_fields<Parent>({"Parent",id},
        schema::field_model<&Parent::child>(0,{"Child",{}},{},"(count = 9)"),
        schema::field_options<&Parent::note>(1));
    auto bad_note=schema::describe_model_fields<Parent>({"Parent",id},
        schema::field_model<&Parent::child>(0,{"Child",{}}),
        schema::field_options<&Parent::note>(1,"\"default\""));
    assert(!bad_child.document && bad_child.errors.size()==1 && bad_child.errors[0].field=="child");
    assert(!bad_note.document && bad_note.errors.size()==1 && bad_note.errors[0].field=="note");
    std::size_t bytes=0, null_pointers=0, present_pointers=0;
    for(const auto& original : {Parent{},Parent{Child{0},std::string{}}}) {
        auto encoded=schema::encode_typed_model(original,*binding);
        assert(encoded);
        auto decoded=schema::decode_typed_model<Parent>(encoded->bytes(),*binding);
        assert(decoded && decoded->child.has_value()==original.child.has_value() && decoded->note==original.note);
        if(original.child)assert(decoded->child->count==0);
        auto reader=wire::Reader::parse(*encoded);
        assert(reader);
        auto record=reader->root().as_struct();
        assert(record);
        for(std::size_t index=0;index<2;++index) {
            assert(record->pointer(index).is_null()==!original.child.has_value());
            if(record->pointer(index).is_null())++null_pointers; else ++present_pointers;
        }
        bytes+=encoded->bytes().size();
    }
    assert(null_pointers==2 && present_pointers==2);
    std::cout<<"PASS Capnp optional named pointer distinguishes absence from present defaults\n"
             <<"Observed wire_bytes="<<bytes<<" null_pointers="<<null_pointers<<" present_pointers="<<present_pointers
             <<" explicit_default_errors=2\n";
}
