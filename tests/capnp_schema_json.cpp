// SPDX-License-Identifier: Apache-2.0
#include "cx/model/capnp_schema_json.hpp"

#include <cassert>
#include <cstdint>
#include <string>

namespace {

namespace schema = cx::model::capnp::schema;
namespace json = cx::json;

const json::value& member(const json::value& value, const char* key) {
    return value.as<json::object>().at(key);
}

const json::value& element(const json::value& value, std::size_t index) {
    return value.as<json::array>().at(index);
}

void parsed_schema_export() {
    constexpr const char* source = R"capnp(
@0xfedcba9876543210;
struct Person {
  name @0 :Text;
  age @1 :UInt16 = 42;
  tags @2 :List(Text);
  enum State {
    active @0;
    inactive @1;
  }
  state @3 :State = active;
}
enum Color {
  red @0;
  blue @1;
}
)capnp";
    auto parsed = schema::parse(source);
    assert(parsed);
    auto exported = schema::schema_json(*parsed);
    assert(member(exported, "fileId").string() == "0xfedcba9876543210");
    const auto& declarations = member(exported, "declarations");
    assert(declarations.as<json::array>().size() == 2);
    const auto& person = element(declarations, 0);
    assert(member(person, "kind").string() == "struct");
    assert(member(person, "name").string() == "Person");
    assert(member(person, "id").is<std::nullptr_t>());
    const auto& fields = member(person, "fields");
    assert(fields.as<json::array>().size() == 4);
    assert(member(element(fields, 0), "name").string() == "name");
    assert(member(element(fields, 0), "defaultExpression").is<std::nullptr_t>());
    assert(member(element(fields, 1), "defaultExpression").string() == "42");
    const auto& list_type = member(element(fields, 2), "type");
    assert(member(list_type, "name").string() == "List");
    assert(member(element(member(list_type, "arguments"), 0), "name").string() == "Text");
    const auto& location = member(element(fields, 0), "location");
    assert(location.as<json::object>().contains("offset"));
    assert(location.as<json::object>().contains("line"));
    assert(location.as<json::object>().contains("column"));
    const auto& state = element(member(person, "nested"), 0);
    assert(member(state, "kind").string() == "enum");
    assert(member(state, "name").string() == "State");
    assert(member(element(member(state, "enumerators"), 1), "name").string() == "inactive");
    assert(member(element(declarations, 1), "name").string() == "Color");
    const auto text = schema::schema_json_text(*parsed);
    assert(text == json::stringify(exported));
    assert(text == schema::schema_json_text(*parsed));
    auto decoded = json::parse(text);
    assert(decoded);
    assert(member(*decoded, "fileId").string() == "0xfedcba9876543210");
}

void descriptor_metadata_export() {
    schema::Document document;
    document.file_id = 0xffffffffffffffffULL;
    document.imports.push_back({"Other", "/other.capnp", {4, 2, 1}});
    document.annotations.push_back({"label", std::string("\"example\""), {8, 3, 2}});
    schema::AnnotationDeclaration annotation;
    annotation.name = "label";
    annotation.id = 1;
    annotation.targets = {schema::AnnotationTarget::file, schema::AnnotationTarget::field};
    annotation.value_type.name = "Text";
    document.annotation_declarations.push_back(annotation);
    schema::Declaration declaration;
    declaration.name = "Box";
    declaration.id = 0x8000000000000000ULL;
    declaration.generic_parameters = {"T"};
    schema::Field field;
    field.name = "item";
    field.ordinal = 7;
    field.type.name = "T";
    field.default_expression = "void";
    field.union_member = true;
    field.annotations.push_back({"label", std::nullopt, {12, 4, 3}});
    declaration.fields.push_back(field);
    document.declarations.push_back(declaration);

    auto exported = schema::schema_json(document);
    document = {};
    assert(member(exported, "fileId").string() == "0xffffffffffffffff");
    const auto& import = element(member(exported, "imports"), 0);
    assert(member(import, "alias").string() == "Other");
    assert(member(import, "path").string() == "/other.capnp");
    const auto& ann = element(member(exported, "annotationDeclarations"), 0);
    assert(member(ann, "id").string() == "0x0000000000000001");
    assert(element(member(ann, "targets"), 1).string() == "field");
    assert(member(member(ann, "valueType"), "name").string() == "Text");
    const auto& box = element(member(exported, "declarations"), 0);
    assert(member(box, "id").string() == "0x8000000000000000");
    assert(element(member(box, "genericParameters"), 0).string() == "T");
    const auto& item = element(member(box, "fields"), 0);
    assert(member(item, "unionMember").as<bool>());
    assert(member(item, "defaultExpression").string() == "void");
    assert(member(element(member(item, "annotations"), 0), "expression").is<std::nullptr_t>());
    assert(member(element(member(exported, "annotations"), 0), "expression").string() == "\"example\"");
}

} // namespace

int main() {
    parsed_schema_export();
    descriptor_metadata_export();
}
