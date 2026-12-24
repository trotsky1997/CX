// SPDX-License-Identifier: Apache-2.0
#include "editor_folding_ranges.hpp"

#include <cassert>

namespace cx::editor::test {
namespace {

Session make_session(const string& text) {
    Session session;
    session.documents = Json::object();
    session.documents["file:///fold.cpp"] = {
        {"text", text}, {"version", 1}
    };
    return session;
}

Json request() {
    return {{"textDocument", {{"uri", "file:///fold.cpp"}, {"version", 1}}}};
}

} // namespace

void editor_folding_ranges_tests() {
    {
        auto session = make_session("#include <a>\n#include <b>\n\nint main() {\n  /* first\n     second */\n  if (true) {\n    return 0;\n  }\n}\n");
        const auto result = folding_ranges(session, request());
        assert(result.is_array());
        assert(result.size() == 4);
        assert(result.at(0).at("startLine") == 0);
        assert(result.at(0).at("endLine") == 1);
        assert(result.at(1).at("startLine") == 3);
        assert(result.at(2).at("kind") == "comment");
        assert(result.at(3).at("startLine") == 6);
    }
    {
        auto session = make_session("import alpha;\nimport beta;\n\nint value;\n");
        const auto result = folding_ranges(session, request());
        assert(result.size() == 1);
        assert(result.at(0).at("startLine") == 0);
        assert(result.at(0).at("endLine") == 1);
    }
    {
        auto session = make_session("{\r\n  value();\r\n}\r\n");
        session.client_capabilities = {{"textDocument", {{"foldingRange", {{"lineFoldingOnly", true}}}}}};
        const auto result = folding_ranges(session, request());
        assert(result.size() == 1);
        assert(result.at(0).at("startLine") == 0);
        assert(result.at(0).at("endLine") == 2);
        assert(!result.at(0).contains("startCharacter"));
        assert(!result.at(0).contains("endCharacter"));
    }
    {
        // UTF-16 character positions are retained when line folding is not requested.
        auto session = make_session("// 😀\n{\n  x();\n}\n");
        const auto result = folding_ranges(session, request());
        assert(result.size() == 1);
        assert(result.at(0).at("startCharacter") == 0);
        assert(result.at(0).at("endCharacter") == 1);
    }
    {
        auto session = make_session("  #if A\r\n#ifdef B\r\n#else\r\n#endif\r\n#elif C\r\n#ifndef D\r\n#endif\r\n#else\r\n#endif // done\r\n");
        const auto result = folding_ranges(session, request());
        assert(result.size() == 3);
        assert(result.at(0) == Json({{"startLine", 0}, {"endLine", 8}, {"startCharacter", 0}, {"endCharacter", 14}}));
        assert(result.at(1).at("startLine") == 1);
        assert(result.at(1).at("endLine") == 3);
        assert(result.at(2).at("startLine") == 5);
        assert(result.at(2).at("endLine") == 6);
    }
    {
        auto session = make_session("#endif\n#if LOST\n#ifdef OK\n#endif\n");
        const auto result = folding_ranges(session, request());
        assert(result.size() == 1);
        assert(result.at(0).at("startLine") == 2);
        assert(result.at(0).at("endLine") == 3);
    }
    {
        auto session = make_session("const char* s = \"#if FAKE\";\n/*\n#if FAKE\n#endif\n*/\n// #endif\n#if REAL\n#endif\n");
        const auto result = folding_ranges(session, request());
        assert(result.size() == 2);
        assert(result.at(0).at("kind") == "comment");
        assert(result.at(0).at("startLine") == 1);
        assert(result.at(1).at("startLine") == 6);
        assert(result.at(1).at("endLine") == 7);
    }
    {
        auto session = make_session("#if A\n{\n}\n#endif\n");
        session.client_capabilities = {{"textDocument", {{"foldingRange", {{"lineFoldingOnly", true}}}}}};
        const auto result = folding_ranges(session, request());
        assert(result.size() == 2);
        assert(result.at(0).at("startLine") == 0);
        assert(result.at(0).at("endLine") == 3);
        assert(!result.at(0).contains("startCharacter"));
        assert(!result.at(0).contains("endCharacter"));
        assert(result.at(1).at("startLine") == 1);
    }
}

} // namespace cx::editor::test
