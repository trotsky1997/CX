// SPDX-License-Identifier: Apache-2.0
// Source-only unit test for semantic_tokens_range; link with the editor sources.
#include "../src/editor_semantic_range_tokens.hpp"
#include <cassert>

int main() {
    using namespace cx::editor;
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
