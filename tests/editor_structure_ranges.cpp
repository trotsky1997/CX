// SPDX-License-Identifier: Apache-2.0
// Session-level structural range tests. Link with the normal CX objects.
#include "editor_structure_ranges.hpp"

#include <functional>
#include <iostream>
#include <stdexcept>

namespace {
using namespace cx;
using namespace cx::editor;

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

const string uri = "file:///structure.cpp";

Session open_document(const string& text, int version = 1) {
    Session session;
    session.documents[uri] = {{"uri", uri}, {"languageId", "cpp"},
                              {"version", version}, {"text", text}};
    return session;
}

Json request() {
    return {{"textDocument", {{"uri", uri}}}};
}

Json selection_request(const string& text, const std::vector<std::size_t>& offsets) {
    auto params = request();
    params["positions"] = Json::array();
    for (const auto offset : offsets) params["positions"].push_back(offset_position(text, offset));
    return params;
}

Json range(const string& text, std::size_t begin, std::size_t end) {
    return {{"start", offset_position(text, begin)}, {"end", offset_position(text, end)}};
}

void expect_fault(const std::function<void()>& action, int code) {
    try {
        action();
    } catch (const RpcFault& fault) {
        require(fault.code == code, "unexpected RPC fault code");
        return;
    }
    throw std::runtime_error("expected an RPC fault");
}

void folds_use_current_text() {
    const string text = "#define BRACES { \\\n }\n"
                        "const char* s = R\"tag({\n})tag\";\n"
                        "int f() {\n"
                        "  /* comment {\n     } */\n"
                        "  if (true) {\n    return 1;\n  }\n"
                        "  return 0;\n}\n";
    auto session = open_document(text, 7);
    auto params = request();
    params["textDocument"]["version"] = 7;
    const auto folds = structural_folding_ranges(session, params);
    require(folds.size() == 3, "only balanced code braces and block comment fold");
    const auto outer = text.find('{', text.find("int f"));
    const auto outer_end = text.rfind('}') + 1;
    require(folds[0]["startLine"] == offset_position(text, outer)["line"] &&
            folds[0]["endLine"] == offset_position(text, outer_end)["line"], "outer brace fold");
    require(folds[1]["kind"] == "comment", "block comment fold kind");
    require(!folds[2].contains("kind"), "brace fold has no invented kind");
    const string changed = "int x = 0;\n";
    session.documents[uri]["text"] = changed;
    session.documents[uri]["version"] = 8;
    require(structural_folding_ranges(session, request()).empty(), "unsaved replacement changes folds");
    expect_fault([&] { structural_folding_ranges(session, params); }, -32802);
}

void utf16_nested_selection() {
    const string text = "// \xF0\x9F\x98\x80\r\n"
                        "int f() {\r\n"
                        "  return call(\"\xF0\x9F\x98\x80\", value[2]);\r\n"
                        "}\r\n";
    auto session = open_document(text);
    const auto word = text.find("value");
    const auto cursor = word + 2;
    const auto result = structural_selection_ranges(session, selection_request(text, {cursor, 0, text.size()}));
    require(result.size() == 3, "one selection per position");
    require(result[0]["range"] == range(text, word, word + 5), "identifier selection uses source bytes");
    auto parent = result[0]["parent"];
    const auto bracket = text.find('[', word);
    require(parent["range"] == range(text, bracket, bracket + 3), "balanced subscript parent");
    std::size_t previous_begin = bracket;
    std::size_t previous_end = bracket + 3;
    while (parent.contains("parent")) {
        parent = parent["parent"];
        const auto begin = position_offset(text, parent["range"]["start"]);
        const auto end = position_offset(text, parent["range"]["end"]);
        require(begin <= previous_begin && end >= previous_end &&
                (begin < previous_begin || end > previous_end), "strictly nested selection parents");
        previous_begin = begin;
        previous_end = end;
    }
    require(previous_begin == 0 && previous_end == text.size(), "document is outermost parent");
    const auto emoji = text.find("\xF0\x9F\x98\x80", text.find("return"));
    const auto after_emoji = offset_position(text, emoji + 4);
    require(after_emoji["character"].get<int>() == offset_position(text, emoji)["character"].get<int>() + 2,
            "non-BMP character occupies two UTF-16 units");
    const auto literal_result = structural_selection_ranges(session, selection_request(text, {emoji}));
    const auto quote = emoji - 1;
    require(literal_result[0]["range"] == range(text, quote, emoji + 5), "literal is one opaque token");
    require(result[1].contains("range") && result[2].contains("range"), "boundary selections exist");
}

void incomplete_and_opaque() {
    const string text = "int f() {\n  const char* s = \"} [ (\";\n"
                        "  /* { [ */\n  int a[2];\n  {\n    x();\n  }\n  /* unfinished";
    auto session = open_document(text);
    const auto folds = structural_folding_ranges(session, request());
    require(folds.size() == 1, "only completed inner brace folds in incomplete source");
    const auto inner = text.find("  {\n") + 2;
    require(folds[0]["startLine"] == offset_position(text, inner)["line"], "unclosed outer scope is omitted");
    const auto at_string = text.find("} [ (") + 2;
    const auto selections = structural_selection_ranges(session, selection_request(text, {at_string}));
    const auto quote = text.find('"');
    const auto quote_end = text.find('"', quote + 1) + 1;
    require(selections[0]["range"] == range(text, quote, quote_end), "literal punctuation does not open scopes");
    const string mismatched = "{\n  [\n  }\n  ]\n";
    session.documents[uri]["text"] = mismatched;
    require(structural_folding_ranges(session, request()).empty(), "mismatched delimiters do not fold");
    const string broken_literal = "{\n  \"unterminated }\n}\n";
    session.documents[uri]["text"] = broken_literal;
    require(structural_folding_ranges(session, request()).empty(), "lexical failure does not invent closing braces");
}

void malformed_and_stale() {
    const string text = "int x;\n";
    auto session = open_document(text, 4);
    expect_fault([&] { structural_folding_ranges(session, nullptr); }, -32602);
    expect_fault([&] { structural_selection_ranges(session, request()); }, -32602);
    auto params = request();
    params["positions"] = Json::array({{{"line", -1}, {"character", 0}}});
    expect_fault([&] { structural_selection_ranges(session, params); }, -32602);
    params["positions"] = Json::array({{{"line", 0}, {"character", "2"}}});
    expect_fault([&] { structural_selection_ranges(session, params); }, -32602);
    params["positions"] = Json::array();
    require(structural_selection_ranges(session, params).empty(), "empty positions produce empty result");
    params["textDocument"]["version"] = 3;
    expect_fault([&] { structural_selection_ranges(session, params); }, -32802);
    params["textDocument"]["uri"] = "file:///closed.cpp";
    expect_fault([&] { structural_selection_ranges(session, params); }, -32602);
    session.documents[uri]["text"] = "";
    const auto empty = structural_selection_ranges(session, selection_request("", {0}));
    require(empty.size() == 1 && empty[0]["range"] == range("", 0, 0), "empty document selection");
}

void bounded_output() {
    string text(100, '{');
    text += "\nvalue\n";
    text.append(100, '}');
    auto session = open_document(text);
    const auto selections = structural_selection_ranges(session, selection_request(text, {text.find("value") + 2}));
    auto node = selections[0];
    std::size_t depth = 1;
    while (node.contains("parent")) { node = node["parent"]; ++depth; }
    require(depth <= 32, "selection nesting is bounded");
    text.clear();
    for (int i = 0; i < 4100; ++i) text += "{\n}\n";
    session.documents[uri]["text"] = text;
    const auto folds = structural_folding_ranges(session, request());
    require(folds.size() == 4096, "fold output is bounded");
}

} // namespace

int main() {
    int failures = 0;
    const auto test = [&](const char* name, const std::function<void()>& action) {
        try { action(); }
        catch (const std::exception& error) {
            ++failures;
            std::cerr << name << ": " << error.what() << '\n';
        }
    };
    test("current text", folds_use_current_text);
    test("UTF-16 selections", utf16_nested_selection);
    test("incomplete source", incomplete_and_opaque);
    test("invalid requests", malformed_and_stale);
    test("bounded output", bounded_output);
    return failures ? 1 : 0;
}
