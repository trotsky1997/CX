// SPDX-License-Identifier: Apache-2.0
#include <cx/analyzer/context.hpp>
#include <cx/analyzer/diagnostic_policy.hpp>
#include <cassert>
using namespace cx::analyzer;
int main() {
    const auto directory=std::filesystem::absolute("integer-fault-fixture");
    Context context({21,directory,{{"fault.cpp","int f(int x) { return x / 0; }\n",1,"cpp"}}});
    const auto row=[](const char* kind,const char* source) {
        return Json{{"kind",kind},{"source",source},{"line",1},{"column",24},{"columnUnit","byte"},
            {"instruction",1},{"width",32},{"rhs",{{"kind","literal"},{"bits",0}}}};
    };
    Json material={{"factsSchema","cxc.lowir-facts.v1"},{"functions",Json::array()}};
    material["functions"].push_back({{"name","f"},{"symbol",1},{"integerFaults",
        {{"status","computed"},{"advisory",true},{"records",Json::array({
            row("divide-by-zero","fault.cpp"),row("signed-divide-overflow","fault.cpp"),
            row("shift-count-outside-width","fault.cpp"),row("future-kind","fault.cpp"),
            row("divide-by-zero","unbound.cpp")})}}}});
    context.import_report(material,"arithmetic");
    const auto report=context.analyze();
    const auto& findings=report.at("diagnostics");
    assert(findings.size()==3);
    assert(findings[0].at("code")=="CxAanalyzer.integer-divide-by-zero" && findings[0].at("advisory")==true);
    assert(findings[1].at("code")=="CxAanalyzer.signed-divide-overflow");
    assert(findings[2].at("code")=="CxAanalyzer.shift-count-range");
    assert(!report.at("limitations").empty());
    auto policy=policy_from_json({{"enabledGroups",Json::array({"arithmetic"})},
        {"severityOverrides",{{"CxAanalyzer.integer-divide-by-zero","error"}}}});
    const auto filtered=apply_diagnostic_policy(report,policy);
    assert(filtered.at("diagnostics").size()==3);
    assert(filtered.at("diagnostics")[0].at("severity")=="error");
}
