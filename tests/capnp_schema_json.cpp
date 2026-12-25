// SPDX-License-Identifier: Apache-2.0
#include "cx/model/capnp_schema_json.hpp"

#include <cassert>
#include <cstdint>
#include <string>
#include <iostream>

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

void evolution_report_export() {
    auto before=schema::parse("@1; struct Box { value @0 :UInt16; old @1 :Text; }");
    auto after=schema::parse("@2; struct Box { value @0 :UInt32; added @2 :Bool; }");
    assert(before && after);
    auto report=schema::compare(*before,*after);
    auto owning=schema::evolution_json(report);
    assert(schema::evolution_json_text(report)==json::stringify(owning));
    report={}; // export owns the change names, messages and locations.
    assert(member(owning,"compatibility").string()=="incompatible");
    const auto& changes=member(owning,"changes");
    assert(changes.as<json::array>().size()==4);
    const auto& file=element(changes,0);
    assert(member(file,"kind").string()=="file_id_changed" &&
           member(file,"compatibility").string()=="unknown" && member(file,"subject").string()=="file");
    assert(member(member(file,"oldLocation"),"offset").as<std::uint64_t>()==0);
    assert(member(member(file,"newLocation"),"offset").as<std::uint64_t>()==0);
    assert(member(member(schema::schema_json(*before),"fileIdLocation"),"line").as<std::uint64_t>()==1);
    schema::Document synthetic;
    synthetic.file_id=before->file_id;
    assert(member(schema::schema_json(synthetic),"fileIdLocation").is<std::nullptr_t>());
    auto partial=schema::evolution_json(schema::compare(synthetic,*after));
    assert(member(element(member(partial,"changes"),0),"oldLocation").is<std::nullptr_t>());
    assert(member(member(element(member(partial,"changes"),0),"newLocation"),"offset").as<std::uint64_t>()==0);
    const auto& type=element(changes,1);
    assert(member(type,"kind").string()=="field_type_changed" && member(type,"declaration").string()=="Box" &&
           member(type,"subject").string()=="value" && member(type,"compatibility").string()=="incompatible");
    assert(member(member(type,"oldLocation"),"offset").as<std::uint64_t>()==before->declarations[0].fields[0].location.offset);
    assert(member(member(type,"newLocation"),"line").as<std::uint64_t>()==1);
    const auto& removed=element(changes,2);
    assert(member(removed,"kind").string()=="field_removed" && member(removed,"newLocation").is<std::nullptr_t>());
    const auto& added=element(changes,3);
    assert(member(added,"kind").string()=="field_added" && member(added,"oldLocation").is<std::nullptr_t>() &&
           member(added,"compatibility").string()=="compatible");
    assert(member(added,"message").string()=="Field ordinal added");
    const auto unchanged=schema::evolution_json(schema::compare(*before,*before));
    assert(member(unchanged,"compatibility").string()=="compatible" && member(unchanged,"changes").as<json::array>().empty());
    std::cout << "PASS Capnp owning JSON source evolution report including file ID location\n";
}

void evolution_source_service() {
    constexpr std::string_view before="@1; struct Box { value @0 :UInt16; }";
    constexpr std::string_view after="@1; struct Box { value @0 :UInt32; }";
    auto direct=schema::evolution_json_sources(before,after);
    auto a=schema::parse(before), b=schema::parse(after);
    assert(a && b && direct && *direct==schema::evolution_json_text(schema::compare(*a,*b)));
    auto old_failure=schema::evolution_json_sources("@1; struct",after);
    assert(!old_failure && old_failure.error().side==schema::EvolutionSourceError::Side::before);
    auto new_failure=schema::evolution_json_sources(before,"@1; struct");
    assert(!new_failure && new_failure.error().side==schema::EvolutionSourceError::Side::after);
    assert(old_failure.error().error.location.offset==new_failure.error().error.location.offset);
    auto imports=schema::evolution_json_sources("@1; using A=import \"missing.capnp\";",
                                                 "@1; using B=import \"new.capnp\";");
    assert(imports && imports->find("import_metadata_changed")!=std::string::npos);
    std::cout << "PASS Capnp evolution source service with explicit input error sides\n";
}

