// SPDX-License-Identifier: Apache-2.0
#include <cx/analyzer/coff_ctu_links.hpp>
#include <cx/analyzer/ctu_effects.hpp>

#include <cassert>
#include <string>

using namespace cx::analyzer;

namespace {

Json candidate(const char* name, unsigned object, unsigned symbol, int section,
               const char* binding = "strong", bool weak = false) {
    return Json{{"name", name}, {"object", object}, {"symbol", symbol},
                {"section", section}, {"binding", binding}, {"weakReference", weak}};
}

Json identity(unsigned object, unsigned symbol, int section) {
    return Json{{"object", object}, {"symbol", symbol}, {"section", section}};
}

Json resolution(const char* name, const char* state, Json selected = nullptr,
                Json conflicting = nullptr) {
    return Json{{"name", name}, {"state", state}, {"selected", selected},
                {"conflicting", conflicting}};
}

Json mapping(const char* material, std::uint64_t symbol, unsigned object, unsigned native) {
    return Json{{"materialId", material}, {"symbol", symbol},
                {"object", object}, {"nativeSymbol", native}};
}

Json report(Json candidates, Json resolutions) {
    return Json{{"schema", "cxc.gpu-stage.v1"}, {"stage", "coff-link-symbols"},
                {"ok", true}, {"device", "cpu"},
                {"objects", Json::array({"a.obj", "b.obj", "c.obj"})},
                {"candidates", std::move(candidates)}, {"resolutions", std::move(resolutions)}};
}

Json program(const char* material, unsigned function, Json effects, Json calls) {
    return Json{{"materialId", material}, {"scope", "program-local-direct-definitions"},
                {"identity", "lowir-symbol-id"}, {"bodyCoverageComplete", true},
                {"allNonlocalCallsHaveBoundary", true},
                {"functions", Json::array({{{"symbol", function}, {"recursive", false},
                                            {"effects", std::move(effects)}}})},
                {"calls", std::move(calls)}};
}

void test_selected_identity_and_effects() {
    const auto link_report = report(Json::array({
        candidate("helper", 0, 7, 0, "undefined"),
        candidate("helper", 1, 19, 3),
        candidate("other", 2, 19, 1)}),
        Json::array({resolution("helper", "strong", identity(1, 19, 3))}));
    Context context({42, std::filesystem::current_path(), {}});
    const auto result = context.query(Json{{"kind","coffCtuLinks"},{"snapshot",42},{"linkReport", link_report},
        {"mappings", Json::array({mapping("a", 99, 0, 7), mapping("b", 5, 1, 19),
                                  mapping("c", 5, 2, 19)})}});
    assert(result.at("format") == "cx-analyzer-coff-ctu-links/1");
    assert(result.at("snapshot") == 42);
    assert(result.at("status") == "complete");
    assert(result.at("unresolved").empty());
    const auto& edges = result.at("linkEdges");
    assert(edges.size() == 1);
    assert(edges[0].at("from").at("materialId") == "a");
    assert(edges[0].at("to").at("materialId") == "b");
    assert(edges[0].at("nativeTo") == identity(1, 19, 3));

    const auto a = program("a", 1, Json::object(), Json::array({
        {{"caller", 1}, {"callee", 99}, {"instruction", 2}, {"targetKind", "external"},
         {"boundaryPresent", false}}}));
    const auto b = program("b", 5, Json{{"mayWriteNonlocalMemory", true}}, Json::array());
    const auto c = program("c", 5, Json{{"mayUnwind", true}}, Json::array());
    const auto effects = compose_ctu_effects(Json::array({a, b, c}), edges);
    const auto fn = find_ctu_function(effects, "a", 1);
    assert(fn.has_value());
    assert(fn->at("effects").at("mayWriteNonlocalMemory") == true);
    assert(!fn->at("effects").contains("mayUnwind"));
    assert(fn->at("resolvedCalls")[0].at("targetMaterialId") == "b");
}

void test_unresolved_and_conflicts() {
    const auto r = report(Json::array({candidate("conflict", 0, 1, 0, "undefined"),
        candidate("missing", 0, 2, 0, "undefined"), candidate("unresolved", 0, 3, 0, "undefined"),
        candidate("conflict", 1, 10, 1), candidate("conflict", 2, 10, 1),
        candidate("missing", 1, 11, 2)}), Json::array({
        resolution("conflict", "conflict", identity(1, 10, 1), identity(2, 10, 1)),
        resolution("missing", "strong", identity(1, 11, 2)),
        resolution("unresolved", "unresolved-strong")}));
    const auto result = compose_coff_ctu_links(Json{{"linkReport", r},
        {"mappings", Json::array({mapping("a", 1, 0, 1), mapping("a", 2, 0, 2),
                                  mapping("a", 3, 0, 3)})}});
    assert(result.at("status") == "partial");
    assert(result.at("linkEdges").empty());
    const auto& unresolved = result.at("unresolved");
    assert(unresolved.size() == 3);
    assert(unresolved[0].at("reason") == "conflict");
    assert(unresolved[1].at("reason") == "missing-target-mapping");
    assert(unresolved[2].at("reason") == "missing-selected");
}

void test_ambiguous_and_mismatched_selection() {
    auto r = report(Json::array({candidate("f", 0, 1, 0, "undefined"),
        candidate("f", 1, 2, 1), candidate("f", 2, 3, 2)}),
        Json::array({resolution("f", "strong", identity(1, 2, 1))}));
    Json request{{"linkReport", r}, {"mappings", Json::array({mapping("a", 9, 0, 1),
        mapping("b", 5, 1, 2), mapping("c", 5, 2, 3)})}};
    auto result = compose_coff_ctu_links(request);
    assert(result.at("unresolved")[0].at("reason") == "ambiguous-strong-definition");
    request["linkReport"]["resolutions"][0]["selected"] = identity(1, 2, 99);
    result = compose_coff_ctu_links(request);
    assert(result.at("unresolved")[0].at("reason") == "selected-identity-mismatch");
}

void test_invalid_mapping_and_limit() {
    Json request{{"linkReport", report(Json::array(), Json::array())},
                 {"mappings", Json::array({mapping("a", 1, 0, 7), mapping("a", 2, 0, 7)})}};
    bool rejected = false;
    try { (void)compose_coff_ctu_links(request); }
    catch (const Error&) { rejected = true; }
    assert(rejected);
    request["mappings"] = Json::array();
    request["maxRecords"] = 2;
    rejected = false;
    try { (void)compose_coff_ctu_links(request); }
    catch (const Error& e) { rejected = e.code == "coff-ctu-record-limit"; }
    assert(rejected);
}

} // namespace

int main() {
    test_selected_identity_and_effects();
    test_unresolved_and_conflicts();
    test_ambiguous_and_mismatched_selection();
    test_invalid_mapping_and_limit();
}
