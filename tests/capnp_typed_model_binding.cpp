// SPDX-License-Identifier: Apache-2.0
#include <cx/model.hpp>
#include <cx/model/capnp_model_aliases.hpp>
#include <cx/model/capnp_dynamic_read.hpp>
#include <cassert>
#include <iostream>

namespace schema=cx::model::capnp::schema;
namespace dynamic=cx::model::capnp::dynamic;

struct Entry {
    std::uint32_t count=0;
    std::string title;
    static constexpr auto cx_fields() {
        return std::tuple{cx::model::field<&Entry::count>("count"),cx::model::field<&Entry::title>("title")};
    }
};

int main() {
    constexpr std::uint64_t id=0xabcddcba12345678ULL;
    auto binding=schema::bind_model_fields<Entry>({"Entry",id},
        schema::field_model<&Entry::title>(1,schema::Type{"Text",{}},{"name"}),
        schema::field_model<&Entry::count>(0,schema::Type{"UInt32",{}},{"number"},"7"));
    assert(binding && binding->root=="Entry" && binding->document.file_id==id && binding->layout.file_id==id);
    assert(binding->layout.structures[0].fields[0].name=="count" &&
           binding->layout.structures[0].fields[0].default_value.bits==7);
    assert(binding->alias_to_field.at("name")=="title");
    std::size_t messages=0, wire_bytes=0, defaults_observed=0, explicit_observed=0;
    for(auto input_text : {R"({"name":"first"})",R"({"title":"second","number":9})"}) {
        auto input=cx::json::parse(input_text);
        assert(input);
        auto bytes=schema::encode_model_with_aliases(*input,*binding);
        assert(bytes && !bytes->bytes().empty());
        ++messages;
        wire_bytes+=bytes->bytes().size();
        auto decoded=dynamic::decode(bytes->bytes(),binding->layout,binding->root);
        assert(decoded && !decoded->as<cx::json::object>().contains("name"));
        if(input->as<cx::json::object>().contains("name")) {
            assert(decoded->at("title").string()=="first" && decoded->at("count").integer()==7);
            ++defaults_observed;
        } else {
            assert(decoded->at("title").string()=="second" && decoded->at("count").integer()==9);
            ++explicit_observed;
        }
    }
    auto conflict=cx::json::parse(R"({"title":"canonical","name":"alias"})");
    assert(conflict);
    auto rejected=schema::encode_model_with_aliases(*conflict,*binding);
    assert(!rejected && rejected.error().code==dynamic::ErrorCode::duplicate_field &&
           rejected.error().path=="$[\"title\"]");
    auto incomplete=schema::bind_model_fields<Entry>({"Entry",id});
    assert(!incomplete && incomplete.error().size()==2);
    auto invalid=schema::bind_model_fields<Entry>({"Entry",id},
        schema::field_options<&Entry::count>(0),schema::field_model<&Entry::title>(1,schema::Type{"Missing",{}}));
    assert(!invalid && !invalid.error().empty());
    assert(invalid.error()[0].error.message.find("Unresolved schema type")!=std::string::npos);
    assert(messages==2 && wire_bytes>0 && defaults_observed==1 && explicit_observed==1);
    std::cout << "PASS Capnp owning typed descriptor binding alias/default dynamic roundtrip\n"
              << "Observed messages=" << messages << " wire_bytes=" << wire_bytes
              << " defaults=" << defaults_observed << " explicit=" << explicit_observed
              << " rejected_alias_path=" << rejected.error().path << '\n';
}
