// SPDX-License-Identifier: Apache-2.0
#include <cx/model/capnp_model_nested_descriptors.hpp>
#include <cx/model/capnp_dynamic_write.hpp>
#include <cx/model/capnp_model_input_errors.hpp>
#include <array>
#include <cassert>
#include <fstream>
#include <iostream>
namespace schema=cx::model::capnp::schema;
namespace dynamic=cx::model::capnp::dynamic;
int main(int argc,char** argv) {
    assert(argc==3);
    const std::vector<schema::NestedDescriptorModel> models{
        {"Parent",{{"items",1,{"List",{{"Child",{}}}}},{"item",0,{"Child",{}}},
            {"label",2,{"Text",{}}},{"state",3,{"Mode",{}}},{"bytes",4,{"Data",{}}},
            {"empty",5,{"Void",{}},{},true},{"note",6,{"Text",{}},{},true}}},
        {"Child",{{"label",1,{"Text",{}}},{"count",0,{"UInt32",{}},std::string("7")}}}
    };
    const std::vector<schema::NestedDescriptorEnum> enumerations{{"Mode",{{"idle",0},{"busy",1}}}};
    auto binding=schema::generate_nested_descriptor_binding("models.capnp",0xabcdef1234567890ULL,models,enumerations,"generated");
    assert(binding && binding->binding.layout.structures.size()==2);
    auto bad=schema::generate_nested_descriptor_binding("models.capnp",0xabcdef1234567890ULL,models,enumerations,"class");
    assert(!bad && bad.error().errors.size()==1 &&
           bad.error().errors[0].message.find("models.capnp:")!=std::string::npos);
    auto json=cx::json::parse(R"({"item":{"label":"hello"},"items":[{"count":9,"label":"one"},{"count":11,"label":"two"}],"legacyLabel":"parent","state":"busy","bytes":[0,255],"note":"active"})");
    assert(json);
    schema::ModelDescription description;
    description.document=binding->binding.document;
    description.alias_to_field={{"legacyLabel","label"}};
    const std::array<std::string_view,1> required{"label"};
    auto good=schema::encode_model_input(*json,description,"Parent",required);
    assert(good.input.accepted()&&good.message&&!good.writer_error);
    auto frame=std::move(good.message);
    auto invalid=cx::json::parse(R"({"legacyLabel":"one","label":"two","state":"absent","bytes":[256],"empty":null,"note":"both","item":{"count":-1}})");
    assert(invalid);
    auto report=schema::encode_model_input(*invalid,description,"Parent",required);
    assert(!report.input.accepted()&&!report.message&&!report.writer_error);
    auto has=[](const schema::ModelInputReport& input,dynamic::ErrorCode code,std::string_view path){
        for(const auto& e:input.errors) if(e.code==code&&e.path==path) return true;
        return false;
    };
    assert(has(report.input,dynamic::ErrorCode::duplicate_field,"$[\"legacyLabel\"]"));
    assert(has(report.input,dynamic::ErrorCode::unknown_enum,"$[\"state\"]"));
    assert(has(report.input,dynamic::ErrorCode::out_of_range,"$[\"bytes\"][0]"));
    assert(has(report.input,dynamic::ErrorCode::conflicting_union,"$[\"note\"]"));
    assert(has(report.input,dynamic::ErrorCode::out_of_range,"$[\"item\"][\"count\"]"));
    auto absent=cx::json::parse("{}");assert(absent);
    auto missing=schema::encode_model_input(*absent,description,"Parent",required);
    assert(!missing.message&&has(missing.input,dynamic::ErrorCode::missing_field,"$[\"label\"]"));
    std::ofstream header(argv[1]);header<<binding->cpp_source;header.close();assert(header);
    std::ofstream bytes(argv[2],std::ios::binary);
    bytes.write(reinterpret_cast<const char*>(frame->bytes().data()),static_cast<std::streamsize>(frame->bytes().size()));
    bytes.close();assert(bytes);
    std::cout<<"PASS nested descriptor generated source plus dynamic wire input\n"
             <<"Observed descriptor_layouts="<<binding->binding.layout.structures.size()
             <<" generated_bytes="<<binding->cpp_source.size()<<" wire_bytes="<<frame->bytes().size()
             <<" codegen_errors=1 aggregate_errors="<<report.input.errors.size()<<" required_errors="<<missing.input.errors.size()<<"\n";
}
