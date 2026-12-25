// SPDX-License-Identifier: Apache-2.0
#include <cx/model.hpp>
#include <cassert>
#include <iostream>
#include <variant>
#include <vector>

namespace model=cx::model;
namespace json=cx::json;
using Choice=std::variant<int,int,std::monostate,std::string>;
struct Tree {
    Choice value;
    std::variant<std::monostate,std::vector<Tree>> children;
    static constexpr auto cx_fields(){
        return model::fields(model::field<&Tree::value>("value"),model::field<&Tree::children>("children"));
    }
};
static bool issue(const model::validation_error& error,const std::string& code,const model::location& path){
    for(const auto& e:error.errors) if(e.type==code&&e.loc==path)return true;
    return false;
}
int main(){
    std::string source=R"({"value":{"index":1,"value":17},"children":{"index":1,"value":[{"value":{"index":0,"value":17},"children":{"index":0,"value":null}},{"value":{"index":2,"value":null},"children":{"index":0,"value":null}},{"value":{"index":3,"value":"owned"},"children":{"index":0,"value":null}}]}})";
    auto result=model::validate_json<Tree>(source);assert(result);
    source.clear();
    auto& nodes=std::get<1>(result->children);
    assert(result->value.index()==1&&std::get<1>(result->value)==17&&nodes.size()==3);
    assert(nodes[0].value.index()==0&&std::get<0>(nodes[0].value)==17);
    assert(nodes[1].value.index()==2&&nodes[1].children.index()==0);
    assert(nodes[2].value.index()==3&&std::get<3>(nodes[2].value)=="owned");
    auto serialized=model::dump_json(*result);assert(serialized);
    auto actual=json::parse(*serialized);assert(actual);
    assert(actual->at("value").at("index").integer()==1);
    auto round=model::validate_json<Tree>(*serialized);assert(round);
    const auto& children=std::get<1>(round->children);
    assert(round->value.index()==1&&children[0].value.index()==0&&children[1].value.index()==2&&children[2].value.index()==3);
    auto schema=model::schema<Choice>();
    const auto& branches=schema.as<json::impl::object>().at("oneOf").as<json::impl::array>();
    assert(branches.size()==4);
    for(std::size_t i=0;i<branches.size();++i){
        const auto& branch=branches[i].as<json::impl::object>();
        const auto& properties=branch.at("properties").as<json::impl::object>();
        const auto& tag=properties.at("index").as<json::impl::object>().at("const");
        assert((tag.is<std::uint64_t>()?tag.as<std::uint64_t>():static_cast<std::uint64_t>(tag.as<std::int64_t>()))==i);
        assert(branch.at("required").as<json::impl::array>().size()==2&&!branch.at("additionalProperties").as<bool>());
    }
    const auto& monostate=branches[2].as<json::impl::object>().at("properties").as<json::impl::object>().at("value").as<json::impl::object>();
    assert(monostate.at("type").string()=="null");
    auto recursive_schema=model::schema_json<Tree>();
    assert(recursive_schema.find("\"$ref\"")!=std::string::npos&&recursive_schema.find("\"oneOf\"")!=std::string::npos);
    auto invalid=model::validate_json<Tree>(R"({"value":{"index":4,"value":0},"children":{"index":1,"value":[{"value":{"index":0,"value":"wrong"},"children":{"index":0,"value":null}}]}})");
    assert(!invalid);
    assert(issue(invalid.error(),"variant_index",{std::string("value"),std::string("index")}));
    assert(issue(invalid.error(),"int_type",{std::string("children"),std::string("value"),std::size_t(0),std::string("value"),std::string("value")}));
    auto missing=model::validate_json<Choice>(R"({})");
    assert(!missing&&issue(missing.error(),"missing",{std::string("index")})&&issue(missing.error(),"missing",{std::string("value")}));
    auto wrong_null=model::validate_json<Choice>(R"({"index":2,"value":false})");
    assert(!wrong_null&&issue(wrong_null.error(),"null_type",{std::string("value")}));
    std::cout<<"PASS native indexed variant owning recursive model workflow\n"
             <<"Observed json_bytes="<<serialized->size()<<" schema_branches="<<branches.size()
             <<" recursive_schema_bytes="<<recursive_schema.size()<<" duplicate_indices=0,1"
             <<" monostate_index=2 owning_text="<<std::get<3>(children[2].value)
             <<" recursive_children="<<children.size()<<" nested_errors="<<invalid.error().errors.size()
             <<" missing_errors="<<missing.error().errors.size()<<" null_errors="<<wrong_null.error().errors.size()<<"\n";
}
