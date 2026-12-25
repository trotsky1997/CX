// SPDX-License-Identifier: Apache-2.0
#include <cx/model/capnp_schema_declaration_query.hpp>

#include <cassert>
#include <iostream>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

using namespace cx::model::capnp::schema;

Document parse_or_fail(std::string_view source) {
    auto parsed = parse(source);
    assert(parsed.has_value());
    return std::move(*parsed);
}

void test_query_by_exact_path_and_nested_children() {
    const Document doc = parse_or_fail(R"capnp(
@0x85150b117366d14b;

struct Outer @0x9a1b2c3d4e5f6071 {
  value @0 :UInt32;

  struct Inner @0xa1b2c3d4e5f60712 {
    label @0 :Text;
  }

  enum Mode @0xb1b2c3d4e5f60713 {
    fast @0;
    safe @1;
  }
}

enum TopEnum @0xc1b2c3d4e5f60714 {
  alpha @0;
  beta @1;
}
)capnp");

    const auto outer = query_declaration(doc, std::vector<std::string>{"Outer"});
    assert(outer.has_value());
    assert(outer->kind == Kind::structure);
    assert(outer->name == "Outer");
    assert((outer->declaration_path == std::vector<std::string>{"Outer"}));
    assert(outer->declaration_id == 0x9a1b2c3d4e5f6071ULL);
    assert(outer->location.line > 1);
    assert(outer->fields.size() == 1);
    assert(outer->fields.front().name == "value");
    assert(outer->interface_methods.empty());
    assert(outer->children.size() == 2);

    const auto& inner_child = outer->children[0];
    assert(inner_child.kind == Kind::structure);
    assert(inner_child.name == "Inner");
    assert((inner_child.path == std::vector<std::string>{"Outer", "Inner"}));
    assert(inner_child.id == 0xa1b2c3d4e5f60712ULL);
    assert(inner_child.location.line > outer->location.line);
    assert(inner_child.interface_methods.empty());

    const auto& mode_child = outer->children[1];
    assert(mode_child.kind == Kind::enumeration);
    assert(mode_child.name == "Mode");
    assert((mode_child.path == std::vector<std::string>{"Outer", "Mode"}));
    assert(mode_child.id == 0xb1b2c3d4e5f60713ULL);
    assert(mode_child.location.line > inner_child.location.line);
    assert(mode_child.interface_methods.empty());

    const auto inner = query_declaration(doc, std::vector<std::string>{"Outer", "Inner"});
    assert(inner.has_value());
    assert(inner->kind == Kind::structure);
    assert(inner->children.empty());
    assert(inner->fields.size() == 1);
    assert(inner->fields.front().name == "label");

    const auto mode = query_declaration(doc, std::vector<std::string>{"Outer", "Mode"});
    assert(mode.has_value());
    assert(mode->kind == Kind::enumeration);
    assert(mode->children.empty());
    assert(mode->enumerators.size() == 2);
    assert(mode->enumerators[0].name == "fast");
    assert(mode->enumerators[1].name == "safe");
}

void test_query_by_explicit_id() {
    const Document doc = parse_or_fail(R"capnp(
@0x85150b117366d14b;

struct Outer @0x9a1b2c3d4e5f6071 {
  struct Inner @0xa1b2c3d4e5f60712 {
    label @0 :Text;
  }
}

enum TopEnum @0xc1b2c3d4e5f60714 {
  alpha @0;
}
)capnp");

    const auto inner = query_declaration(doc, 0xa1b2c3d4e5f60712ULL);
    assert(inner.has_value());
    assert(inner->kind == Kind::structure);
    assert((inner->declaration_path == std::vector<std::string>{"Outer", "Inner"}));
    assert(inner->declaration_id == 0xa1b2c3d4e5f60712ULL);

    const auto field = lookup_field(doc, inner->declaration_path, std::string{"label"});
    assert(field.has_value());
    assert(field->declaration_id == inner->declaration_id);

    const auto top_enum = query_declaration(doc, 0xc1b2c3d4e5f60714ULL);
    assert(top_enum.has_value());
    assert(top_enum->kind == Kind::enumeration);
    assert((top_enum->declaration_path == std::vector<std::string>{"TopEnum"}));
    assert(top_enum->enumerators.size() == 1);
}