void nested_metadata_evolution_workflow() {
    const std::string before=R"(@0xabcdef1234567890;
annotation note @0xabcdef1234567891 (field) :Text;
struct Outer {
  struct Inner {
    count @0 :UInt32 = 7 $note("old");
    left @1 :Text;
    right @2 :UInt32;
    moved @3 :Text;
  }
}
)";
    const std::string after=R"(@0xabcdef1234567890;
annotation note @0xabcdef1234567891 (field) :Text;
struct Outer {
  struct Inner {
    count @0 :UInt32 = 9 $note("new");
    union {
      left @1 :Text;
      right @2 :UInt32;
    }
    moved @4 :Text;
  }
}
)";
    auto metadata=[&] {
        auto parsed=schema::parse(after); assert(parsed);
        return schema::schema_json(*parsed);
    }();
    // The JSON object must own all metadata after the parsed document dies.
    const auto& outer=element(member(metadata,"declarations"),0);
    const auto& child=element(member(outer,"nested"),0);
    assert(member(child,"name").string()=="Inner");
    const auto& fields=member(child,"fields");
    assert(member(element(fields,0),"defaultExpression").string()=="9");
    assert(member(element(member(element(fields,0),"annotations"),0),"expression").string()=="\"new\"");
    assert(member(element(fields,1),"unionMember").as<bool>()&&member(element(fields,2),"unionMember").as<bool>());
    assert(member(element(fields,3),"ordinal").as<std::uint64_t>()==4);
    assert(member(member(element(fields,0),"location"),"offset").as<std::uint64_t>()==after.find("count @0"));
    auto report=[&] {
        auto old=schema::parse(before), newer=schema::parse(after); assert(old&&newer);
        return schema::evolution_json(schema::compare(*old,*newer));
    }();
    assert(member(report,"compatibility").string()=="incompatible");
    unsigned defaults=0,unions=0,ordinals=0,annotations=0,positions=0;
    const auto& changes=member(report,"changes").as<json::array>();
    for(const auto& change:changes) {
        assert(member(change,"declaration").string()=="Outer.Inner");
        const auto kind=member(change,"kind").string();
        const auto subject=member(change,"subject").string();
        std::string_view old_token,new_token;
        if(kind=="field_default_changed"){++defaults; assert(subject=="count"); old_token=new_token="count @0";}
        else if(kind=="field_union_membership_changed"){++unions; assert(subject=="left"||subject=="right"); old_token=new_token=subject=="left"?"left @1":"right @2";}
        else if(kind=="field_ordinal_changed"){++ordinals; assert(subject=="moved");old_token="moved @3";new_token="moved @4";}
        else if(kind=="annotation_applications_changed"){++annotations;assert(subject=="count");old_token=new_token="count @0";}
        else assert(false);
        assert(member(member(change,"oldLocation"),"offset").as<std::uint64_t>()==before.find(old_token));
        assert(member(member(change,"newLocation"),"offset").as<std::uint64_t>()==after.find(new_token));
        ++positions;
    }
    assert(defaults==1&&unions==2&&ordinals==1&&annotations==1&&positions==5);
    std::cout<<"PASS native owning nested evolution metadata and positional report\n"
             <<"Observed metadata_json_bytes="<<json::stringify(metadata).size()
             <<" change_report_bytes="<<json::stringify(report).size()
             <<" defaults="<<defaults<<" union_memberships="<<unions<<" ordinal_changes="<<ordinals
             <<" annotation_changes="<<annotations<<" located_changes="<<positions<<"\n";
}
} // namespace

int main() {
    parsed_schema_export();
    descriptor_metadata_export();
    evolution_report_export();
    evolution_source_service();
    nested_metadata_evolution_workflow();
}
