// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "editor_native_constraint_query.hpp"
#include <cassert>

namespace cx::editor::test {
struct NativeContextRoleFixture {
    Session session;
    const string uri = "file:///native-role.cpp";
    const string text = "int value;";
    const Json range{{"start", {{"line", 0}, {"character", 4}}},
                     {"end", {{"line", 0}, {"character", 9}}}};
    static Json type(int id) {
        return {{"kind", "cx.native-type/1"}, {"provider", "cxc"}, {"origin", "cxc.editor-facts.v1"},
                {"reportUnit", "unit"}, {"reportTypeId", id}, {"spelling", "int"}};
    }
    NativeContextRoleFixture() {
        session.snapshot = 7;
        session.documents[uri] = {{"text", text}, {"version", 3}};
        const Json row{{"range", range}, {"uri", uri}, {"version", 3}, {"computed", type(1)}, {"declared", type(2)},
                       {"expected", type(3)}, {"cx", {
                           {"rangeMeaning", "compiler-identifier-byte-range"},
                           {"callContext", {{"reportUnit", "unit"}, {"arityKnown", true},
                                            {"parameters", Json::array()}}}}}};
        auto stale = row;
        stale["version"] = 2;
        stale["declared"] = type(9);
        const Json metadata_only{{"range", range}, {"reportUnit", "unit"},
            {"constraintContext", {{"reportUnit", "unit"}}}};
        const Json raw{{"format", "cx-editor-facts/1"}, {"provider", "cxc"}, {"snapshot", 7},
            {"documents", {{uri, {{"sourceText", text}, {"version", 3},
                {"types", Json::array({row, stale})}, {"nativeContexts", Json::array({metadata_only})}}}}}};
        session.provider_facts = normalize_facts(raw);
    }
    Json params(const string& role = {}) const {
        Json out{{"textDocument", {{"uri", uri}}}, {"position", range["start"]}, {"snapshot", 7}};
        if (!role.empty()) out["typeRole"] = role;
        return out;
    }
};
}