void test_unknown_declarations() {
    const Document doc = parse_or_fail(R"capnp(
@0x85150b117366d14b;

struct Outer {
  struct Inner {
    flag @0 :Bool;
  }
}
)capnp");

    const auto partial = query_declaration(doc, std::vector<std::string>{"Inner"});
    assert(!partial.has_value() && partial.error() == LookupError::unknown_declaration);

    const auto empty_path = query_declaration(doc, std::vector<std::string>{});
    assert(!empty_path.has_value() && empty_path.error() == LookupError::unknown_declaration);

    const auto missing_name = query_declaration(doc, std::vector<std::string>{"Missing"});
    assert(!missing_name.has_value() && missing_name.error() == LookupError::unknown_declaration);

    const auto missing_id = query_declaration(doc, 0xf1b2c3d4e5f60799ULL);
    assert(!missing_id.has_value() && missing_id.error() == LookupError::unknown_declaration);

    const auto unnumbered_id = query_declaration(doc, 0ULL);
    assert(!unnumbered_id.has_value() && unnumbered_id.error() == LookupError::unknown_declaration);

    const auto valid_unnumbered = query_declaration(doc, std::vector<std::string>{"Outer", "Inner"});
    assert(valid_unnumbered.has_value());
    assert(!valid_unnumbered->declaration_id.has_value());
}

void test_ambiguous_declarations() {
    Document doc = parse_or_fail(R"capnp(
@0x85150b117366d14b;

struct First @0x9a1b2c3d4e5f6071 {
  a @0 :UInt32;
}

struct Second @0xa1b2c3d4e5f60712 {
  b @0 :UInt32;
}
)capnp");

    doc.declarations.push_back(doc.declarations[0]);
    doc.declarations.back().id = 0xb1b2c3d4e5f60713ULL;
    const auto dup_path = query_declaration(doc, std::vector<std::string>{"First"});
    assert(!dup_path.has_value() && dup_path.error() == LookupError::ambiguous_declaration);

    doc.declarations[1].id = 0x9a1b2c3d4e5f6071ULL;
    const auto dup_id = query_declaration(doc, 0x9a1b2c3d4e5f6071ULL);
    assert(!dup_id.has_value() && dup_id.error() == LookupError::ambiguous_declaration);
}

void test_owned_result_survives_document_destruction() {
    std::optional<DeclarationDescription> owned;
    {
        const Document doc = parse_or_fail(R"capnp(
@0x85150b117366d14b;

struct Parent @0x9a1b2c3d4e5f6071 {
  count @0 :UInt16;
  struct Child @0xa1b2c3d4e5f60712 {
    active @0 :Bool;
  }
}
)capnp");
        const std::vector<cx::model::capnp::interface_index::Index> empty_indices(1);
        auto result = query_declaration(
            doc, std::vector<std::string>{"Parent"}, empty_indices);
        assert(result.has_value());
        owned = std::move(*result);
    }

    assert(owned.has_value());
    assert(owned->name == "Parent");
    assert((owned->declaration_path == std::vector<std::string>{"Parent"}));
    assert(owned->declaration_id == 0x9a1b2c3d4e5f6071ULL);
    assert(owned->fields.size() == 1);
    assert(owned->children.size() == 1);
    assert(owned->children[0].name == "Child");
    assert(owned->children[0].kind == Kind::structure);
    assert(owned->children[0].interface_methods.empty());
}

