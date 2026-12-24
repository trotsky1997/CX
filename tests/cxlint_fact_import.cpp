#include "cxlint_fact_import.hpp"

#include <cassert>
#include <filesystem>
#include <string>
#include <vector>

// Source-only fixture: the importer consumes an already normalized document.
int main() {
    using cx::Json;
    using namespace cx::lint;
    const std::string source = "int f();\nvoid g() { f(); }\n";
    Json document = {
        {"format", "cx-lint-typed-facts/1"},
        {"facts", Json::array({
            {{"path", "src/../sample.cpp"}, {"kind", "ignored-result"},
             {"expression", {{"offset", 19}, {"length", 3}}},
             {"statement", {{"offset", 19}, {"length", 5}}},
             {"nonvoid", true}, {"nodiscard", true},
             {"standaloneExpressionStatement", true}},
            {{"path", "../outside.cpp"}, {"kind", "ignored-result"},
             {"expression", {{"offset", 0}, {"length", 1}}},
             {"statement", {{"offset", 0}, {"length", 1}}},
             {"nonvoid", true}, {"nodiscard", true},
             {"standaloneExpressionStatement", true}}
        })}
    };
    std::vector<std::string> diagnostics;
    const auto findings = import_typed_facts(source, "sample.cpp", document, diagnostics);
    assert(diagnostics.empty());
    assert(!findings.empty());
    Json contracts = {{"format", "cx-lint-typed-facts/1"}, {"facts", Json::array()}};
    const Json call_range{{"offset", std::size_t{19}}, {"length", std::size_t{3}}};
    Json required{{"path", "sample.cpp"}, {"kind", "nodiscard-contract"},
        {"expression", call_range}, {"statement", call_range}, {"contract", "nodiscard"},
        {"use", "discarded"}, {"declaredByProvider", true}, {"nonvoid", true},
        {"standaloneExpressionStatement", true}};
    contracts["facts"].push_back(required);
    required["use"] = "explicitly-discarded";
    contracts["facts"].push_back(required);
    contracts["facts"].push_back({{"path", "sample.cpp"}, {"kind", "local-reference-origin"},
        {"ownerDeclaration", {{"offset", std::size_t{4}}, {"length", std::size_t{1}}}},
        {"escapeExpression", call_range}, {"ownerIdentity", std::uint64_t{7}},
        {"escapeIdentity", std::uint64_t{7}}, {"ownerName", "local"},
        {"returnsReferenceOrView", true}, {"ownerIsLocal", true}, {"ownerScopeEndsAtEscape", true}});
    auto explicit_facts = import_typed_facts(source, "sample.cpp", contracts, diagnostics);
    assert(diagnostics.empty() && explicit_facts.size() == 2);
    assert(explicit_facts[0].rule == "CXLINT_NODISCARD_CONTRACT" && !explicit_facts[0].edit);
    assert(explicit_facts[1].rule == "cx.local-reference-origin" && !explicit_facts[1].edit);
    const auto source_path=std::filesystem::absolute("sample.cpp").generic_string();
    Json report={{"format","cxc.editor-facts.v1"},{"columnUnit","byte"},
        {"types",Json::array({Json{{"id",std::uint64_t{1}},{"spelling","int"}}})},
        {"observations",Json::array({Json{{"file",source_path},{"line",std::uint64_t{1}},{"column",std::uint64_t{1}},
            {"computed",std::uint64_t{1}},{"ignoredResult",{{"nonvoid",true},{"nodiscard",false},{"standaloneExpressionStatement",true}}}}})}};
    diagnostics.clear();
    auto imported=import_cxc_typed_facts(source,source_path,report,diagnostics);
    assert(diagnostics.empty() && imported.size()==1 && imported.front().rule=="cx.ignored-result" && !imported.front().edit);
    report["observations"][0]["ignoredResult"]["nodiscard"] = true;
    auto native_contract = import_cxc_typed_facts(source,source_path,report,diagnostics);
    assert(native_contract.size() == 1 && native_contract[0].rule == "CXLINT_NODISCARD_CONTRACT" && !native_contract[0].edit);
    report["observations"][0]["ignoredResult"]["reason"] = "Keep the result";
    auto explained_contract = import_cxc_typed_facts(source, source_path, report, diagnostics);
    assert(diagnostics.empty() && explained_contract.size() == 1);
    assert(explained_contract[0].message == "Discarded result marked nodiscard. Keep the result");
    report["observations"][0]["ignoredResult"]["reason"] = 7;
    auto malformed_reason = import_cxc_typed_facts(source, source_path, report, diagnostics);
    assert(!diagnostics.empty() && malformed_reason.size() == 1);
    assert(malformed_reason[0].message == "Discarded result marked nodiscard.");
    diagnostics.clear();
    report["observations"][0]["ignoredResult"].erase("reason");
    report["observations"][0]["ignoredResult"]["nodiscard"] = false;
    report["observations"].push_back({{"file",source_path},{"line",std::uint64_t{1}},{"column",std::uint64_t{1}},
        {"declared",std::uint64_t{1}},{"localShadow",{{"name","local"},{"hiddenDeclaration","local"},{"sameScope",false},{"nestedScope",true},{"distinctSemanticIdentity",true}}}});
    auto lexical=import_cxc_typed_facts(source,source_path,report,diagnostics);
    assert(lexical.size()==2 && lexical[1].rule=="cx.local-shadow");
    report["observations"].push_back({{"file",source_path},{"line",std::uint64_t{2}},{"column",std::uint64_t{1}},
        {"danglingReferenceReturn",{{"returnsReference",true},{"refersToLocalStorage",true},
        {"storageDiesAtReturn",true},{"objectName","local"}}}});
    auto lifetime=import_cxc_typed_facts(source,source_path,report,diagnostics);
    assert(lifetime.size()==3 && lifetime.back().rule=="cx.dangling-reference-return");
    Json point={{"source",source_path},{"columnUnit","byte"},{"line",std::uint64_t{1}},{"column",std::uint64_t{1}}};
    Json slot=point; slot["slotName"]="local";
    Json initialization={{"status","computed"},{"advisory",true},{"diagnostics",Json::array({slot})}};
    Json function={{"localInitialization",initialization}};
    Json lowir={{"schema","cxc.gpu-stage.v1"},{"factsSchema","cxc.lowir-facts.v1"},{"functions",Json::array({function})}};
    auto uninitialized=import_cxc_lowir_facts(source,source_path,lowir,diagnostics);
    assert(diagnostics.empty() && uninitialized.size()==1 && uninitialized.front().rule=="cx.uninitialized-local" && !uninitialized.front().edit);
    Json access=point; access["kind"]="explicit-null";
    Json skipped=point; skipped["kind"]="unknown";
    lowir["functions"][0]["pointerOrigins"]={{"status","computed"},{"advisory",true},{"dereferences",Json::array({access,skipped})}};
    auto combined=import_cxc_lowir_facts(source,source_path,lowir,diagnostics);
    assert(combined.size()==2 && combined[1].rule=="cx.nullable-dereference" && !combined[1].edit);

    const std::string optional_source = "void g() { opt.value(); }\n";
    Json optional_fact{{"path", "sample.cpp"}, {"kind", "optional-value-access"},
        {"access", {{"offset", 11}, {"length", 11}}},
        {"receiverIsOptional", true}, {"directValueCall", true}, {"engagedOnAllPaths", false}};
    Json optional_document{{"format", "cx-lint-typed-facts/1"}, {"facts", Json::array({optional_fact})}};
    auto unchecked = import_typed_facts(optional_source, "sample.cpp", optional_document, diagnostics);
    assert(diagnostics.empty() && unchecked.size() == 1);
    assert(unchecked[0].rule == "cx.optional.unchecked-value" && !unchecked[0].edit);
    assert(unchecked[0].offset == 11 && unchecked[0].length == 11);

    auto check_optional = [&](const Json& fact, bool invalid) {
        optional_document["facts"][0] = fact;
        diagnostics.clear();
        auto result = import_typed_facts(optional_source, "sample.cpp", optional_document, diagnostics);
        assert(result.empty());
        assert(diagnostics.empty() == !invalid);
        if (invalid) assert(diagnostics.size() == 1 && diagnostics[0].size() < 128);
    };
    Json changed = optional_fact;
    changed["receiverIsOptional"] = false;
    check_optional(changed, false);
    changed = optional_fact;
    changed["directValueCall"] = false;
    check_optional(changed, false);
    changed = optional_fact;
    changed["engagedOnAllPaths"] = true;
    check_optional(changed, false);
    changed = optional_fact;
    changed["path"] = "other.cpp";
    check_optional(changed, false);
    changed = optional_fact;
    changed["receiverIsOptional"] = "true";
    check_optional(changed, true);
    changed = optional_fact;
    changed.erase("directValueCall");
    check_optional(changed, true);
    changed = optional_fact;
    changed["engagedOnAllPaths"] = 0;
    check_optional(changed, true);
    changed = optional_fact;
    changed["access"]["length"] = optional_source.size();
    check_optional(changed, true);
    changed = optional_fact;
    changed["access"]["offset"] = -1;
    check_optional(changed, true);
    changed = optional_fact;
    changed.erase("access");
    check_optional(changed, true);
}
