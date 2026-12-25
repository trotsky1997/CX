// SPDX-License-Identifier: Apache-2.0
#include <cx/model/capnp_schema_docs.hpp>
#include <cx/model/capnp_schema_bundle.hpp>
#include <cx/model/capnp_schema_method_lookup.hpp>
#include <array>
#include <iostream>

#include <cassert>
#include <string>

using namespace cx::model::capnp::schema;

namespace {
void owned_bundle_reference_and_interface_index() {
    namespace idx = cx::model::capnp::interface_index;
    std::string reference;
    std::optional<MethodDescription> inherited;
    std::size_t method_count = 0;
    {
        auto bundle = CapnpSchemaBundle::create("/docs", {
            {"root.capnp", "@0xbabbccddeeff0011; using Types = import \"types.capnp\";"},
            {"types.capnp", R"capnp(@0xbabbccddeeff0012;
struct Item {
    union { missing @0 :Void; value @1 :Text; }
    enum State { initial @0; complete @1; }
    state @2 :State;
}
interface Base @0xbabbccddeeff0013 { read @0 (key :Text) -> (value :Text); }
interface Service @0xbabbccddeeff0014 extends(Base) { reset @0 () -> (ok :Bool); }
)capnp"}});
        assert(bundle);
        auto graph = bundle->parse_graph("root.capnp");
        assert(graph && graph->nodes.size() == 2);
        const auto* types = graph->resolve_alias(graph->root_identity, "Types");
        assert(types && types->identity == "/docs/types.capnp");
        auto layout = layout_document(types->document);
        assert(layout && layout->structures.size() == 1 && layout->enumerations.size() == 1);
        auto docs = generate_markdown(types->document, *layout);
        assert(docs && docs->find("## Item.State") != std::string::npos);
        assert(docs->find("| 0 | <code>missing</code> | <code>Void</code> | — | Yes | Line 3") != std::string::npos);
        assert(docs->find("| 1 | <code>complete</code> | Line 4") != std::string::npos);
        assert(docs->find("Extends: <code>Base</code>") != std::string::npos);
        assert(docs->find("read @0 (key :Text) -&gt; (value :Text)") != std::string::npos);
        auto built = build_interface_index(types->document, "Service");
        assert(built && built->methods().size() == 2);
        std::array<idx::Index, 1> indices{std::move(*built)};
        auto method = lookup_method(types->document, std::uint64_t{0xbabbccddeeff0014ULL},
                                    "Base", std::uint16_t{0}, indices);
        assert(method && method->method.name == "read" &&
               method->method.results[0].type.name == "Text");
        auto ambiguous = lookup_method(types->document, std::uint64_t{0xbabbccddeeff0014ULL},
                                       std::uint16_t{0}, indices);
        assert(!ambiguous && ambiguous.error() == MethodLookupError::ambiguous_method);
        auto wrong = *layout;
        wrong.enumerations.clear();
        assert(!generate_markdown(types->document, wrong));
        auto missing = bundle->parse_graph("absent.capnp");
        assert(!missing && missing.error().kind == BundleErrorKind::missing_source);
        reference = std::move(*docs);
        inherited = std::move(*method);
        method_count = indices[0].methods().size();
    }
    assert(inherited && inherited->declaring_interface == "Base" && inherited->method.name == "read");
    assert(reference.find("## Service") != std::string::npos);
    std::cout << "reference_bytes=" << reference.size() << " graph_sources=2 method_entries="
              << method_count << " qualified_method_ordinal=" << inherited->method.ordinal
              << " diagnostics=3 owning_after_release=2\n";
}
}

int main() {
    owned_bundle_reference_and_interface_index();
    constexpr auto source = R"capnp(@0xaabbccddeeff0011;
struct Person {
  name @0 :Text = "A|B <tag> & value";
  age @1 :UInt16 = 42;
  union {
    unknown @2 :Void;
    active @3 :Bool;
  }
  enum Status {
    pending @0;
    done @1;
  }
  status @4 :Status = pending;
}
enum Color {
  red @0;
  blue @1;
}
)capnp";
    auto document = parse(source);
    assert(document);
    auto layout = layout_document(*document);
    assert(layout);
    auto markdown = generate_markdown(*document, *layout);
    assert(markdown);
    const auto& text = *markdown;
    assert(text.find("0xaabbccddeeff0011") != std::string::npos);
    assert(text.find("## Person\n") != std::string::npos);
    assert(text.find("## Person.Status\n") != std::string::npos);
    assert(text.find("## Color\n") != std::string::npos);
    assert(text.find("id=\"schema-506572736f6e\"") != std::string::npos);
    assert(text.find("id=\"schema-506572736f6e2e537461747573\"") != std::string::npos);
    assert(text.find("<code>UInt16</code>") != std::string::npos);
    assert(text.find("<code>42</code>") != std::string::npos);
    assert(text.find("A&#124;B &lt;tag&gt; &amp; value") != std::string::npos);
    assert(text.find("| 2 | <code>unknown</code> | <code>Void</code> | — | Yes |") != std::string::npos);
    assert(text.find("| 3 | <code>active</code> | <code>Bool</code> | — | Yes |") != std::string::npos);
    assert(text.find("<code>pending</code>") != std::string::npos);
    assert(text.find("| 1 | <code>blue</code> | Line ") != std::string::npos);
    assert(text.find("Line 3, column 3") != std::string::npos);
    assert(text.find("## Person\n") < text.find("## Person.Status\n"));
    assert(text.find("## Person.Status\n") < text.find("## Color\n"));

    auto wrong_id = *layout;
    ++wrong_id.file_id;
    assert(!generate_markdown(*document, wrong_id));
    auto missing_structure = *layout;
    missing_structure.structures.clear();
    assert(!generate_markdown(*document, missing_structure));
    auto wrong_field = *layout;
    assert(!wrong_field.structures.empty());
    wrong_field.structures.front().fields.front().name = "different";
    assert(!generate_markdown(*document, wrong_field));

    auto empty_document = parse("@0xaabbccddeeff0011;");
    assert(empty_document);
    auto empty_layout = layout_document(*empty_document);
    assert(empty_layout);
    auto empty_markdown = generate_markdown(*empty_document, *empty_layout);
    assert(empty_markdown);
    assert(empty_markdown->find("# Cap'n Proto schema\n\n") == 0 &&
           empty_markdown->find("File ID: <code>0xaabbccddeeff0011</code>") != std::string::npos &&
           empty_markdown->find("## ") == std::string::npos);
}
