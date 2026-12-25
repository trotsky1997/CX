// SPDX-License-Identifier: Apache-2.0
#include <cx/model/capnp_model.hpp>
#include <cassert>
#include <iostream>
#include <set>
namespace cp=cx::model::capnp;
namespace wire=cx::model::capnp::impl;
namespace cm=cx::model;
template<bool Checked> struct Record {
    std::uint32_t count=7;
    std::uint32_t code=0;
    std::string name;
    std::vector<std::uint16_t> items;
    static constexpr auto cx_capnp() {
        auto count_rule=cm::field<&Record::count>("count");
        auto name_rule=cm::field<&Record::name>("name");
        auto item_rule=cm::field<&Record::items>("items");
        if constexpr(Checked) {
            count_rule=count_rule.range(1,100);
            name_rule=name_rule.length(1,32);
            item_rule=item_rule.length(1,4);
        }
        return cp::wire_schema({1,2},
            cp::pointer_field(2,1,name_rule),
            cp::scalar_field(0,32,count_rule,std::uint32_t{7}),
            cp::pointer_field(3,0,item_rule),
            cp::scalar_field(1,0,cm::field<&Record::code>("code")));
    }
    static constexpr auto cx_fields() {return cx_capnp().model_fields();}
};
struct Duplicate {
    std::uint32_t left{},right{};
    static constexpr auto cx_capnp() {
        return cp::wire_schema({1,0},cp::scalar_field(0,0,cm::field<&Duplicate::left>("left")),
                                    cp::scalar_field(0,0,cm::field<&Duplicate::right>("right")));
    }
};
int main() {
    using Checked=Record<true>;
    const auto schema=Checked::cx_capnp();
    assert(std::get<0>(schema.fields).ordinal==2 && std::get<0>(schema.fields).slot==1);
    assert(std::get<1>(schema.fields).ordinal==0 && std::get<1>(schema.fields).slot==32);
    assert(std::get<2>(schema.fields).ordinal==3 && std::get<2>(schema.fields).slot==0);
    assert(std::get<3>(schema.fields).ordinal==1 && std::get<3>(schema.fields).slot==0);
    std::optional<Checked> owned;
    std::size_t wire_bytes=0,wire_slots=0;
    {
        const Checked original{7,29,"owned",{11,22}};
        auto encoded=cp::encode_model(original);
        assert(encoded);
        auto native=wire::Reader::parse(*encoded);
        assert(native);
        auto root=native->root().as_struct();
        assert(root && *root->scalar<std::uint32_t>(32)==0 && *root->scalar<std::uint32_t>(32,7)==7 &&
               *root->scalar<std::uint32_t>(0)==29 && *root->pointer(1).text()=="owned");
        auto list=root->pointer(0).as_list();
        assert(list && list->element_size()==wire::ElementSize::two_bytes && list->size()==2 &&
               *list->scalar<std::uint16_t>(0)==11 && *list->scalar<std::uint16_t>(1)==22);
        wire_bytes=encoded->size();wire_slots=4;
        auto decoded=cp::decode_model<Checked>(encoded->bytes());
        assert(decoded);owned=std::move(*decoded);
    }
    assert(owned && owned->name=="owned" && owned->items.size()==2 && owned->count==7);
    auto invalid=cp::encode_model(Checked{0,29,"",{}});
    assert(!invalid);
    auto errors=[](const cm::impl::validation_error& e) {
        std::set<std::string> locations;
        for(const auto& issue:e.errors) locations.insert(std::get<std::string>(issue.loc.at(0)));
        assert(locations==std::set<std::string>({"count","items","name"}));
        return e.errors.size();
    };
    auto encode_errors=errors(invalid.error());
    auto raw=cp::encode_model(Record<false>{0,29,"",{}});
    assert(raw);
    auto invalid_decode=cp::decode_model<Checked>(raw->bytes());
    assert(!invalid_decode);
    auto decode_errors=errors(invalid_decode.error());
    auto json=cm::validate_json<Checked>(R"({"count":0,"code":29,"name":"","items":[]})");
    assert(!json);
    auto json_errors=errors(json.error());
    auto malformed_descriptor=cp::encode_model(Duplicate{});
    assert(!malformed_descriptor);
    std::set<std::string> descriptor_codes;
    for(const auto& error:malformed_descriptor.error().errors)descriptor_codes.insert(error.type);
    assert(descriptor_codes.contains("capnp_ordinal") && descriptor_codes.contains("capnp_layout"));
    std::cout<<"PASS Capnp explicit ordinal slots and owning model multi-rule conversion\n"
             <<"Observed wire_bytes="<<wire_bytes<<" wire_slots="<<wire_slots
             <<" encode_errors="<<encode_errors<<" decode_errors="<<decode_errors
             <<" json_errors="<<json_errors<<" descriptor_error_codes="<<descriptor_codes.size()<<" owning_models=1\n";
}
