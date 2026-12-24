// SPDX-License-Identifier: Apache-2.0
#include "editor_native_overload_set.hpp"
#include <cassert>

namespace cx::editor {
namespace {
Session overload_session() {
    Session session;
    session.snapshot = 17;
    const string uri = "file:///native-overloads.cpp";
    const string source = "int f(int);\nlong f(long);\nint x = f(1);\n";
    session.documents[uri] = {{"version", 3}, {"text", source}};
    const Json range = {{"start", {{"line", 2}, {"character", 8}}},
                        {"end", {{"line", 2}, {"character", 9}}}};
    const Json int_type = {{"provider", "cxc"}, {"reportUnit", "unit-1"},
        {"reportTypeId", 11}, {"typeKindName", "function"},
        {"elementSpelling", "int"}, {"parameterSpellings", Json::array({"int"})}};
    const Json long_type = {{"provider", "cxc"}, {"reportUnit", "unit-1"},
        {"reportTypeId", 12}, {"typeKindName", "function"},
        {"elementSpelling", "long"}, {"parameterSpellings", Json::array({"long"})}};
    const Json overloads = Json::array({
        Json{{"range", range}, {"name", "f"}, {"overloadGroupId", 4},
             {"type", int_type}, {"selected", true}},
        Json{{"range", range}, {"name", "f"}, {"overloadGroupId", 4},
             {"type", long_type}}
    });
    session.provider_facts = {{"format", "cx-editor-facts/1"}, {"provider", "cxc"},
        {"snapshot", session.snapshot}, {"documents", {{uri,
            {{"version", 3}, {"sourceText", source}, {"overloads", overloads}}}}}};
    return session;
}

Json query_params() {
    return Json{{"textDocument", {{"uri", "file:///native-overloads.cpp"}}},
                {"position", {{"line", 2}, {"character", 8}}}};
}
} // namespace

void test_native_overload_set() {
    auto session = overload_session();
    auto params = query_params();
    auto result = native_overload_set(session, params);
    assert(result.at("status") == "ok");
    assert(result.at("snapshot") == 17);
    assert(result.at("reportUnit") == "unit-1");
    assert(result.at("candidates").size() == 2);
    assert(result.at("candidates")[0].at("type").at("reportTypeId") == 11);
    assert(result.at("candidates")[1].at("type").at("parameterSpellings")[0] == "long");
    assert(result.at("selectedCandidate") == result.at("candidates")[0]);

    const string uri = "file:///native-overloads.cpp";
    session.provider_facts["documents"][uri]["overloads"][0].erase("selected");
    result = native_overload_set(session, params);
    assert(result.at("status") == "ok");
    assert(result.at("selectedCandidate").is_null());

    session.documents[uri]["text"] = "int f(int);\nlong f(long);\nint y = f(1);\n";
    result = native_overload_set(session, params);
    assert(result.at("status") == "unavailable");
    assert(result.at("reason").at("code") == "exactBufferFacts");
    assert(result.at("candidates").empty());
    assert(result.at("selectedCandidate").is_null());

    session = overload_session();
    params["snapshot"] = 16;
    result = native_overload_set(session, params);
    assert(result.at("status") == "stale");
    assert(result.at("reason").at("code") == "snapshot");

    params = query_params();
    params["position"]["character"] = 9;
    result = native_overload_set(session, params);
    assert(result.at("status") == "unavailable");
    assert(result.at("reason").at("code") == "noMatchingOverload");
}
} // namespace cx::editor

int main() { cx::editor::test_native_overload_set(); }
