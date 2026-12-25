// SPDX-License-Identifier: Apache-2.0
#include "editor_semantic_range_tokens.hpp"
#include <cassert>
int main() {
    using namespace cx;
    using namespace cx::editor;
    const string text = "// emoji \xf0\x9f\x98\x80\rint first = 1;\r\nint second = 2;\n";
    const string uri = "file:///semantic.cpp";
    const Json doc{{"text", text}, {"version", 1}, {"languageId", "cpp"}};
    Session session;
    session.documents[uri] = doc;
    session.local_provider = true;
    session.local_documents[uri] = local_document_facts(uri, doc);
    const auto& facts = session.local_documents.at(uri).at("semantic");
    bool first = false, second = false;
    for (const auto& row : facts) {
        const auto& pos = row.at("range").at("start");
        first |= pos.at("line") == 1 && pos.at("character") == 0;
        second |= pos.at("line") == 2 && pos.at("character") == 0;
    }
    assert(first && second);
    const auto all = semantic_tokens_document(session,text,facts);
    const auto ranged = semantic_tokens_range(session,{{"textDocument",{{"uri",uri}}},
        {"range",{{"start",{{"line",0},{"character",0}}},{"end",offset_position(text,text.size())}}}});
    assert(!all.empty() && all == ranged);
}
