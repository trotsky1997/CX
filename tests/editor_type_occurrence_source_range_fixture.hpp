// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "editor_type_occurrences.hpp"

namespace cx::editor::test {
struct TypeOccurrenceSourceRangeFixture {
    Session session;
    const string uri = "file:///source-range.cpp";
    const string text = "int a; int b; int c;";
    static Json range(int begin, int end) {
        return {{"start", {{"line", 0}, {"character", begin}}},
                {"end", {{"line", 0}, {"character", end}}}};
    }
    TypeOccurrenceSourceRangeFixture() {
        session.snapshot = 7;
        session.documents[uri] = {{"text", text}, {"version", 3}};
        const Json type{{"kind", "cx.native-type/1"}, {"provider", "cxc"}, {"origin", "cxc.editor-facts.v1"},
                        {"reportUnit", "unit"}, {"reportTypeId", 1}, {"spelling", "int"}};
        Json rows = Json::array();
        for (const auto bounds : {range(0,3), range(7,10), range(14,14)})
            rows.push_back({{"range", bounds}, {"computed", type}});
        const Json raw{{"format", "cx-editor-facts/1"}, {"provider", "cxc"}, {"snapshot", 7},
            {"documents", {{uri, {{"sourceText", text}, {"version", 3}, {"types", rows}}}}}};
        session.facts = normalize_facts(raw);
    }
    Json query() const {
        return {{"snapshot", 7}, {"reportUnit", "unit"}, {"reportTypeId", 1}, {"role", "computed"},
                {"uri", "file://localhost/source-range.cpp"}};
    }
};
}
