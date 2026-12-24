// SPDX-License-Identifier: Apache-2.0
#include <cx/model/capnp_schema_tools.hpp>
#include <array>
#include <cassert>

namespace schema=cx::model::capnp::schema;
namespace dynamic=cx::model::capnp::dynamic;
namespace {
schema::ModelDescription describe(){
    auto document=schema::parse(R"(@0xb3c0e9a47d812f65;
      enum State { idle @0; busy @1; }
      struct Child { count @0 :Int8; }
      struct Record { name @0 :Text = "default"; count @1 :UInt8; enabled @2 :Bool;
        child @3 :Child; values @4 :List(UInt8); bytes @5 :Data; state @6 :State;
        union { first @7 :Void; second @8 :Bool; }
      })");
    assert(document);schema::ModelDescription result;result.document=std::move(*document);
    result.alias_to_field.emplace("label","name");return result;
}
bool has(const schema::ModelInputReport& report,dynamic::ErrorCode code,std::string_view path){
    for(const auto& error:report.errors)if(error.code==code&&error.path==path)return true;
    return false;
}
}
int main(){
    const auto description=describe();const std::array<std::string_view,1> required{"name"};
    auto valid=cx::json::parse(R"({"label":"owned","count":255,"enabled":true,"state":1,"child":{"count":-128},"values":[0,255],"bytes":[0,255]})");
    assert(valid);auto encoded=schema::encode_model_input(*valid,description,"Record",required);
    assert(encoded.input.accepted()&&encoded.message&&!encoded.writer_error);
    auto layout=schema::layout_document(*description.document);assert(layout);
    auto decoded=dynamic::decode(encoded.message->bytes(),*layout,"Record");assert(decoded);
    assert(decoded->at("name").string()=="owned"&&decoded->at("state").string()=="busy");
    auto invalid=cx::json::parse(R"({"label":3,"name":"twice","count":300,"enabled":"no","unknown":1,"child":{"count":-129},"values":[1,-1,400],"bytes":[256,"bad"],"first":null,"second":true})");
    assert(invalid);auto report=schema::normalize_model_input(*invalid,description,"Record",required);
    assert(!report.accepted()&&!report.value);
    assert(has(report,dynamic::ErrorCode::type_mismatch,"$[\"label\"]"));
    assert(has(report,dynamic::ErrorCode::duplicate_field,"$[\"name\"]"));
    assert(has(report,dynamic::ErrorCode::out_of_range,"$[\"count\"]"));
    assert(has(report,dynamic::ErrorCode::out_of_range,"$[\"child\"][\"count\"]"));
    assert(has(report,dynamic::ErrorCode::out_of_range,"$[\"values\"][1]"));
    assert(has(report,dynamic::ErrorCode::out_of_range,"$[\"bytes\"][0]"));
    assert(has(report,dynamic::ErrorCode::type_mismatch,"$[\"bytes\"][1]"));
    assert(has(report,dynamic::ErrorCode::unknown_field,"$[\"unknown\"]"));
    assert(has(report,dynamic::ErrorCode::conflicting_union,"$[\"second\"]"));
    auto rejected=schema::encode_model_input(*invalid,description,"Record",required);
    assert(!rejected.message&&!rejected.writer_error&&!rejected.input.accepted());
    auto absent=cx::json::parse("{}");assert(absent);
    auto missing=schema::normalize_model_input(*absent,description,"Record",required);
    assert(has(missing,dynamic::ErrorCode::missing_field,"$[\"name\"]"));
    auto ordinary=schema::encode_model_input(*absent,description,"Record");assert(ordinary.message);
    auto defaulted=dynamic::decode(ordinary.message->bytes(),*layout,"Record");assert(defaulted&&defaulted->at("name").string()=="default");
    auto bad_enum=cx::json::parse(R"({"state":2})");assert(bad_enum);
    assert(has(schema::normalize_model_input(*bad_enum,description,"Record"),dynamic::ErrorCode::unknown_enum,"$[\"state\"]"));
    dynamic::Options small;small.max_values=2;
    assert(!schema::normalize_model_input(*valid,description,"Record",{},small).accepted());
    auto broken=description;broken.errors.push_back({"name",{{},"descriptor error"}});
    assert(has(schema::normalize_model_input(*absent,broken,"Record"),dynamic::ErrorCode::invalid_layout,"$[\"name\"]"));
    assert(!schema::normalize_model_input(*absent,description,"Missing").accepted());
}
