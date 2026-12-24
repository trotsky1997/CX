// SPDX-License-Identifier: Apache-2.0
#include <cx/analyzer/context.hpp>
#include <cassert>
using namespace cx::analyzer;
int main() {
    const auto directory = std::filesystem::absolute("analyzer-lowir-fixture");
    const std::string text = "int f() {\n int value;\n int* p = 0;\n return value + *p;\n}\n";
    Context context({8, directory, {{"main.cpp", text, 4, "cpp"}}});
    const Json point{{"source", "main.cpp"}, {"line", 4}, {"column", 9}, {"columnUnit", "byte"}};
    Json init = point; init.update({{"slot", 0}, {"slotName", "value"}, {"instruction", 7}});
    Json pointer = point; pointer.update({{"instruction", 9}, {"addressTemp", 3}, {"kind", "explicit-null"}, {"access", "load"}});
    Json index = point; index.update({{"instruction", 10}, {"slot", 0}, {"status", 3}, {"minimumOffset", 20}, {"maximumOffset", 24}, {"slotBytes", 4}});
    Json violation = point; violation.update({{"kind", "proven-violation"}, {"code", "stack-epoch"}, {"detail", "read after an explicit stack restore"}, {"instruction", 11}, {"allocation", 1}, {"restore", 6}});
    Json function{{"name", "f"}, {"symbol", 5}, {"cfg", {{"entry", 0}, {"blockIds", Json::array({10, 20, 30, 40})}}},
        {"localInitialization", {{"status", "computed"}, {"completed", true}, {"advisory", true}, {"diagnostics", Json::array({init})}}},
        {"pointerOrigins", {{"status", "computed"}, {"completed", true}, {"advisory", true}, {"dereferences", Json::array({pointer})}}},
        {"signedRangeBatch", {{"converged", true}}}, {"signedRanges", Json::array({{{"temporary", 2}, {"width", 32}, {"minimum", -2}, {"maximum", 8}}})},
        {"indexRangeBatch", {{"status", "computed"}, {"advisory", true}}}, {"indexRanges", Json::array({index})},
        {"feasibleCfg", {{"status", "computed"}, {"completed", true}, {"blockIds", Json::array({10, 20, 30, 40})}, {"reachable", Json::array({1, 1, 0, 1})},
            {"edges", Json::array({{{"from", 10}, {"to", 20}, {"instruction", 1}, {"eliminated", false}},
                {{"from", 10}, {"to", 30}, {"instruction", 1}, {"eliminated", true}}, {{"from", 20}, {"to", 40}, {"instruction", 4}, {"eliminated", false}}})}}},
        {"nativeStrictLifetime", {{"scope", "local-stack-epoch"}, {"status", "proven-violation"}, {"provenViolationCount", 1}, {"advisoryCount", 1}, {"unsupportedCount", 1},
            {"findings", Json::array({violation, {{"kind", "advisory"}}, {{"kind", "unsupported"}}})}}},
        {"nativeExceptionFlow", {{"kind", "declared-handler-may-reach"}, {"paths", Json::array({{{"from", 10}, {"to", 40}}})}}}};
    Json report{{"schema", "cxc.gpu-stage.v1"}, {"factsSchema", "cxc.lowir-facts.v1"}, {"complete", false}, {"functions", Json::array({function})}};
    context.import_report({{"format", "cx-compile-facts/1"}, {"units", Json::array({{{"status", "collected"}, {"source", "main.cpp"}, {"sourceText", text}, {"report", report}}})}}, "normal-build-facts");
    const auto analysis = context.analyze();
    assert(analysis.at("diagnostics").size() == 4 && analysis.at("status") == "reported-errors");
    assert(analysis.at("diagnostics")[0]["advisory"] == true && analysis.at("diagnostics")[3]["advisory"] == false);
    bool exception = false, lifetime_coverage = false;
    for (const auto& reason : analysis.at("pathReasons")) {
        if (reason.at("kind") == "native-exception-source-facts") { exception = true; assert(reason.at("provesConcreteDestructionPath") == false); }
        if (reason.at("kind") == "native-lifetime-coverage" && reason.contains("unsupportedCount")) { lifetime_coverage = true; assert(reason.at("unsupportedCount") == 1); }
    }
    assert(exception && lifetime_coverage);
    const auto retained = context.query({{"kind", "path"}, {"function", "f"}, {"toBlock", 40}, {"snapshot", 8}});
    assert(retained.at("paths")[0]["blocks"] == Json::array({10, 20, 40}));
    assert(retained.at("paths")[0]["concreteExecutionPath"] == false && retained.at("paths")[0]["eliminatedEdges"].size() == 1);
    const auto eliminated = context.query({{"kind", "path"}, {"function", "f"}, {"toBlock", 30}});
    assert(eliminated.at("paths")[0]["status"] == "no-retained-path-in-reported-cfg" && eliminated.at("paths")[0]["reportedReachable"] == 0);
    assert(context.query({{"kind", "path"}, {"function", "unknown"}, {"toBlock", 40}}).at("status") == "unknown");
    function["localInitialization"]["status"] = "unsupported";
    function["localInitialization"]["completed"] = false;
    function.erase("nativeStrictLifetime"); function.erase("pointerOrigins"); function.erase("indexRanges");
    Context effects_context({8, directory, {{"main.cpp", text, 4, "cpp"}}});
    auto effect_report=report;
    effect_report["functions"]=Json::array({function});
    effect_report["interproceduralEffects"]={{"scope","program-local-direct-definitions"},{"identity","lowir-symbol-id"},
        {"bodyCoverageComplete",false},{"allNonlocalCallsHaveBoundary",false},{"functions",Json::array({{{"symbol",5},
            {"recursive",true},{"effects",{{"mayReadNonlocalMemory",true},{"mayUnwind",true}}},{"uncoveredCalls",Json::array({0})}}})},
        {"calls",Json::array({{{"caller",5},{"callee",nullptr},{"instruction",17},{"targetKind","indirect"},{"boundaryPresent",false}}})}};
    effects_context.import_report(effect_report,"direct-effects");
    const auto selected=effects_context.query({{"kind","effects"},{"function","f"},{"symbol",5},{"snapshot",8}});
    assert(selected.at("status")=="reported-subset" && selected.at("programs").size()==1);
    assert(selected.at("programs")[0]["functions"][0]["effects"]["mayUnwind"]==true);
    assert(selected.at("programs")[0]["calls"][0]["targetKind"]=="indirect");
    assert(effects_context.query({{"kind","effects"},{"symbol",99}}).at("status")=="unknown");
    assert(effects_context.analyze().at("interproceduralEffects").size()==1);
    Context unsupported({8, directory, {{"main.cpp", text, 4, "cpp"}}});
    report["functions"] = Json::array({function}); unsupported.import_report(report, "partial");
    assert(unsupported.analyze().at("diagnostics").empty() && !unsupported.analyze().at("limitations").empty());
}
