// SPDX-License-Identifier: Apache-2.0
#include "../support/cx/model/capnp_schema_docs.hpp"

#include <cassert>
#include <string>

using namespace cx::model::capnp::schema;

int main() {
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
    assert(text.find("| @2 | <code>unknown</code> | <code>Void</code> | Implicit | Yes |") != std::string::npos);
    assert(text.find("| @3 | <code>active</code> | <code>Bool</code> | Implicit | Yes |") != std::string::npos);
    assert(text.find("<code>pending</code>") != std::string::npos);
    assert(text.find("| @1 | <code>blue</code> | Line ") != std::string::npos);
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
    assert(empty_markdown->find("# Cap’n Proto schema reference") == 0);
}
