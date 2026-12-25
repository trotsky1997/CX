// SPDX-License-Identifier: Apache-2.0
#include "editor_document_highlights.hpp"
#include <cassert>

using namespace cx;
using namespace cx::editor;

int main() {
    Session s;
    const string uri = "file:///highlights.cpp", text = "int x; x = x;";
    s.snapshot = 5;
    s.documents[uri] = {{"uri", uri}, {"version", 1}, {"text", text}};
    auto range = [&](std::size_t a, std::size_t b) {
        return Json{{"start", offset_position(text, a)}, {"end", offset_position(text, b)}};
    };
    const Json id{{"provider", "cxc"}, {"id", "x"}};
    s.provider_facts["snapshot"] = s.snapshot;
    s.provider_facts["documents"][uri] = {{"version", 1}, {"sourceText", text},
        {"symbols", Json::array({
            Json{{"identity", {{"provider", 7}, {"id", "bad"}}}, {"range", range(0, 3)}},
            Json{{"identity", {{"provider", "cxc"}, {"id", Json::array()}}}, {"range", range(0, 3)}},
            Json{{"identity", id}, {"range", range(4, 5)}, {"access", 7},
                 {"references", Json::array({{{"uri", uri}, {"range", range(7, 8)}, {"access", "write"}}})}},
            Json{{"identity", id}, {"range", range(11, 12)}, {"access", "read"}}
        })}};
    const auto occurrences = current_symbol_occurrences(s);
    assert(occurrences.size() == 2);
    const auto highlights = document_highlights(uri, text, 1, offset_position(text, 7), occurrences);
    assert(highlights.size() == 2);
    assert(highlights[0]["range"] == range(7,8) && highlights[0]["kind"] == 3);
    assert(highlights[1]["range"] == range(11,12) && highlights[1]["kind"] == 2);
    assert(document_highlights(uri, text, 1, offset_position(text,4), occurrences).empty());
}