void test_owned_declared_interface_metadata() {
    std::optional<DeclarationDescription> root, service, nested;
    constexpr std::string_view source=R"capnp(@1;
struct Outer {
    interface Reader @0xaabbccddeeff0011 extends(External.Base) {
        read @0 (key :Text) -> (values :List(UInt16));
    }
}
interface Service @0xaabbccddeeff0012 extends(External.Reader, External.Writer) {
    ping @1 () -> (ready :Bool);
}
)capnp";
    {
        auto doc=parse_or_fail(source);
        auto outer_result=query_declaration(doc,std::vector<std::string>{"Outer"});
        auto service_result=query_declaration(doc,0xaabbccddeeff0012ULL);
        auto reader_result=query_declaration(doc,std::vector<std::string>{"Outer","Reader"});
        assert(outer_result && service_result && reader_result);
        root=std::move(*outer_result);
        service=std::move(*service_result);
        nested=std::move(*reader_result);
    }
    assert(root->declared_interface_methods.empty() && root->interface_extends.empty());
    assert(root->children.size()==1);
    const auto& child=root->children.front();
    assert(child.kind==Kind::interface_type && child.interface_methods.empty());
    assert((child.interface_extends==std::vector<std::string>{"External.Base"}));
    assert(child.declared_interface_methods.size()==1);
    const auto& read=child.declared_interface_methods.front();
    assert(read.name=="read" && read.ordinal==0 && read.location.offset==source.find("read @"));
    assert(read.parameters.size()==1 && read.parameters[0].type.name=="Text");
    assert(read.results.size()==1 && read.results[0].type.name=="List" &&
           read.results[0].type.arguments[0].name=="UInt16");
    assert(nested->declared_interface_methods.front().name==read.name &&
           nested->interface_extends==child.interface_extends);
    assert(service->kind==Kind::interface_type && service->interface_methods.empty());
    assert((service->interface_extends==std::vector<std::string>{"External.Reader","External.Writer"}));
    assert(service->declared_interface_methods.size()==1 && service->declared_interface_methods[0].ordinal==1);
    assert(service->declared_interface_methods[0].results[0].type.name=="Bool");
    std::cout << "PASS Capnp owning source interface declaration metadata without index\n";
}

void test_owned_annotation_declaration_query() {
    std::optional<AnnotationDeclaration> owned;
    constexpr std::string_view source=R"capnp(@1;
annotation label @0xaabbccddeeff0011 (struct, interface) :List(Text);
annotation tag @0xaabbccddeeff0012 (field) :Void;
struct Box { value @0 :UInt16; }
)capnp";
    {
        const auto doc=parse_or_fail(source);
        auto by_name=query_annotation_declaration(doc,std::string("label"));
        auto by_id=query_annotation_declaration(doc,0xaabbccddeeff0011ULL);
        assert(by_name && by_id && by_name->name==by_id->name && by_name->id==by_id->id);
        assert(by_name->location.offset==source.find("annotation label"));
        auto missing=query_annotation_declaration(doc,std::string("Box"));
        assert(!missing && missing.error()==LookupError::unknown_declaration);
        auto qualified=query_annotation_declaration(doc,std::string("Other.label"));
        assert(!qualified && qualified.error()==LookupError::unknown_declaration);
        auto unknown=query_annotation_declaration(doc,0xaabbccddeeff0013ULL);
        assert(!unknown && unknown.error()==LookupError::unknown_declaration);
        owned=std::move(*by_name);
    }
    assert(owned && owned->name=="label" && owned->id==0xaabbccddeeff0011ULL);
    assert((owned->targets==std::vector<AnnotationTarget>{AnnotationTarget::structure,AnnotationTarget::interface_type}));
    assert(owned->value_type.name=="List" && owned->value_type.arguments[0].name=="Text");
    const auto duplicates=parse_or_fail("@1; annotation a @2 (field) :Void; annotation b @2 (file) :Void;");
    auto ambiguous=query_annotation_declaration(duplicates,2ULL);
    assert(!ambiguous && ambiguous.error()==LookupError::ambiguous_declaration);
    assert(query_annotation_declaration(duplicates,std::string("a")));
    std::cout << "PASS Capnp owning local annotation declaration lookup\n";
}

void test_owned_annotation_applications_query() {
    std::vector<AnnotationOccurrence> owned;
    constexpr std::string_view source=R"capnp(@1;
$tag("file");
struct Box $tag("struct") {
  value @0 :UInt16 $tag("first") $tag("second") $Other.tag;
  enum Mode $tag("enum") { ready @0 $tag; }
  interface Service $tag("interface") {}
}
)capnp";
    {
        auto doc=parse_or_fail(source);
        owned=query_annotation_applications(doc,"tag");
        auto qualified=query_annotation_applications(doc,"Other.tag");
        assert(qualified.size()==1 && qualified[0].target==AnnotationTarget::field);
        assert(query_annotation_applications(doc,"missing").empty());
    }
    assert(owned.size()==7);
    assert(owned[0].target==AnnotationTarget::file && owned[0].declaration_path.empty() &&
           !owned[0].member_name && !owned[0].member_ordinal);
    assert(owned[1].target==AnnotationTarget::structure && owned[1].declaration_path==std::vector<std::string>{"Box"});
    for(std::size_t i=2;i<=3;++i)
        assert(owned[i].target==AnnotationTarget::field && owned[i].member_name=="value" && owned[i].member_ordinal==0);
    assert(owned[2].application.expression=="\"first\"" && owned[3].application.expression=="\"second\"");
    assert(owned[2].application.location.offset==source.find("$tag(\"first"));
    assert(owned[4].target==AnnotationTarget::enumeration &&
           (owned[4].declaration_path==std::vector<std::string>{"Box","Mode"}));
    assert(owned[5].target==AnnotationTarget::enumerator && owned[5].member_name=="ready" &&
           owned[5].member_ordinal==0 && !owned[5].application.expression);
    assert(owned[6].target==AnnotationTarget::interface_type &&
           (owned[6].declaration_path==std::vector<std::string>{"Box","Service"}));
    std::cout << "PASS Capnp owning exact-name annotation application occurrences\n";
}

