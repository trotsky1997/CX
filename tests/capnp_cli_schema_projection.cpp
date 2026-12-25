// SPDX-License-Identifier: Apache-2.0
#include "capnp_cli_schema_projection.hpp"
#include <cx/model/capnp_schema_emit.hpp>
#include <cassert>
#include <iostream>
namespace project = cx::capnp_cli_schema_projection;
namespace schema = cx::model::capnp::schema;
int main() {
    const std::string source = R"capnp(@0xbabbccddeeff0012;
annotation label @0xbabbccddeeff0013 (file, struct, field, enum, enumerant, interface) :Text;
interface Base { ping @0 () -> (ok :Bool); }
interface Service @0xbabbccddeeff0014 extends(Base) $label(  "service"  ) {
  read @0 (key :Text) -> (values :List(UInt16));
}
)capnp";
    auto document = schema::parse(source);
    assert(document);
    auto report = project::document_info(*document);
    auto targets = report.at("annotationDeclarations").at(0).at("targets");
    assert(targets == project::Json::array({"file","struct","field","enum","enumerant","interface"}));
    auto service = report.at("declarations").at(1);
    assert(service.at("kind") == "interface" && service.at("id") == "0xbabbccddeeff0014");
    assert(service.at("extends") == project::Json::array({"Base"}));
    auto annotation = service.at("annotations").at(0);
    assert(annotation.at("expression") == "  \"service\"  ");
    assert(annotation.at("location").at("offset") == source.find("$label"));
    auto method = service.at("methods").at(0);
    assert(method.at("ordinal") == 0 && method.at("name") == "read");
    assert(method.at("parameters").at(0).at("type").at("name") == "Text");
    assert(method.at("results").at(0).at("type").at("arguments").at(0).at("name") == "UInt16");
    const auto emitted = schema::emit(*document);
    assert(emitted);
    auto again = schema::parse(*emitted);
    assert(again);
    auto second = project::document_info(*again);
    assert(second.at("annotationDeclarations").at(0).at("targets") == targets);
    assert(second.at("declarations").at(1).at("annotations").at(0).at("expression") == annotation.at("expression"));
    document = std::unexpected(schema::Error{});
    assert(report.at("declarations").at(1).at("methods").at(0).at("name") == "read");
    auto invalid = schema::parse("@0xbabbccddeeff0012; annotation label @0xbabbccddeeff0013 (field) :Text; interface Service $label(\"bad\") {}");
    assert(!invalid);
    std::cout << "projected_json_bytes=" << report.dump().size() << " targets=" << targets.size()
              << " interface_kind=1 inherited_names=1 method_ordinal=0 nested_result_type=1"
              << " exact_expression_roundtrip=1 owning_after_ast=1 invalid_target=1\n";
}
