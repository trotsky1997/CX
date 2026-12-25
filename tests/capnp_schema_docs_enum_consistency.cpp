// SPDX-License-Identifier: Apache-2.0
#include <cx/model/capnp_schema_docs.hpp>
#include <cassert>
#include <iostream>
using namespace cx::model::capnp::schema;
int main() {
    auto doc = parse(R"capnp(@0xaabbccddeeff0011;
enum Color @0xaabbccddeeff0012 { blue @1; red @0; }
)capnp");
    assert(doc);
    auto layout = layout_document(*doc);
    assert(layout && layout->enumerations.size() == 1);
    auto markdown = generate_markdown(*doc, *layout);
    assert(markdown && markdown->find("red") < markdown->find("blue"));
    auto bad = *layout;
    bad.file_id += 1;
    auto wrong_file = generate_markdown(*doc, bad);
    assert(!wrong_file && wrong_file.error().message == "Document and layout file ID mismatch");
    bad = *layout;
    bad.enumerations[0].id = 0xaabbccddeeff0013ULL;
    auto wrong_id = generate_markdown(*doc, bad);
    assert(!wrong_id && wrong_id.error().message == "Enumeration ID mismatch: Color");
    bad = *layout;
    bad.enumerations[0].enumerators.pop_back();
    auto missing = generate_markdown(*doc, bad);
    assert(!missing && missing.error().message == "Enumerator count mismatch: Color");
    bad = *layout;
    bad.enumerations[0].enumerators[0].name = "green";
    auto name = generate_markdown(*doc, bad);
    assert(!name && name.error().message == "Enumerator layout mismatch: Color");
    bad = *layout;
    bad.enumerations[0].enumerators[1].ordinal = 0;
    assert(!generate_markdown(*doc, bad));
    // Entire layouts from two other valid documents sharing the file ID
    // must not be paired with this shorter source document.
    auto with_struct = parse(R"capnp(@0xaabbccddeeff0011;
enum Color @0xaabbccddeeff0012 { blue @1; red @0; }
struct Extra { value @0 :UInt16; }
)capnp");
    assert(with_struct);
    auto extra_struct = layout_document(*with_struct);
    assert(extra_struct && generate_markdown(*with_struct, *extra_struct));
    auto mismatch_struct = generate_markdown(*doc, *extra_struct);
    assert(!mismatch_struct && mismatch_struct.error().message == "Unexpected structure layout: Extra");
    assert(mismatch_struct.error().location.offset == extra_struct->structures[0].location.offset);
    auto with_enum = parse(R"capnp(@0xaabbccddeeff0011;
enum Color @0xaabbccddeeff0012 { blue @1; red @0; }
enum Extra { only @0; }
)capnp");
    assert(with_enum);
    auto extra_enum = layout_document(*with_enum);
    assert(extra_enum && generate_markdown(*with_enum, *extra_enum));
    auto mismatch_enum = generate_markdown(*doc, *extra_enum);
    assert(!mismatch_enum && mismatch_enum.error().message == "Unexpected enumeration layout: Extra");
    // Separately parsed source and layout with identical IDs, names and
    // ordinals, but a different field's union membership.
    auto plain = parse(R"capnp(@0xaabbccddeeff0011;
struct Choice @0xaabbccddeeff0012 {
  first @0 :UInt16;
  second @1 :UInt16;
}
)capnp");
    auto choice = parse(R"capnp(@0xaabbccddeeff0011;
struct Choice @0xaabbccddeeff0012 {
  union {
    first @0 :UInt16;
    second @1 :UInt16;
  }
}
)capnp");
    assert(plain && choice);
    auto plain_layout = layout_document(*plain);
    auto choice_layout = layout_document(*choice);
    assert(plain_layout && choice_layout);
    auto plain_docs = generate_markdown(*plain, *plain_layout);
    auto choice_docs = generate_markdown(*choice, *choice_layout);
    assert(plain_docs && choice_docs);
    assert(choice_docs->find(" | Yes | ") != std::string::npos);
    assert(plain_docs->find(" | Yes | ") == std::string::npos);
    for (auto mismatch : {generate_markdown(*plain, *choice_layout),
                          generate_markdown(*choice, *plain_layout)}) {
        assert(!mismatch);
        assert(mismatch.error().message == "Field union membership mismatch: Choice.first");
    }
    auto annotated = parse(R"capnp(@0xaabbccddeeff0011;
annotation label @0xaabbccddeeff0012 (file, struct, field, enum, enumerant, interface) :Text;
$label("docs");
struct Example $label("structure") {
  value @0 :Text $label("a|b");
  enum Mode $label("enum") { ready @0 $label("member"); }
}
interface Service $label("interface") { ping @0 () -> (); }
)capnp");
    assert(annotated);
    auto annotated_layout = layout_document(*annotated);
    assert(annotated_layout);
    auto annotated_docs = generate_markdown(*annotated, *annotated_layout);
    assert(annotated_docs);
    for (std::string_view expected : {
             "## Annotation declarations",
             "<code>label @0xaabbccddeeff0012 (file, struct, field, enum, enumerant, interface) :Text</code> · Line 2, column 1",
             "File annotations: <code>$label(&quot;docs&quot;)</code> (Line 3, column 1)",
             "Annotations: <code>$label(&quot;structure&quot;)</code>",
             "Field <code>value</code> annotations: <code>$label(&quot;a&#124;b&quot;)</code>",
             "Annotations: <code>$label(&quot;enum&quot;)</code>",
             "Enumerant <code>ready</code> annotations: <code>$label(&quot;member&quot;)</code>",
             "Annotations: <code>$label(&quot;interface&quot;)</code>"})
        assert(annotated_docs->find(expected) != std::string::npos);
    assert(plain_docs->find("Annotation declarations") == std::string::npos);
    assert(plain_docs->find(" annotations:") == std::string::npos);
    std::cout << "PASS Capnp Markdown local annotation source reference\n";
    std::cout << "PASS Capnp Markdown union membership mismatch rejected in both directions\n";
    std::cout << "PASS Capnp Markdown unmatched extra layout declarations rejected\n";
    std::cout << "PASS Capnp schema Markdown enum and file identity consistency\n";
    const std::string invalid_source="# source\n   @1; struct Box { value @0 :UInt16; }";
    auto invalid_id=parse(invalid_source);
    assert(invalid_id);
    auto invalid_layout=layout_document(*invalid_id);
    assert(!invalid_layout && invalid_layout.error().message=="A standard schema file ID must have the high bit set");
    assert(invalid_layout.error().location.offset==invalid_source.find('@') &&
           invalid_layout.error().location.line==2 && invalid_layout.error().location.column==4);
    auto synthetic=*invalid_id;
    synthetic.file_id_location.reset();
    auto synthetic_error=layout_document(synthetic);
    assert(!synthetic_error && synthetic_error.error().location.offset==0 &&
           synthetic_error.error().location.line==1 && synthetic_error.error().location.column==1);
    const std::string shifted_source="# source\n  @0xaabbccddeeff0011; struct Box { value @0 :UInt16; }";
    auto shifted=parse(shifted_source);
    auto other_id=parse("@0xaabbccddeeff0012; struct Box { value @0 :UInt16; }");
    assert(shifted && other_id);
    auto shifted_layout=layout_document(*shifted), other_layout=layout_document(*other_id);
    assert(shifted_layout && other_layout && generate_markdown(*shifted,*shifted_layout));
    auto shifted_wrong_id=generate_markdown(*shifted,*other_layout);
    assert(!shifted_wrong_id && shifted_wrong_id.error().message=="Document and layout file ID mismatch");
    assert(shifted_wrong_id.error().location.offset==shifted_source.find('@') &&
           shifted_wrong_id.error().location.line==2 && shifted_wrong_id.error().location.column==3);
    std::cout << "PASS Capnp layout and Markdown file ID diagnostic source positions\n";
    // Real schema/layout pairs with matching identity, names and ordinals,
    // but changed builtin field types, including nested lists.
    auto numbers=parse("@0xaabbccddeeff0011; struct Box { value @0 :UInt16; }");
    auto texts=parse("@0xaabbccddeeff0011; struct Box { value @0 :Text; }");
    auto nested_numbers=parse("@0xaabbccddeeff0011; struct Box { value @0 :List(List(UInt16)); }");
    auto nested_texts=parse("@0xaabbccddeeff0011; struct Box { value @0 :List(List(Text)); }");
    assert(numbers && texts && nested_numbers && nested_texts);
    auto numbers_layout=layout_document(*numbers), texts_layout=layout_document(*texts);
    auto nested_numbers_layout=layout_document(*nested_numbers), nested_texts_layout=layout_document(*nested_texts);
    assert(numbers_layout && texts_layout && nested_numbers_layout && nested_texts_layout);
    assert(generate_markdown(*numbers,*numbers_layout) && generate_markdown(*texts,*texts_layout));
    assert(generate_markdown(*nested_numbers,*nested_numbers_layout) &&
           generate_markdown(*nested_texts,*nested_texts_layout));
    for(auto mismatch : {generate_markdown(*numbers,*texts_layout),
                        generate_markdown(*texts,*numbers_layout),
                        generate_markdown(*nested_numbers,*nested_texts_layout),
                        generate_markdown(*nested_texts,*nested_numbers_layout),
                        generate_markdown(*numbers,*nested_numbers_layout)})
        assert(!mismatch && mismatch.error().message=="Field builtin type mismatch: Box.value");
    auto named=parse("@0xaabbccddeeff0011; struct Box { value @0 :List(Item); struct Item {} }");
    assert(named);
    auto named_layout=layout_document(*named);
    assert(named_layout && generate_markdown(*named,*named_layout));
    std::cout << "PASS Capnp Markdown builtin field type correspondence\n";
    auto implicit_default=parse("@0xaabbccddeeff0011; struct Box { value @0 :UInt16; }");
    auto explicit_default=parse("@0xaabbccddeeff0011; struct Box { value @0 :UInt16 = 0; }");
    assert(implicit_default && explicit_default);
    auto implicit_layout=layout_document(*implicit_default), explicit_layout=layout_document(*explicit_default);
    assert(implicit_layout && explicit_layout);
    // An explicit zero and an implicit default have the same bits but distinct source metadata.
    const auto& implicit_value=implicit_layout->structures.front().fields.front().default_value;
    const auto& explicit_value=explicit_layout->structures.front().fields.front().default_value;
    assert(implicit_value.bits==explicit_value.bits && !implicit_value.explicit_value && explicit_value.explicit_value);
    assert(generate_markdown(*implicit_default,*implicit_layout) && generate_markdown(*explicit_default,*explicit_layout));
    for(auto mismatch : {generate_markdown(*implicit_default,*explicit_layout),
                        generate_markdown(*explicit_default,*implicit_layout)}) {
        assert(!mismatch && mismatch.error().message=="Field explicit default presence mismatch: Box.value");
        assert(mismatch.error().location.line==1);
    }
    auto explicit_pointer=parse("@0xaabbccddeeff0011; struct Box { value @0 :Text = \"hi\"; }");
    assert(explicit_pointer);
    auto pointer_layout=layout_document(*explicit_pointer);
    assert(pointer_layout && generate_markdown(*explicit_pointer,*pointer_layout));
    std::cout << "PASS Capnp Markdown explicit default source presence correspondence\n";
    auto generic_interface=parse(R"capnp(@0xaabbccddeeff0011;
struct Concrete { count @0 :UInt16; }
interface Reader(T,U) {
    exchange @0 (items :List(T), item :U) -> (result :T);
}
)capnp");
    assert(generic_interface);
    auto generic_docs_layout=layout_document(*generic_interface);
    // Only the concrete data declaration has a layout, never the interface.
    assert(generic_docs_layout && generic_docs_layout->structures.size()==1 &&
           generic_docs_layout->structures.front().name=="Concrete" &&
           generic_docs_layout->enumerations.empty());
    auto generic_docs=generate_markdown(*generic_interface,*generic_docs_layout);
    assert(generic_docs && generic_docs->find("## Reader")!=std::string::npos &&
           generic_docs->find("Type parameters: <code>T</code>, <code>U</code>")!=std::string::npos &&
           generic_docs->find("exchange @0 (items :List(T), item :U) -&gt; (result :T)")!=std::string::npos);
    auto generic_data=parse("@0xaabbccddeeff0011; struct Box(T) { value @0 :T; }");
    assert(generic_data);
    auto rejected_data=layout_document(*generic_data);
    assert(!rejected_data && rejected_data.error().message=="Generic declarations require an explicit concrete specialization before layout");
    auto capability_field=parse("@0xaabbccddeeff0011; interface Reader(T) {} struct Record { reader @0 :Reader; }");
    assert(capability_field);
    auto rejected_capability=layout_document(*capability_field);
    assert(!rejected_capability && rejected_capability.error().message=="Interface values require the native capability/RPC binding");
    std::cout << "PASS Capnp generic interface source docs without generic wire layout\n";
    // The layout itself retains source file identity provenance after its AST dies.
    const std::string provenance_source="# provenance\n    @0xaabbccddeeff0011; struct Box { value @0 :UInt16; }";
    auto owned_layout=[&] {
        auto source=parse(provenance_source);
        assert(source);
        return layout_document(*source);
    }();
    assert(owned_layout && owned_layout->file_id==0xaabbccddeeff0011ULL);
    assert(owned_layout->file_id_location && owned_layout->file_id_location->offset==provenance_source.find('@') &&
           owned_layout->file_id_location->line==2 && owned_layout->file_id_location->column==5);
    auto detached=parse(provenance_source);
    assert(detached);
    detached->file_id_location.reset();
    auto no_position=layout_document(*detached);
    assert(no_position && !no_position->file_id_location);
    std::cout << "PASS Capnp owning layout retains source file ID position\n";
}
