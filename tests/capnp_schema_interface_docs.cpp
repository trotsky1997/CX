// SPDX-License-Identifier: Apache-2.0
#include "support/cx/model/capnp_schema_docs.hpp"

#include <iostream>
#include <string>
#include <string_view>

namespace schema = cx::model::capnp::schema;

namespace {

bool contains(std::string_view text, std::string_view expected) {
    if (text.find(expected) != std::string_view::npos) return true;
    std::cerr << "Missing documentation fragment: " << expected << '\n';
    return false;
}

} // namespace

int main() {
    constexpr std::string_view source = R"capnp(
@0xded0b8c7a6154321;
struct Request {
  union {
    text @0 :Text;
    count @1 :UInt32;
  }
}
enum Status {
  pending @0;
  ready @1;
}
interface Base {
  ping @0 () -> (ok :Bool);
}
interface Service extends(Base) {
  fetch @0 (request :Request, limit :UInt32) -> (status :Status, value :Text);
  reset @1 () -> ();
}
)capnp";
    auto document = schema::parse(source);
    if (!document) {
        std::cerr << "Parse failed: " << document.error().message << '\n';
        return 1;
    }
    auto layout = schema::layout_document(*document);
    if (!layout) {
        std::cerr << "Layout failed: " << layout.error().message << '\n';
        return 1;
    }
    auto markdown = schema::generate_markdown(*document, *layout);
    if (!markdown) {
        std::cerr << "Documentation failed: " << markdown.error().message << '\n';
        return 1;
    }
    bool ok = true;
    for (auto fragment : {
             "## Request", "## Status", "## Base", "## Service",
             "Interface · Line", "Extends: <code>Base</code>",
             "| Ordinal | Field | Type | Default | Union | Source |",
             "| 0 | <code>text</code> | <code>Text</code> | — | Yes |",
             "| 1 | <code>count</code> | <code>UInt32</code> | — | Yes |",
             "| 0 | <code>pending</code> |",
             "ping @0 () -&gt; (ok :Bool)",
             "fetch @0 (request :Request, limit :UInt32) -&gt; (status :Status, value :Text)",
             "reset @1 () -&gt; ()"}) {
        if (!contains(*markdown, fragment)) ok = false;
    }
    return ok ? 0 : 1;
}
