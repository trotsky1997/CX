// SPDX-License-Identifier: Apache-2.0
#include "editor_advanced_test.hpp"

using namespace cx;
using namespace cx::editor;
using namespace cx::editor::test;

namespace {
Json rename_file(const string& old_uri, const string& new_uri) {
    return {{"oldUri", old_uri}, {"newUri", new_uri}};
}

void check_edit(const Json& edits, const string& text, const string& old_argument,
                const string& new_argument) {
    const auto begin = text.find(old_argument);
    require(begin != string::npos, "expected include argument exists in fixture");
    const auto expected_range = range(text, begin, begin + old_argument.size());
    int matches = 0;
    for (const auto& edit : edits) {
        if (edit.at("range") == expected_range && edit.at("newText") == new_argument) ++matches;
    }
    require(matches == 1, "include argument has one edit with the expected range and replacement");
}
}

int main() { return run([] {
    Client client;
    require(cxlsp_capabilities(client.session).at("workspace").at("fileOperations").contains("willRename"),
            "willRename is advertised");

    const auto source = client.uri("src/main.cpp");
    const auto moved_source = client.uri("app/deep/main.cpp");
    const auto old_header = client.uri("inc/a.hpp");
    const auto new_header = client.uri("include/b.hpp");
    const auto second_header = client.uri("inc/second.h");
    const auto moved_second = client.uri("include/renamed.h");
    const auto other_source = client.uri("src/other.c");

    // The non-BMP character precedes the directive on the same line.
    // A comment is valid whitespace before a preprocessing directive.
    const string text =
        "/* \xF0\x9F\x98\x80 */ #include \"../inc/a.hpp\"\r\n"
        "#include \"../inc/second.h\"\r\n"
        "#include <../inc/a.hpp>\r\n"
        "// #include \"../inc/a.hpp\"\r\n"
        "/*\r\n#include \"../inc/a.hpp\"\r\n*/\r\n"
        "const char* raw = R\"tag(\r\n#include \"../inc/a.hpp\"\r\n)tag\";\r\n"
        "#include \\\r\n\"../inc/a.hpp\"\r\n"
        "#inc\\\r\nlude \"../inc/a.hpp\"\r\n"
        "#include \"../inc/unrelated.hpp\"\r\n";
    const string other = "#include \"../inc/a.hpp\"\r\n";
    client.open(source, text, 17);
    client.open(other_source, other, 4);
    client.open(old_header, "#pragma once\r\n", 2);
    const auto before = client.bindings();

    const auto unrelated = client.request("workspace/willRenameFiles", {{"files", Json::array({
        rename_file(client.uri("inc/missing.hpp"), client.uri("inc/new.hpp"))})}});
    require(unrelated.is_null(), "unrelated rename returns null");

    const auto result = client.request("workspace/willRenameFiles", {{"files", Json::array({
        rename_file(old_header, new_header),
        rename_file(source, moved_source),
        rename_file(second_header, moved_second)})}});
    require(result.contains("documentChanges") && result.at("documentChanges").is_array(),
            "client supporting documentChanges receives versioned edits");
    bool saw_source = false, saw_other = false;
    for (const auto& change : result.at("documentChanges")) {
        const auto& document = change.at("textDocument");
        const auto& edits = change.at("edits");
        if (document.at("uri") == source) {
            require(!saw_source && document.at("version") == 17, "source version is preserved");
            saw_source = true;
            require(edits.size() == 2, "only the two eligible include arguments are edited");
            check_edit(edits, text, "../inc/a.hpp", "../../include/b.hpp");
            check_edit(edits, text, "../inc/second.h", "../../include/renamed.h");
        } else if (document.at("uri") == other_source) {
            require(!saw_other && document.at("version") == 4, "other source version is preserved");
            saw_other = true;
            require(edits.size() == 1, "other open source has one include edit");
            check_edit(edits, other, "../inc/a.hpp", "../include/b.hpp");
        } else {
            require(false, "only open sources with matching includes receive text edits");
        }
    }
    require(saw_source && saw_other, "both open sources receive edits");
    require(client.bindings() == before, "rename request leaves open buffers and versions unchanged");
}); }
