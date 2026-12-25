// SPDX-License-Identifier: Apache-2.0
#include "doc_citation.hpp"
#include <cassert>
#include <string>

using namespace cx;

int main() {
    const auto file = fs::current_path() / "sub" / ".." /
                      path("a b#%\xc3\xa9.hpp");
    const auto &encoded = reference::citation::uri(file);
    assert(encoded.starts_with("file:"));
    assert(encoded.ends_with("/a%20b%23%25%C3%A9.hpp"));
    assert(encoded.find("/sub/../") == string::npos);

    const auto known = reference::citation::position(file,
        Json{{"line", 2}, {"column", 3}, {"endLine", 4}});
    assert(known["kind"] == "file" && known["uri"] == encoded);
    assert(known["line"] == 2 && known["column"] == 3 && known["endLine"] == 4);

    const auto partial = reference::citation::position(file,
        Json{{"line", 2}, {"column", 0}, {"endLine", -1}});
    assert(partial["line"] == 2);
    assert(!partial.contains("column") && !partial.contains("endLine"));

    const auto unknown = reference::citation::position(file, Json::object());
    assert(unknown.size() == 2 && unknown["kind"] == "file");
    assert(unknown["uri"] == encoded);
}