void test_owned_import_declaration_query() {
    std::optional<Import> owned;
    constexpr std::string_view source=R"capnp(@1;
using First = import "./missing.capnp";
using Other = import "another.capnp";
struct Box { value @0 :First.Value; }
)capnp";
    {
        const auto doc=parse_or_fail(source);
        auto first=query_import_declaration(doc,"First");
        auto other=query_import_declaration(doc,"Other");
        assert(first && other);
        assert(first->location.offset==source.find("using First"));
        assert(other->path=="another.capnp");
        for (auto alias : {"first","Box","First.Value","./missing.capnp"}) {
            auto unknown=query_import_declaration(doc,alias);
            assert(!unknown && unknown.error()==LookupError::unknown_declaration);
        }
        owned=std::move(*first);
    }
    assert(owned && owned->alias=="First" && owned->path=="./missing.capnp");
    assert(owned->location.line==2 && owned->location.column==1);
    auto duplicates=parse_or_fail("@1; using A=import \"a.capnp\"; using A=import \"b.capnp\";");
    auto ambiguous=query_import_declaration(duplicates,"A");
    assert(!ambiguous && ambiguous.error()==LookupError::ambiguous_declaration);
    std::cout << "PASS Capnp owning exact alias source import declaration lookup\n";
}

void test_owned_child_generic_and_annotation_metadata() {
    std::optional<DeclarationDescription> owned;
    constexpr std::string_view source=R"capnp(@1;
struct Parent {
  struct Box(T,U) $label("data") { value @0 :T; }
  interface Reader(T) $label("reader") { read @0 () -> (value :T); }
  enum State $label { ready @0; }
  struct Plain {}
}
)capnp";
    {
        auto doc=parse_or_fail(source);
        auto root=query_declaration(doc,std::vector<std::string>{"Parent"});
        assert(root && root->children.size()==4);
        auto box=query_declaration(doc,std::vector<std::string>{"Parent","Box"});
        assert(box && box->generic_parameters==root->children[0].generic_parameters);
        assert(box->annotations[0].expression==root->children[0].annotations[0].expression);
        owned=std::move(*root);
    }
    const auto& box=owned->children[0];
    assert((box.generic_parameters==std::vector<std::string>{"T","U"}));
    assert(box.annotations.size()==1 && box.annotations[0].expression=="\"data\"" &&
           box.annotations[0].location.offset==source.find("$label(\"data"));
    const auto& reader=owned->children[1];
    assert(reader.generic_parameters==std::vector<std::string>{"T"});
    assert(reader.annotations.size()==1 && reader.annotations[0].expression=="\"reader\"");
    assert(reader.declared_interface_methods.front().results[0].type.name=="T");
    const auto& state=owned->children[2];
    assert(state.generic_parameters.empty() && state.annotations.size()==1 && !state.annotations[0].expression);
    const auto& plain=owned->children[3];
    assert(plain.generic_parameters.empty() && plain.annotations.empty());
    std::cout << "PASS Capnp owning child generic and annotation source metadata\n";
}

} // namespace

int main() {
    test_query_by_exact_path_and_nested_children();
    test_query_by_explicit_id();
    test_unknown_declarations();
    test_ambiguous_declarations();
    test_owned_result_survives_document_destruction();
    test_owned_declared_interface_metadata();
    test_owned_annotation_declaration_query();
    test_owned_annotation_applications_query();
    test_owned_import_declaration_query();
    test_owned_child_generic_and_annotation_metadata();
    return 0;
}
