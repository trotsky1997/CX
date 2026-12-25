// SPDX-License-Identifier: Apache-2.0
#include "cx/model/capnp_specialize.hpp"
#include "cx/model/capnp_schema_layout.hpp"
#include "cx/model/capnp_schema_emit.hpp"

#include <cassert>
#include <string>
#include <iostream>

using namespace cx::model::capnp::schema;

int main() {
    const std::string source=R"(@0xabcdef1234567890;
struct Box(T) {
  value @0 :T;
  items @1 :List(T);
  rows @2 :List(List(T));
}
)";
    auto parsed=parse(source);
    assert(parsed);
    assert(parsed->declarations.size() == 1);
    const auto& original=parsed->declarations.front();
    assert(original.generic_parameters.size() == 1);

    Specialization request{"Box", {Type{"Text", {}}}, "TextBox", std::nullopt};
    auto result=specialize(*parsed, request);
    assert(result);
    assert(result->name == "TextBox");
    assert(!result->id);
    assert(result->generic_parameters.empty());
    assert(result->fields.size() == 3);
    assert(result->fields[0].type.name == "Text");
    assert(result->fields[1].type.name == "List");
    assert(result->fields[1].type.arguments[0].name == "Text");
    assert(result->fields[2].type.arguments[0].arguments[0].name == "Text");
    for (std::size_t i=0; i<result->fields.size(); ++i) {
        const auto& a=original.fields[i];
        const auto& b=result->fields[i];
        assert(a.name == b.name && a.ordinal == b.ordinal);
        assert(a.default_expression == b.default_expression);
        assert(a.union_member == b.union_member);
        assert(a.location.offset == b.location.offset);
        assert(a.annotations.size() == b.annotations.size());
    }
    assert(original.fields[0].type.name == "T");

    Document derivative;
    derivative.file_id=parsed->file_id;
    derivative.declarations.push_back(*result);
    // Formatting and reparsing the generic source retain both the parameter
    // and nested argument structure. Formatting the derivative emits concrete
    // source, independently reparsed before the native layout consumer.
    auto generic_source=emit(*parsed);
    assert(generic_source);
    auto generic_again=parse(*generic_source);
    assert(generic_again&&generic_again->declarations[0].generic_parameters[0]=="T");
    assert(generic_again->declarations[0].fields[2].type.arguments[0].arguments[0].name=="T");
    auto specialized_source=emit(derivative);
    assert(specialized_source);
    auto specialized_again=parse(*specialized_source);
    assert(specialized_again&&specialized_again->declarations[0].generic_parameters.empty());
    auto layout=layout_document(*specialized_again);
    assert(layout);
    assert(layout->structures.size() == 1);
    assert(layout->structures[0].name == "TextBox");
    assert(layout->structures[0].fields.size() == 3);
    assert(layout->structures[0].fields[0].type.kind == WireType::text);
    assert(layout->structures[0].fields[1].type.kind == WireType::list);
    assert(layout->structures[0].fields[1].type.arguments[0].kind == WireType::text);
    assert(layout->structures[0].fields[2].type.arguments[0].arguments[0].kind == WireType::text);

    request.id=0xabcdef1234567891ULL;
    auto identified=specialize(*parsed, request);
    assert(identified && identified->id == request.id);

    request.arguments.clear();
    auto arity=specialize(*parsed, request);
    assert(!arity);
    assert(arity.error().location.offset == original.location.offset);
    request.arguments={Type{"Text", {}}, Type{"Data", {}}};
    assert(!specialize(*parsed, request));
    request.arguments={Type{"T", {}}};
    auto unresolved=specialize(*parsed, request);
    assert(!unresolved);
    request.arguments={Type{"Box", {Type{"Text", {}}}}};
    assert(!specialize(*parsed, request));
    request.arguments={Type{"List", {}}};
    assert(!specialize(*parsed, request));

    auto recursive=parse("@0xabcdef1234567890; struct Node(T) { next @0 :Node(T); }");
    assert(recursive);
    auto rejected=specialize(*recursive, Specialization{"Node", {Type{"Text", {}}}, "TextNode", {}});
    assert(!rejected);
    assert(rejected.error().location.offset == recursive->declarations[0].fields[0].location.offset);
    std::cout<<"PASS generic parse/format/local specialization workflow\n"
             <<"Observed generic_source_bytes="<<generic_source->size()
             <<" specialized_source_bytes="<<specialized_source->size()
             <<" concrete_fields="<<layout->structures[0].fields.size()
             <<" nested_type_depth=2 generic_parameter="<<generic_again->declarations[0].generic_parameters[0]
             <<" concrete_nested_leaf="<<specialized_again->declarations[0].fields[2].type.arguments[0].arguments[0].name
             <<" arity_error_source_offset="<<arity.error().location.offset
             <<" recursive_error_source_offset="<<rejected.error().location.offset<<"\n";
}
