// SPDX-License-Identifier: Apache-2.0
#include "context.hpp"
#include "detail.hpp"
namespace cx::analyzer {
void Context::lowir(const Json& report, const Material& material) {
    if (!report.contains("functions") || !report.at("functions").is_array() || report.at("functions").size() > limits_.records)
        throw Error("invalid_lowir_report", "LowIR facts require bounded functions");
    if (report.contains("interproceduralEffects")) {
        const auto& effects=report.at("interproceduralEffects");
        if (effects.is_object() && detail::text(effects,"scope")=="program-local-direct-definitions" &&
            detail::text(effects,"identity")=="lowir-symbol-id" &&
            effects.contains("functions") && effects.at("functions").is_array() &&
            effects.contains("calls") && effects.at("calls").is_array()) {
            if (effects.at("functions").size()>limits_.records || effects.at("calls").size()>limits_.records)
                throw Error("record_limit","Interprocedural effect summary exceeds the analyzer budget");
            Json names=Json::object();
            for (const auto& function:report.at("functions")) {
                if (!function.is_object() || !function.contains("symbol") || !detail::natural(function.at("symbol"))) continue;
                names[function.at("symbol").dump()]={{"name",function.value("name",Json{})},{"objectName",function.value("objectName",Json{})}};
            }
            effect_materials_.push_back({{"materialId",material.id},{"provenance",provenance(material,report.value("input",Json{}))},
                {"functionNames",std::move(names)},{"summary",effects}});
            Json coverage{{"kind","program-local-call-effects"},{"provenance",provenance(material)},{"scope",effects.at("scope")}};
            for (const char* field:{"bodyCoverageComplete","allNonlocalCallsHaveBoundary","unavailableDefinitions","executionDevice"})
                if(effects.contains(field)) coverage[field]=effects.at(field);
            reason(std::move(coverage));
        } else limitation("unsupported_effect_report","Interprocedural effects require report-local LowIR symbol identities and explicit coverage",material);
    }
    if (report.contains("complete") && report.at("complete") != true) limitation("partial_lowir", "CXC reports incomplete LowIR fact stages", material);
    for (const auto& function : report.at("functions")) {
        if (!function.is_object()) continue;
        if (functions_.size() >= limits_.records) { limitation("record_limit", "LowIR function material was bounded", material); return; }
        functions_.push_back({{"materialId", material.id}, {"function", function}, {"provenance", provenance(material, report.value("input", Json{}))}});
        const auto rows = [&](const char* stage, const char* field) -> const Json* {
            if (!function.contains(stage) || !function.at(stage).is_object()) return nullptr;
            const auto& value = function.at(stage);
            if (detail::text(value, "status") != "computed" || (value.contains("completed") && value.at("completed") != true)) {
                limitation("unavailable_stage", std::string(stage) + " is not a completed computed stage", material); return nullptr;
            }
            if (!value.contains(field) || !value.at(field).is_array()) return nullptr;
            if (value.at(field).size() > limits_.records) throw Error("record_limit", "LowIR stage records exceed the analyzer budget");
            return &value.at(field);
        };
        const auto basis = [&](const char* stage, const Json& row) { return Json{{"function", function.value("name", Json{})},
            {"symbol", function.value("symbol", Json{})}, {"stage", stage}, {"record", row}, {"compilerSchema", "cxc.lowir-facts.v1"}}; };
        if (const auto* records = rows("localInitialization", "diagnostics")) for (const auto& row : *records) {
            const auto location = point(row, material.directory);
            if (!location) { limitation("unbound_initialization", "An initialization observation has no exact current owned source point", material); continue; }
            diagnostic(*location, material, "CxAanalyzer.uninitialized-local", "warning", "CXC LowIR reports a possible uninitialized local read", basis("localInitialization", row), true);
        }
        if (const auto* records = rows("pointerOrigins", "dereferences")) for (const auto& row : *records) {
            const auto kind = detail::text(row, "kind"); if (kind != "explicit-null" && kind != "nullable") continue;
            const auto location = point(row, material.directory);
            if (!location) { limitation("unbound_pointer", "A pointer observation has no exact current owned source point", material); continue; }
            diagnostic(*location, material, "CxAanalyzer.null-dereference", "warning",
                kind == "explicit-null" ? "CXC LowIR reports an explicit-null dereference" : "CXC LowIR reports a nullable dereference", basis("pointerOrigins", row), true);
        }
        if (const auto* records = rows("integerFaults","records")) for(const auto& row:*records) {
            const auto kind=detail::text(row,"kind");
            std::string rule,message;
            if(kind=="divide-by-zero") {
                rule="CxAanalyzer.integer-divide-by-zero";
                message="CXC LowIR reports a zero integer divisor";
            } else if(kind=="signed-divide-overflow") {
                rule="CxAanalyzer.signed-divide-overflow";
                message="CXC LowIR reports signed minimum divided by minus one";
            } else if(kind=="shift-count-outside-width") {
                rule="CxAanalyzer.shift-count-range";
                message="CXC LowIR reports an integer shift count outside the operation width";
            } else continue;
            auto evidence=basis("integerFaults",row);
            evidence["scope"]="active-LowIR-instruction-reachability-unknown";
            const auto location=point(row,material.directory);
            if(location) diagnostic(*location,material,rule,"warning",message,std::move(evidence),true);
            else {
                reason({{"kind",rule},{"basis",std::move(evidence)},{"provenance",provenance(material)}});
                limitation("unbound_integer_fault","An integer fault observation has no exact owned source point",material);
            }
        }
        if (function.contains("signedRangeBatch") && function.at("signedRangeBatch").is_object() && function.at("signedRangeBatch").value("converged", false) &&
            function.contains("signedRanges") && function.at("signedRanges").is_array()) {
            if (function.at("signedRanges").size() > limits_.records) throw Error("record_limit", "Signed range observations exceed the analyzer budget");
            for (const auto& row : function.at("signedRanges")) reason({{"kind", "signed-range"}, {"basis", basis("signedRanges", row)}, {"provenance", provenance(material)}, {"scope", "LowIR-temporary-not-inferred-Cpp-source-type"}});
        }
        if (function.contains("indexRangeBatch") && detail::text(function.at("indexRangeBatch"), "status") == "computed" && function.contains("indexRanges") && function.at("indexRanges").is_array()) {
            if (function.at("indexRanges").size() > limits_.records) throw Error("record_limit", "Index range observations exceed the analyzer budget");
            for (const auto& row : function.at("indexRanges")) {
                if (!row.is_object() || !row.contains("status") || !detail::natural(row.at("status"))) continue;
                const auto status = row.at("status").get<std::uint64_t>();
                const char* classification = status == 0 ? "unknown" : status == 1 ? "within-or-one-past" : status == 2 ? "may-outside" : status == 3 ? "outside" : "unsupported-status";
                auto evidence = basis("indexRanges", row); evidence["classification"] = classification;
                evidence["permitsDereference"] = false;
                if (status == 2 || status == 3) {
                    const auto location = point(row, material.directory);
                    if (location) diagnostic(*location, material, "CxAanalyzer.index-range", "warning", status == 3 ? "CXC LowIR index offset is outside the reported local slot" : "CXC LowIR index offset may leave the reported local slot", evidence, true);
                    else { reason({{"kind", "index-range"}, {"basis", evidence}, {"provenance", provenance(material)}}); limitation("unbound_index", "Index classification has no exact owned source point", material); }
                } else reason({{"kind", "index-range"}, {"basis", evidence}, {"provenance", provenance(material)}});
            }
        }
        if (function.contains("feasibleCfg")) reason({{"kind", "reported-feasible-cfg"}, {"function", function.value("name", Json{})},
            {"basis", function.at("feasibleCfg")}, {"provenance", provenance(material)}, {"concreteExecutionPath", false}, {"scope", "only-explicitly-disproven-edges-removed"}});
        if (function.contains("nativeStrictLifetime") && function.at("nativeStrictLifetime").is_object()) {
            const auto& lifetime = function.at("nativeStrictLifetime");
            Json coverage{{"kind", "native-lifetime-coverage"}, {"function", function.value("name", Json{})}, {"provenance", provenance(material)}};
            for (const char* field : {"scope", "status", "provenViolationCount", "advisoryCount", "unsupportedCount"}) if (lifetime.contains(field)) coverage[field] = lifetime.at(field);
            reason(std::move(coverage));
            if (lifetime.contains("findings") && lifetime.at("findings").is_array()) {
                if (lifetime.at("findings").size() > limits_.records) throw Error("record_limit", "Lifetime observations exceed analyzer budget");
                for (const auto& finding : lifetime.at("findings")) {
                    const auto kind = detail::text(finding, "kind");
                    const auto evidence = basis("nativeStrictLifetime", finding);
                    if (kind == "proven-violation") {
                        const auto location = point(finding, material.directory);
                        if (location) diagnostic(*location, material, "CxAanalyzer.native-strict-lifetime", "error",
                            detail::text(finding, "detail").empty() ? "CXC reports a proven local stack epoch violation" : detail::text(finding, "detail"), evidence);
                        else limitation("unbound_lifetime_violation", "A proven lifetime observation has no exact owned source point", material);
                    } else reason({{"kind", "native-lifetime-coverage"}, {"status", kind}, {"basis", evidence}, {"provenance", provenance(material)}});
                }
            }
        }
        if (function.contains("nativeExceptionFlow")) reason({{"kind", "native-exception-source-facts"},
            {"function", function.value("name", Json{})}, {"basis", function.at("nativeExceptionFlow")}, {"provenance", provenance(material)}, {"provesConcreteDestructionPath", false}});
    }
}
}
