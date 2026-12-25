// SPDX-License-Identifier: Apache-2.0
#include <cx/model.hpp>
#include <cx/model/capnp_model_aliases.hpp>
#include <cx/model/capnp_schema_emit.hpp>
#include <cassert>
#include <fstream>
#include <iostream>
namespace schema = cx::model::capnp::schema;
struct Child {
    std::uint32_t id;
    std::string label;
    static constexpr auto cx_fields() {
        return std::tuple{cx::model::field<&Child::label>("label"), cx::model::field<&Child::id>("id")};
    }
};
struct Parent {
    Child item;
    std::vector<Child> children;
    static constexpr auto cx_fields() {
        return std::tuple{cx::model::field<&Parent::children>("children"), cx::model::field<&Parent::item>("item")};
    }
};
int main(int argc, char** argv) {
    assert(argc == 2);
    constexpr std::uint64_t id = 0xabcdef1234567890ULL;
    auto parent = schema::describe_model_fields<Parent>({"Parent",id},
        schema::field_model<&Parent::item>(0,{"Child",{}},{"legacyItem"}),
        schema::field_model<&Parent::children>(1,{"List",{{"Child",{}}}},{"legacyChildren"}));
    auto child = schema::describe_model_fields<Child>({"Child",id},
        schema::field_model<&Child::id>(0,{"UInt32",{}},{},"7"),
        schema::field_options<&Child::label>(1));
    auto binding = schema::bind_model_descriptions(parent,{child});
    assert(binding && binding->layout.structures.size()==2 && binding->alias_to_field.size()==2);
    assert(binding->alias_to_field.at("legacyItem")=="item" &&
           binding->alias_to_field.at("legacyChildren")=="children");
    auto incomplete = schema::describe_model_fields<Parent>({"Parent",id},
        schema::field_model<&Parent::item>(0,{"Child",{}},{"legacyItem"}),
        schema::field_model<&Parent::item>(1,{"Child",{}}));
    assert(!incomplete.document && incomplete.errors.size()>=2);
    auto duplicate = schema::describe_model_fields<Parent>({"Parent",id},
        schema::field_model<&Parent::item>(0,{"Child",{}}),
        schema::field_model<&Parent::children>(0,{"List",{{"Child",{}}}}));
    assert(!duplicate.document && !duplicate.errors.empty());
    auto text = schema::emit(binding->document);
    assert(text);
    assert(text->find("item @0 :Child")!=std::string::npos &&
           text->find("children @1 :List(Child)")!=std::string::npos &&
           text->find("id @0 :UInt32 = 7")!=std::string::npos);
    auto fresh = schema::parse(*text);
    assert(fresh && fresh->file_id==id);
    std::ofstream file(argv[1]); file << *text; file.close(); assert(file);
    std::cout << "descriptor_schema_bytes=" << text->size() << " layouts=2 aliases=2"
              << " duplicate_missing_errors=" << incomplete.errors.size()+duplicate.errors.size()
              << " explicit_nested_overrides=2 default=7\n";
}
