// SPDX-License-Identifier: Apache-2.0
// Source-only unit test for semantic_tokens_range; link with the editor sources.
#include "../src/editor_semantic_range_tokens.hpp"
#include <cassert>

int main() {
    using namespace cx::editor;
    using cx::Json;
    using cx::string;
    Session session;
    const string uri = "file:///range.cpp";
    const string text = "ab\n\xF0\x9F\x98\x80xyz\nend";
    session.documents[uri] = {{"uri", uri}, {"version", 1}, {"text", text}};
    session.facts["documents"][uri] = {
        {"semantic", Json::array({
            Json{{"range", {{"start", {{"line", 0}, {"character", 0}}}, {"end", {{"line", 0}, {"character", 2}}}}}, {"type", 1}, {"modifiers", 0}},
            Json{{"range", {{"start", {{"line", 1}, {"character", 0}}}, {"end", {{"line", 1}, {"character", 5}}}}}, {"type", 2}, {"modifiers", 4}},
            Json{{"range", {{"start", {{"line", 2}, {"character", 0}}}, {"end", {{"line", 2}, {"character", 3}}}}}, {"type", 3}, {"modifiers", 0}}
        })}
    };

    const auto result = semantic_tokens_range(session, {
        {"textDocument", {{"uri", uri}}},
        {"range", {{"start", {{"line", 1}, {"character", 2}}}, {"end", {{"line", 2}, {"character", 2}}}}}
    });
    // Clipping starts after the astral character (two UTF-16 units), then the
    // next line starts at character zero. Delta encoding remains document-relative.
    assert(result == Json::array({1, 2, 3, 2, 4, 1, 0, 2, 3, 0}));

    const auto empty = semantic_tokens_range(session, {
        {"textDocument", {{"uri", uri}}},
        {"range", {{"start", {{"line", 0}, {"character", 2}}}, {"end", {{"line", 1}, {"character", 0}}}}}
    });
    assert(empty == Json::array());

    for (const string separator : {"\r", "\r\n"}) {
        session.documents[uri]["text"] = "ab" + separator + "\xF0\x9F\x98\x80xyz";
        session.facts["documents"][uri]["semantic"] = Json::array({
            Json{{"range", {{"start", {{"line", 0}, {"character", 0}}},
                            {"end", {{"line", 1}, {"character", 5}}}}},
                 {"type", 2}, {"modifiers", 4}}
        });
        const auto clipped = semantic_tokens_range(session, {
            {"textDocument", {{"uri", uri}}},
            {"range", {{"start", {{"line", 0}, {"character", 1}}},
                       {"end", {{"line", 1}, {"character", 2}}}}}
        });
        assert(clipped == Json::array({0, 1, 1, 2, 4, 1, 0, 2, 2, 4}));
        const auto complete = semantic_tokens_document(session,
            session.documents[uri]["text"].get_ref<const string&>(), session.facts["documents"][uri]["semantic"]);
        assert(complete == Json::array({0,0,2,2,4, 1,0,5,2,4}));
        const auto full_range = semantic_tokens_range(session, {
            {"textDocument", {{"uri", uri}}},
            {"range", {{"start", {{"line", 0}, {"character", 0}}},
                       {"end", {{"line", 1}, {"character", 5}}}}}
        });
        assert(full_range == complete);
        const auto line_break_only = semantic_tokens_range(session, {
            {"textDocument", {{"uri", uri}}},
            {"range", {{"start", {{"line", 0}, {"character", 2}}},
                       {"end", {{"line", 1}, {"character", 0}}}}}
        });
        assert(line_break_only.empty());
    }
    session.documents[uri]["text"] = text;

    // Legacy/fallback token reports must not bypass explicit source bindings.
    const Json request{{"textDocument", {{"uri", uri}}},
        {"range", {{"start", {{"line", 0}, {"character", 0}}},
                   {"end", {{"line", 1}, {"character", 5}}}}}};
    auto& fallback = session.facts["documents"][uri];
    fallback["version"] = 1;
    fallback["sourceText"] = text;
    fallback["snapshot"] = session.snapshot;
    assert(!semantic_tokens_range(session, request).empty());
    fallback["version"] = 1.0;
    assert(semantic_tokens_range(session, request).empty());
    fallback["version"] = 1;
    auto malformed_version = request;
    malformed_version["textDocument"]["version"] = 1.0;
    bool version_fault = false;
    try { (void)semantic_tokens_range(session, malformed_version); }
    catch(const RpcFault& fault) { version_fault = fault.code == -32802; }
    assert(version_fault);
    malformed_version["textDocument"]["version"] = 1;
    assert(!semantic_tokens_range(session, malformed_version).empty());
    fallback["sourceText"] = "other source";
    assert(semantic_tokens_range(session, request).empty());
    fallback["sourceText"] = text;
    fallback["snapshot"] = session.snapshot + 1;
    assert(semantic_tokens_range(session, request).empty());
    fallback["snapshot"] = session.snapshot;
    session.facts["snapshot"] = session.snapshot + 1;
    assert(semantic_tokens_range(session, request).empty());
    session.facts["snapshot"] = session.snapshot;
    assert(!semantic_tokens_range(session, request).empty());
    session.local_provider = true;
    session.local_documents[uri] = fallback;
    session.local_documents[uri].erase("sourceText");
    session.local_documents[uri]["text"] = "stale local text";
    assert(semantic_tokens_range(session, request).empty());
    session.local_documents[uri]["text"] = text;
    assert(!semantic_tokens_range(session, request).empty());
    session.local_provider = false;

    {
        Session overlapping;
        overlapping.documents[uri] = {{"uri", uri}, {"version", 1}, {"text", "abcdef"}};
        const auto make_token = [](int start, int end, int type) {
            return Json{{"range", {{"start", {{"line", 0}, {"character", start}}},
                                    {"end", {{"line", 0}, {"character", end}}}}},
                        {"type", type}, {"modifiers", 0}};
        };
        overlapping.facts["documents"][uri]["semantic"] =
            Json::array({make_token(1,4,2), make_token(0,3,1), make_token(3,5,3)});
        const Json whole{{"textDocument", {{"uri", uri}}},
            {"range", {{"start", {{"line", 0}, {"character", 0}}},
                       {"end", {{"line", 0}, {"character", 6}}}}}};
        const auto standard = semantic_tokens_range(overlapping, whole);
        assert(standard == Json::array({0,0,3,1,0, 0,3,2,3,0}));
        assert(semantic_tokens_document(overlapping,"abcdef",overlapping.facts["documents"][uri]["semantic"]) == standard);
        overlapping.client_capabilities["textDocument"]["semanticTokens"]["overlappingTokenSupport"] = true;
        assert(semantic_tokens_range(overlapping, whole) ==
            Json::array({0,0,3,1,0, 0,1,3,2,0, 0,2,2,3,0}));
        assert(semantic_tokens_document(overlapping,"abcdef",overlapping.facts["documents"][uri]["semantic"]) ==
            semantic_tokens_range(overlapping, whole));
        auto& rows=overlapping.facts["documents"][uri]["semantic"];
        rows.push_back(make_token(1,4,2));
        auto other_modifier=make_token(1,4,2);
        other_modifier["modifiers"]=1;
        rows.push_back(other_modifier);
        const auto with_dupes=semantic_tokens_range(overlapping, whole);
        assert(with_dupes == Json::array({0,0,3,1,0, 0,1,3,2,0, 0,0,3,2,1, 0,2,2,3,0}));
        assert(semantic_tokens_document(overlapping,"abcdef",rows) == with_dupes);
        // Clipped distinct source intervals can also produce identical segments.
        rows=Json::array({make_token(0,4,2), make_token(1,5,2)});
        auto clipped=whole;
        clipped["range"]["start"]["character"]=2;
        clipped["range"]["end"]["character"]=3;
        assert(semantic_tokens_range(overlapping, clipped)==Json::array({0,2,1,2,0}));
        rows=Json::array({make_token(1,4,2),make_token(0,3,1),make_token(3,5,3),make_token(1,4,2)});
        overlapping.client_capabilities["textDocument"]["semanticTokens"]["overlappingTokenSupport"] = "true";
        assert(semantic_tokens_range(overlapping, whole) == standard);
    }

    bool rejected = false;
    try {
        (void)semantic_tokens_range(session, {
            {"textDocument", {{"uri", uri}}},
            {"range", {{"start", {{"line", 2}, {"character", 1}}}, {"end", {{"line", 1}, {"character", 0}}}}}
        });
    } catch (const RpcFault& fault) { rejected = fault.code == -32602; }
    assert(rejected);
    return 0;
}
