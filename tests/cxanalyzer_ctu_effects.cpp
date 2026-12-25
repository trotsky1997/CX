// SPDX-License-Identifier: Apache-2.0
#include <cx/analyzer/context.hpp>
#include <cx/analyzer/ctu_effects.hpp>

#include <cassert>
#include <filesystem>
#include <string>

using namespace cx::analyzer;

namespace {

Json make_program(
    const std::string& material_id,
    Json functions,
    Json calls,
    bool body_complete = true,
    bool all_nonlocal_boundary = true,
    Json extra = Json::object()) {
    Json program = Json::object();
    program["materialId"] = material_id;
    program["scope"] = "program-local-direct-definitions";
    program["identity"] = "lowir-symbol-id";
    program["bodyCoverageComplete"] = body_complete;
    program["allNonlocalCallsHaveBoundary"] = all_nonlocal_boundary;
    program["functions"] = std::move(functions);
    program["calls"] = std::move(calls);
    for (const auto& [k, v] : extra.items()) {
        program[k] = v;
    }
    return program;
}

Json make_link_edge(
    const std::string& from_material,
    std::uint64_t from_symbol,
    const std::string& to_material,
    std::uint64_t to_symbol,
    Json extra = Json::object()) {
    Json edge = Json::object();
    edge["from"] = Json{{"materialId", from_material}, {"symbol", from_symbol}};
    edge["to"] = Json{{"materialId", to_material}, {"symbol", to_symbol}};
    for (const auto& [k, v] : extra.items()) {
        edge[k] = v;
    }
    return edge;
}

void test_empty_input() {
    const auto result = compose_ctu_effects(Json::array(), Json::array());
    assert(result.at("format") == "cx-analyzer-ctu-effects/1");
    assert(result.at("status") == "unknown");
    assert(result.at("programs").empty());
    assert(result.at("functions").empty());
}

void test_no_merging_by_name_or_symbol_id() {
    // Both tu-a and tu-b define symbol 5 with identical name "helper", plus tu-d
    // calls unlinked external symbol 5. None of these may merge without an
    // explicit linker edge.
    const Json tu_a = make_program(
        "tu-a",
        Json::array({
            {{"symbol", 5}, {"name", "helper"}, {"recursive", false}, {"effects", {{"mayReadNonlocalMemory", true}}}}
        }),
        Json::array());
    const Json tu_b = make_program(
        "tu-b",
        Json::array({
            {{"symbol", 5}, {"name", "helper"}, {"recursive", false}, {"effects", {{"mayUnwind", true}}}}
        }),
        Json::array());
    const Json tu_c = make_program(
        "tu-c",
        Json::array({
            {{"symbol", 1}, {"name", "entry"}, {"recursive", false}, {"effects", Json::object()}}
        }),
        Json::array({
            {{"caller", 1}, {"callee", 99}, {"instruction", 12}, {"targetKind", "external"}, {"boundaryPresent", false}}
        }));
    const Json tu_d = make_program(
        "tu-d",
        Json::array({
            {{"symbol", 2}, {"name", "unlinked_caller"}, {"recursive", false}, {"effects", Json::object()}}
        }),
        Json::array({
            {{"caller", 2}, {"callee", 5}, {"instruction", 4}, {"targetKind", "external"}, {"boundaryPresent", false}}
        }));

    const Json links = Json::array({
        make_link_edge("tu-c", 99, "tu-b", 5)
    });

    const auto composed = compose_ctu_effects(Json::array({tu_a, tu_b, tu_c, tu_d}), links);
    assert(composed.at("functions").size() == 4);

    assert(!find_ctu_function(Json::object(), "tu-a", 5));
    assert(!find_ctu_function(composed, "unknown", 5));
    assert(!find_ctu_function(composed, "tu-a", 99));
    auto fn_a = find_ctu_function(composed, "tu-a", 5);
    const auto fn_b = find_ctu_function(composed, "tu-b", 5);
    const auto fn_c = find_ctu_function(composed, "tu-c", 1);
    const auto fn_d = find_ctu_function(composed, "tu-d", 2);
    assert(fn_a.has_value() && fn_b.has_value() && fn_c.has_value() && fn_d.has_value());

    (*fn_a)["copyMarker"] = true;
    assert(!find_ctu_function(composed, "tu-a", 5)->contains("copyMarker"));
    assert(fn_a->at("effects").at("mayReadNonlocalMemory") == true);
    assert(!fn_a->at("effects").contains("mayUnwind"));

    assert(fn_b->at("effects").at("mayUnwind") == true);
    assert(!fn_b->at("effects").contains("mayReadNonlocalMemory"));

    assert(fn_c->at("effects").at("mayUnwind") == true);
    assert(!fn_c->at("effects").contains("mayReadNonlocalMemory"));
    assert(fn_c->at("resolvedCalls").size() == 1);
    assert(fn_c->at("resolvedCalls")[0].at("targetMaterialId") == "tu-b");
    assert(fn_c->at("resolvedCalls")[0].at("targetSymbol") == 5);
    assert(fn_c->at("coverageComplete") == true);

    assert(!fn_d->at("effects").contains("mayReadNonlocalMemory"));
    assert(!fn_d->at("effects").contains("mayUnwind"));
    assert(fn_d->at("unresolvedCalls").size() == 1);
    assert(fn_d->at("unresolvedCalls")[0].at("reason") == "unresolved-external-symbol");
    assert(fn_d->at("coverageComplete") == false);
    assert(composed.at("status") == "partial-with-boundaries");
}

void test_multihop_finite_closure_and_complete_status() {
    const Json tu_1 = make_program(
        "tu-1",
        Json::array({
            {{"symbol", 10}, {"recursive", false}, {"effects", {{"mayReadNonlocalMemory", false}, {"mayWriteNonlocalMemory", false}}}}
        }),
        Json::array({
            {{"caller", 10}, {"callee", 100}, {"instruction", 3}, {"targetKind", "external"}, {"boundaryPresent", true}}
        }));
    const Json tu_2 = make_program(
        "tu-2",
        Json::array({
            {{"symbol", 20}, {"recursive", false}, {"effects", Json::object()}}
        }),
        Json::array({
            {{"caller", 20}, {"callee", 200}, {"instruction", 7}, {"targetKind", "external"}, {"boundaryPresent", true}}
        }));
    const Json tu_3 = make_program(
        "tu-3",
        Json::array({
            {{"symbol", 30}, {"recursive", false}, {"effects", Json::object()}},
            {{"symbol", 31}, {"recursive", false}, {"effects", {{"mayWriteNonlocalMemory", true}, {"mayAllocate", true}}}}
        }),
        Json::array({
            {{"caller", 30}, {"callee", 31}, {"instruction", 1}, {"targetKind", "direct"}}
        }));

    const Json links = Json::array({
        make_link_edge("tu-1", 100, "tu-2", 20),
        make_link_edge("tu-2", 200, "tu-3", 30)
    });

    const auto composed = compose_ctu_effects(Json::array({tu_1, tu_2, tu_3}), links);
    assert(composed.at("status") == "complete");
    assert(composed.at("coverage").at("resolvedCrossTuCallCount") == 2);
    assert(composed.at("coverage").at("allProgramsBodyCoverageComplete") == true);

    const auto fn_10 = find_ctu_function(composed, "tu-1", 10);
    assert(fn_10.has_value());
    assert(fn_10->at("effects").at("mayWriteNonlocalMemory") == true);
    assert(fn_10->at("effects").at("mayAllocate") == true);
    assert(fn_10->at("effects").at("mayReadNonlocalMemory") == false);
    assert(fn_10->at("coverageComplete") == true);
}

void test_cross_tu_recursion_cycle() {
    const Json tu_x = make_program(
        "tu-x",
        Json::array({
            {{"symbol", 1}, {"recursive", false}, {"effects", {{"mayReadNonlocalMemory", true}}}}
        }),
        Json::array({
            {{"caller", 1}, {"callee", 2}, {"instruction", 5}, {"targetKind", "external"}, {"boundaryPresent", false}}
        }));
    const Json tu_y = make_program(
        "tu-y",
        Json::array({
            {{"symbol", 7}, {"recursive", false}, {"effects", {{"mayUnwind", true}}}}
        }),
        Json::array({
            {{"caller", 7}, {"callee", 3}, {"instruction", 8}, {"targetKind", "external"}, {"boundaryPresent", false}}
        }));
    const Json tu_z = make_program(
        "tu-z",
        Json::array({
            {{"symbol", 9}, {"recursive", false}, {"effects", {{"mayWriteNonlocalMemory", true}}}}
        }),
        Json::array({
            {{"caller", 9}, {"callee", 4}, {"instruction", 2}, {"targetKind", "external"}, {"boundaryPresent", false}}
        }));

    const Json links = Json::array({
        make_link_edge("tu-x", 2, "tu-y", 7),
        make_link_edge("tu-y", 3, "tu-x", 1),
        make_link_edge("tu-z", 4, "tu-x", 1)
    });

    const auto composed = compose_ctu_effects(Json::array({tu_x, tu_y, tu_z}), links);
    const auto fn_x = find_ctu_function(composed, "tu-x", 1);
    const auto fn_y = find_ctu_function(composed, "tu-y", 7);
    const auto fn_z = find_ctu_function(composed, "tu-z", 9);
    assert(fn_x.has_value() && fn_y.has_value() && fn_z.has_value());

    assert(fn_x->at("recursive") == true);
    assert(fn_x->at("crossTuRecursive") == true);
    assert(fn_x->at("reachesRecursion") == true);
    assert(fn_x->at("effects").at("mayReadNonlocalMemory") == true);
    assert(fn_x->at("effects").at("mayUnwind") == true);
    assert(!fn_x->at("effects").contains("mayWriteNonlocalMemory"));

    assert(fn_y->at("recursive") == true);
    assert(fn_y->at("crossTuRecursive") == true);
    assert(fn_y->at("reachesRecursion") == true);
    assert(fn_y->at("effects").at("mayReadNonlocalMemory") == true);
    assert(fn_y->at("effects").at("mayUnwind") == true);

    assert(fn_z->at("recursive") == false);
    assert(fn_z->at("crossTuRecursive") == false);
    assert(fn_z->at("reachesRecursion") == true);
    assert(fn_z->at("effects").at("mayWriteNonlocalMemory") == true);
    assert(fn_z->at("effects").at("mayReadNonlocalMemory") == true);
    assert(fn_z->at("effects").at("mayUnwind") == true);
}

void test_retained_boundaries_abi_and_unavailable_targets() {
    const Json tu_leaf = make_program(
        "tu-leaf",
        Json::array({
            {{"symbol", 11}, {"recursive", true}, {"effects", {{"mayUnwind", true}}}, {"uncoveredCalls", Json::array({0})}}
        }),
        Json::array({
            {{"caller", 11}, {"callee", nullptr}, {"instruction", 17}, {"targetKind", "indirect"}, {"boundaryPresent", false}}
        }),
        false,
        false,
        {{"executionDevice", "gpu"}, {"unavailableDefinitions", Json::array({99})}});

    const Json tu_caller = make_program(
        "tu-caller",
        Json::array({
            {{"symbol", 4}, {"recursive", false}, {"effects", Json::object()}}
        }),
        Json::array({
            {{"caller", 4}, {"callee", 50}, {"instruction", 6}, {"targetKind", "abi"}, {"boundaryPresent", true}, {"abiBoundary", {{"abi", "device-call"}}}},
            {{"caller", 4}, {"callee", 51}, {"instruction", 9}, {"targetKind", "external"}, {"boundaryPresent", true}, {"abiBoundary", {{"abi", "c-runtime"}}}}
        }),
        true,
        true,
        {{"executionDevice", "host"}});

    const Json links = Json::array({
        make_link_edge("tu-caller", 50, "tu-leaf", 11),
        make_link_edge("tu-caller", 51, "external-runtime", 42)
    });

    const auto composed = compose_ctu_effects(Json::array({tu_leaf, tu_caller}), links);
    assert(composed.at("status") == "partial-with-boundaries");
    assert(composed.at("coverage").at("hasUnresolvedCalls") == true);
    assert(composed.at("coverage").at("hasUncoveredCalls") == true);
    assert(composed.at("coverage").at("hasAbiBoundaries") == true);
    assert(composed.at("coverage").at("hasRecursion") == true);
    assert(composed.at("coverage").at("allProgramsBodyCoverageComplete") == false);
    assert(composed.at("coverage").at("allRemainingUnresolvedHaveBoundary") == false);

    const auto fn_caller = find_ctu_function(composed, "tu-caller", 4);
    assert(fn_caller.has_value());
    assert(fn_caller->at("effects").at("mayUnwind") == true);
    assert(fn_caller->at("recursive") == false);
    assert(fn_caller->at("reachesRecursion") == true);
    assert(fn_caller->at("hasReachableUncoveredCalls") == true);
    assert(fn_caller->at("hasReachableUnresolvedCalls") == true);
    assert(fn_caller->at("hasReachableAbiBoundaries") == true);
    assert(fn_caller->at("coverageComplete") == false);
    assert(fn_caller->at("abiBoundaries").size() == 2);
    assert(fn_caller->at("unresolvedCalls").size() == 1);
    assert(fn_caller->at("unresolvedCalls")[0].at("reason") == "resolved-target-definition-unavailable");
    assert(fn_caller->at("unresolvedCalls")[0].at("resolvedTarget") == Json({{"materialId", "external-runtime"}, {"symbol", 42}}));

    bool saw_leaf_source = false;
    for (const auto& src : fn_caller->at("reachableBoundarySources")) {
        if (src.at("materialId") == "tu-leaf" && src.at("symbol") == 11) saw_leaf_source = true;
    }
    assert(saw_leaf_source);
}

void test_context_effects_query_integration() {
    const auto directory = std::filesystem::absolute("analyzer-ctu-effects-fixture");
    const std::string text_a = "extern void beta_impl();\nvoid alpha_entry() { beta_impl(); }\n";
    const std::string text_b = "void beta_impl() { throw 1; }\n";
    Context context({12, directory, {{"a.cpp", text_a, 1, "cpp"}, {"b.cpp", text_b, 1, "cpp"}}});

    const Json report_a{
        {"schema", "cxc.gpu-stage.v1"},
        {"factsSchema", "cxc.lowir-facts.v1"},
        {"functions", Json::array({{{"name", "alpha_entry"}, {"symbol", 1}}})},
        {"interproceduralEffects", {
            {"scope", "program-local-direct-definitions"},
            {"identity", "lowir-symbol-id"},
            {"bodyCoverageComplete", true},
            {"allNonlocalCallsHaveBoundary", true},
            {"functions", Json::array({{{"symbol", 1}, {"recursive", false}, {"effects", {{"mayReadNonlocalMemory", false}}}}})},
            {"calls", Json::array({{{"caller", 1}, {"callee", 8}, {"instruction", 3}, {"targetKind", "external"}, {"boundaryPresent", false}}})}
        }}
    };
    const Json report_b{
        {"schema", "cxc.gpu-stage.v1"},
        {"factsSchema", "cxc.lowir-facts.v1"},
        {"functions", Json::array({{{"name", "beta_impl"}, {"symbol", 1}}})},
        {"interproceduralEffects", {
            {"scope", "program-local-direct-definitions"},
            {"identity", "lowir-symbol-id"},
            {"bodyCoverageComplete", true},
            {"allNonlocalCallsHaveBoundary", true},
            {"functions", Json::array({{{"symbol", 1}, {"recursive", false}, {"effects", {{"mayUnwind", true}}}}})},
            {"calls", Json::array()}
        }}
    };

    context.import_report(report_a, "unit-alpha");
    context.import_report(report_b, "unit-beta");

    const Json queried = context.query({{"kind", "effects"}, {"snapshot", 12}});
    assert(queried.at("status") == "reported-subset");
    assert(queried.at("programs").size() == 2);
    const auto alpha_id=queried.at("programs").at(0).at("materialId").get<std::string>();
    const auto beta_id=queried.at("programs").at(1).at("materialId").get<std::string>();

    const Json composed = compose_ctu_effects({
        {"programs", queried},
        {"linkEdges", Json::array({make_link_edge(alpha_id, 8, beta_id, 1)})},
        {"snapshot", 12},
        {"materialId", alpha_id},
        {"symbol", 1}
    });

    assert(composed.at("snapshot") == 12);
    assert(composed.at("status") == "complete");
    assert(composed.at("functions").size() == 1);
    const auto& fn = composed.at("functions")[0];
    assert(fn.at("materialId") == alpha_id);
    assert(fn.at("symbol") == 1);
    assert(fn.at("nativeFunction").at("name") == "alpha_entry");
    assert(fn.at("effects").at("mayUnwind") == true);
    assert(fn.at("effects").at("mayReadNonlocalMemory") == false);

    const auto native = context.query({{"kind","ctuEffects"},{"snapshot",12},
        {"materialId",alpha_id},{"symbol",1},
        {"coffLinks",{{"linkReport",{{"schema","cxc.gpu-stage.v1"},{"stage","coff-link-symbols"},
             {"ok",true},{"device","cpu"},{"objects",Json::array({"alpha.obj","beta.obj"})},
             {"candidates",Json::array({
                {{"name","beta_impl"},{"object",0},{"symbol",7},{"section",0},{"binding","undefined"},{"weakReference",false}},
                {{"name","beta_impl"},{"object",1},{"symbol",5},{"section",1},{"binding","strong"},{"weakReference",false}}})},
             {"resolutions",Json::array({{{"name","beta_impl"},{"state","strong"},
                 {"selected",{{"object",1},{"symbol",5},{"section",1}}},{"conflicting",nullptr}}})}}},
             {"mappings",Json::array({{{"materialId",alpha_id},{"symbol",8},{"object",0},{"nativeSymbol",7}},
                 {{"materialId",beta_id},{"symbol",1},{"object",1},{"nativeSymbol",5}}})}}}});
    assert(native.at("snapshot")==12 && native.at("functions").size()==1);
    assert(native.at("functions")[0].at("effects").at("mayUnwind")==true);
    assert(native.at("nativeLinkCoverage").at("linkEdges").size()==1);
}

void test_validation_errors() {
    const Json valid_prog = make_program(
        "unit-1",
        Json::array({{{"symbol", 1}, {"effects", Json::object()}}}),
        Json::array());

    bool caught_duplicate = false;
    try {
        (void)compose_ctu_effects(Json::array({valid_prog, valid_prog}), Json::array());
    } catch (const Error&) {
        caught_duplicate = true;
    }
    assert(caught_duplicate);

    bool caught_missing_material = false;
    try {
        Json no_material = valid_prog;
        no_material.erase("materialId");
        (void)compose_ctu_effects(Json::array({no_material}), Json::array());
    } catch (const Error&) {
        caught_missing_material = true;
    }
    assert(caught_missing_material);

    bool caught_ambiguous_link = false;
    try {
        (void)compose_ctu_effects(
            Json::array({valid_prog}),
            Json::array({
                make_link_edge("unit-1", 5, "unit-2", 1),
                make_link_edge("unit-1", 5, "unit-3", 1)
            }));
    } catch (const Error&) {
        caught_ambiguous_link = true;
    }
    assert(caught_ambiguous_link);

    bool caught_bad_scope = false;
    try {
        Json bad_scope = valid_prog;
        bad_scope["scope"] = "name-based-guess";
        (void)compose_ctu_effects(Json::array({bad_scope}), Json::array());
    } catch (const Error&) {
        caught_bad_scope = true;
    }
    assert(caught_bad_scope);

    bool caught_non_bool_effect = false;
    try {
        const Json bad_effects = make_program(
            "unit-bad-effect",
            Json::array({{{"symbol", 1}, {"effects", {{"mayUnwind", "yes"}}}}}),
            Json::array());
        (void)compose_ctu_effects(Json::array({bad_effects}), Json::array());
    } catch (const Error&) {
        caught_non_bool_effect = true;
    }
    assert(caught_non_bool_effect);
}

} // namespace

int main() {
    test_empty_input();
    test_no_merging_by_name_or_symbol_id();
    test_multihop_finite_closure_and_complete_status();
    test_cross_tu_recursion_cycle();
    test_retained_boundaries_abi_and_unavailable_targets();
    test_context_effects_query_integration();
    test_validation_errors();
    return 0;
}
