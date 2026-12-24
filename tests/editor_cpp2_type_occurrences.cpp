// SPDX-License-Identifier: Apache-2.0
#include "editor_cpp2_type_occurrences.hpp"
#include "editor_protocol.hpp"
#include <cassert>

namespace cx::editor::tests {
namespace {

Json range(int begin, int end) {
    return {{"start", {{"line", 0}, {"character", begin}}},
            {"end", {{"line", 0}, {"character", end}}}};
}

Json identity(const char* unit, int id) {
    return {{"kind", "cx.native-type/1"}, {"provider", "cxc"}, {"origin", "cxc.editor-facts.v1"},
            {"reportUnit", unit}, {"reportTypeId", id}, {"spelling", "Thing"}};
}

Session fixture() {
    Session s;
    s.snapshot = 7;
    const string original = "file:///source.cpp2";
    const string generated = "file:///generated.cpp";
    const string text = "Thing Thing";
    for (const auto& uri : {original, generated}) {
        s.documents[uri] = {{"version", 3}, {"text", text}};
        s.provider_facts["documents"][uri] = {{"version", 3}, {"sourceText", text}, {"types", Json::array()}};
    }
    s.provider_facts["snapshot"] = 7;
    s.provider_facts["documents"][generated]["types"] = Json::array({
        {{"range", range(0, 5)}, {"declared", identity("unit-a", 42)}},
        {{"range", range(6, 11)}, {"expected", identity("unit-b", 42)}}
    });
    s.provider_facts["sourceMaps"] = Json::array({
        {{"originalUri", original}, {"originalRange", range(0, 5)},
         {"generatedUri", generated}, {"generatedRange", range(0, 5)}}
    });
    return s;
}

Json query() {
    return {{"snapshot", 7}, {"reportUnit", "unit-a"}, {"reportTypeId", 42}};
}

void report_identity_and_provenance() {
    auto s = fixture();
    const auto result = cpp2_type_occurrences(s, query());
    assert(result.at("total") == 1);
    const auto& occurrence = result.at("occurrences").at(0);
    assert(occurrence.at("generated").at("uri") == document_uri_key("file:///generated.cpp"));
    assert(occurrence.at("originals").size() == 1);
    assert(occurrence.at("originals").at(0).at("uri") == document_uri_key("file:///source.cpp2"));
    auto q = query();
    q["reportUnit"] = "unit-b";
    assert(cpp2_type_occurrences(s, q).at("total") == 1);
    q["role"] = "declared";
    assert(cpp2_type_occurrences(s, q).at("total") == 0);
}

void stale_and_missing_identity() {
    auto s = fixture();
    s.documents["file:///generated.cpp"]["version"] = 4;
    auto result = cpp2_type_occurrences(s, query());
    assert(result.at("total") == 0);
    assert(result.at("limitations").at(0).at("status") == "stale");
    s = fixture();
    s.provider_facts["documents"]["file:///generated.cpp"]["types"][0]["declared"].erase("reportTypeId");
    assert(cpp2_type_occurrences(s, query()).at("total") == 0);
    auto q = query();
    q["snapshot"] = 6;
    bool stale = false;
    try { (void)cpp2_type_occurrences(s, q); }
    catch (const RpcFault& e) { stale = e.code == -32802; }
    assert(stale);
}

void exact_ranges_and_limit() {
    auto s = fixture();
    auto& types = s.provider_facts["documents"]["file:///generated.cpp"]["types"];
    types.push_back({{"range", range(6, 11)}, {"computed", identity("unit-a", 42)}});
    types.push_back({{"range", range(20, 25)}, {"declared", identity("unit-a", 42)}});
    auto q = query();
    q["limit"] = 1;
    const auto result = cpp2_type_occurrences(s, q);
    assert(result.at("total") == 2);
    assert(result.at("returned") == 1);
    assert(result.at("truncated") == true);
    assert(result.at("inferredBetweenEndpoints") == false);
    assert(result.at("limitations").at(0).at("status") == "unsupported");
}

void original_to_generated() {
    auto s = fixture();
    s.provider_facts["documents"]["file:///generated.cpp"]["types"] = Json::array();
    s.provider_facts["documents"]["file:///source.cpp2"]["types"] = Json::array({
        {{"range", range(0, 5)}, {"computed", identity("unit-a", 42)}}
    });
    auto result = cpp2_type_occurrences(s, query());
    assert(result.at("total") == 1);
    assert(result.at("occurrences").at(0).at("generated").at("uri") == document_uri_key("file:///generated.cpp"));
    s.provider_facts["sourceMaps"] = Json::array();
    assert(cpp2_type_occurrences(s, query()).at("total") == 0);
}
} // namespace

// Called by the project's test entry point.
void editor_cpp2_type_occurrences_tests() {
    report_identity_and_provenance();
    stale_and_missing_identity();
    exact_ranges_and_limit();
    original_to_generated();
}

} // namespace cx::editor::tests

int main() { cx::editor::tests::editor_cpp2_type_occurrences_tests(); }
