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
        assert(result.at(0).at("kind") == "imports");
        assert(result.at(1).at("startLine") == 3);
        assert(!result.at(1).contains("kind"));
        assert(result.at(2).at("kind") == "comment");
        assert(result.at(3).at("startLine") == 6);
    }
    {
        auto session = make_session("import alpha;\nimport beta;\n\nint value;\n");
        const auto result = folding_ranges(session, request());
        assert(result.size() == 1);
        assert(result.at(0).at("startLine") == 0);
        assert(result.at(0).at("endLine") == 1);
        assert(result.at(0).at("kind") == "imports");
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
        // Nested braces share line coordinates, but not character ranges.
        auto session = make_session("{{\n  x();\n}}\n{\n  y();\n}\n");
        auto all = folding_ranges(session, request());
        assert(all.size() == 3);
        assert(all[0]["startCharacter"] == 0 && all[1]["startCharacter"] == 1);
        auto& caps = session.client_capabilities["textDocument"]["foldingRange"];
        caps["lineFoldingOnly"] = true;
        caps["rangeLimit"] = 2;
        auto lines = folding_ranges(session, request());
        assert(lines.size() == 2);
        assert(lines[0] == Json({{"startLine", 0}, {"endLine", 2}}));
        assert(lines[1] == Json({{"startLine", 3}, {"endLine", 5}}));
        caps.erase("rangeLimit");
        assert(folding_ranges(session, request()) == lines);
        caps["lineFoldingOnly"] = false;
        assert(folding_ranges(session, request()) == all);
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
    {
        const string text = "const auto raw = R\"tag(\n#include <z>\n#include <a>\n)tag\";\n"
                            "/*\nimport x;\nimport y;\n*/\n"
                            "#include <z>\n#include <a>\n";
        auto session = make_session(text);
        const auto result = folding_ranges(session, request());
        assert(result.size() == 2);
        assert(result[0]["kind"] == "comment" && result[0]["startLine"] == 4);
        assert(result[1]["startLine"] == 8 && result[1]["endLine"] == 9);
        assert(result[1]["kind"] == "imports");
    }

    {
        const string text="  // first\r\n\t// second 😀\r\n\r\n"
            "// isolated\r\nint x; // trailing\r\nint y; // trailing\r\n"
            "const auto raw=R\"tag(\r\n// fake\r\n// fake\r\n)tag\";\r\n"
            "// next\r\n// final\r\n";
        auto session=make_session(text);
        const auto result=folding_ranges(session,request());
        assert(result.size()==2);
        assert(result[0]==Json({{"kind","comment"},{"startLine",0},{"startCharacter",2},{"endLine",1},{"endCharacter",13}}));
        assert(result[1]==Json({{"kind","comment"},{"startLine",10},{"startCharacter",0},{"endLine",11},{"endCharacter",8}}));
        session.client_capabilities["textDocument"]["foldingRange"]["lineFoldingOnly"]=true;
        assert(folding_ranges(session,request())==Json::array({
            {{"kind","comment"},{"startLine",0},{"endLine",1}},{{"kind","comment"},{"startLine",10},{"endLine",11}}}));
        session=make_session("// spliced\\\ncontinued\n// only\n");
        assert(folding_ranges(session,request()).empty());
    }
    {
        auto session=make_session("f(\r\n  a[\r\n    i\r\n  ],\r\n  3\r\n);\r\n"
            "int a[\r\n  3\r\n];\r\nf(a[0]);\r\n"
            "const auto raw=R\"tag(\n(\n)\n[\n]\n)tag\";\n"
            "(\n]\n");
        auto r=folding_ranges(session,request());
        const Json expected=Json::array({
            {{"startLine",0},{"startCharacter",1},{"endLine",5},{"endCharacter",1}},
            {{"startLine",1},{"startCharacter",3},{"endLine",3},{"endCharacter",3}},
            {{"startLine",6},{"startCharacter",5},{"endLine",8},{"endCharacter",1}}
        });
        assert(r==expected);
        session.client_capabilities["textDocument"]["foldingRange"]={{"lineFoldingOnly",true},{"rangeLimit",2}};
        assert(folding_ranges(session,request())==Json::array({
            {{"startLine",0},{"endLine",5}},{{"startLine",1},{"endLine",3}}}));
    }
    {
        auto session=make_session("#pragma endregion\r\n # pragma region outer\r\n"
            "#if FLAG\r\n#pragma region inner\r\nint x;\r\n#pragma endregion\r\n#endif\r\n"
            "#pragma endregion outer\r\n#pragma regional\r\n#pragma endregional\r\n"
            "const auto raw=R\"tag(\n#pragma region fake\n#pragma endregion\n)tag\";\n"
            "#pragma region unclosed\n");
        auto r=folding_ranges(session,request());
        assert(r==Json::array({
            {{"startLine",1},{"startCharacter",0},{"endLine",7},{"endCharacter",23},{"kind","region"}},
            {{"startLine",2},{"startCharacter",0},{"endLine",6},{"endCharacter",6}},
            {{"startLine",3},{"startCharacter",0},{"endLine",5},{"endCharacter",17},{"kind","region"}}
        }));
        session.client_capabilities["textDocument"]["foldingRange"]={{"lineFoldingOnly",true}};
        assert(folding_ranges(session,request())==Json::array({
            {{"startLine",1},{"endLine",7},{"kind","region"}},{{"startLine",2},{"endLine",6}},
            {{"startLine",3},{"endLine",5},{"kind","region"}}
        }));
    }
    {
        auto session = make_session("#include <a>\n#include <b>\n{\n{\n}\n}\n");
        const auto all = folding_ranges(session, request());
        assert(all.size() == 3);
        auto& caps = session.client_capabilities["textDocument"]["foldingRange"];
        caps["rangeLimit"] = 2;
        const auto limited = folding_ranges(session, request());
        assert(limited.size() == 2 && limited[0] == all[0] && limited[1] == all[1]);
        caps["rangeLimit"] = 0;
        assert(folding_ranges(session, request()).empty());
        caps["rangeLimit"] = -1;
        caps["lineFoldingOnly"] = "true";
        assert(folding_ranges(session, request()) == all);
        caps["rangeLimit"] = 1;
        caps["lineFoldingOnly"] = true;
        const auto line_only = folding_ranges(session, request());
        assert(line_only.size() == 1 && !line_only[0].contains("startCharacter"));
        assert(line_only[0]["kind"] == "imports");
    }

}

} // namespace cx::editor::test

int main() { cx::editor::test::editor_folding_ranges_tests(); }
