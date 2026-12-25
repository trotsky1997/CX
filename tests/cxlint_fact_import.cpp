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
    assert(native_contract[0].offset == 0 && native_contract[0].length == 0);
    report["observations"][0]["ignoredResult"]["reason"] = "Keep the result";
    auto explained_contract = import_cxc_typed_facts(source, source_path, report, diagnostics);
    assert(diagnostics.empty() && explained_contract.size() == 1);
    assert(explained_contract[0].message == "Discarded result marked nodiscard. Keep the result");
    report["observations"][0]["ignoredResult"]["reason"] = 7;
    auto malformed_reason = import_cxc_typed_facts(source, source_path, report, diagnostics);
    assert(!diagnostics.empty() && malformed_reason.size() == 1);
    assert(malformed_reason[0].message == "Discarded result marked nodiscard.");
    diagnostics.clear();
    {
        auto mixed = report;
        const auto valid_row = report.at("observations").at(0);
        mixed["observations"] = Json::array();
        for (const char* key : {"nonvoid", "standaloneExpressionStatement", "nodiscard"}) {
            auto malformed = valid_row;
            malformed["ignoredResult"][key] = "true";
            mixed["observations"].push_back(std::move(malformed));
        }
        auto nonobject = valid_row;
        nonobject["ignoredResult"] = true;
        mixed["observations"].push_back(std::move(nonobject));
        auto ordinary = valid_row;
        ordinary["ignoredResult"]["nodiscard"] = false;
        ordinary["ignoredResult"].erase("reason");
        mixed["observations"].push_back(std::move(ordinary));
        auto good = valid_row;
        good["ignoredResult"]["reason"] = "valid sibling";
        mixed["observations"].push_back(std::move(good));
        diagnostics.clear();
        const auto partial = import_cxc_typed_facts(source, source_path, mixed, diagnostics);
        assert(diagnostics.size() == 4 && partial.size() == 2);
        assert(partial[0].rule == "cx.ignored-result");
        assert(partial[1].rule == "CXLINT_NODISCARD_CONTRACT");
        assert(partial[1].message.find("valid sibling") != std::string::npos);
        diagnostics.clear();
    }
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
    assert(lifetime.back().offset == source.find("void g") && lifetime.back().length == 0 && !lifetime.back().edit);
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

    {
        // Normalized report coordinates are bytes, but neither endpoint
        // may split a UTF-8 scalar. These are consumer fixtures, not emitted CXC facts.
        const std::string unicode_source = "// \xc3\xa9\nopt.value();\n";
        auto unicode_fact = optional_fact;
        unicode_fact["access"] = {{"offset", 6}, {"length", 11}};
        Json unicode_document{{"format", "cx-lint-typed-facts/1"}, {"facts", Json::array({unicode_fact})}};
        diagnostics.clear();
        auto valid = import_typed_facts(unicode_source, "sample.cpp", unicode_document, diagnostics);
        assert(diagnostics.empty() && valid.size() == 1 && valid[0].offset == 6);
        for (const Json invalid_range : {
                 Json{{"offset", 4}, {"length", 1}},
                 Json{{"offset", 3}, {"length", 1}},
                 Json{{"offset", 4}, {"length", 0}}}) {
            unicode_document["facts"][0]["access"] = invalid_range;
            diagnostics.clear();
            assert(import_typed_facts(unicode_source, "sample.cpp", unicode_document, diagnostics).empty());
            assert(!diagnostics.empty());
        }
        diagnostics.clear();
    }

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

    // Explicit native producer fact: the observation is at the call, the
    // member has its own validated physical range. Repeated rows coalesce.
    const auto value_offset = optional_source.find("value");
    Json member{{"file", source_path}, {"line", 1}, {"column", value_offset + 1},
        {"extent", "byte-range"}, {"range", {{"file", source_path},
        {"beginByte", value_offset}, {"endByte", value_offset + 5}}}};
    Json observation{{"file", source_path}, {"line", 1}, {"column", 12},
        {"optionalValueAccess", {{"state", "disengaged-temporary"},
         {"receiverTypeId", 2}, {"member", member}}}};
    Json optional_native{{"format", "cxc.editor-facts.v1"}, {"columnUnit", "byte"},
        {"types", Json::array({Json{{"id", 2}, {"spelling", "optional<int>"},
        {"typeKindName", "class"}}})}, {"observations", Json::array({observation, observation})}};
    diagnostics.clear();
    auto native_optional = import_cxc_typed_facts(optional_source, source_path, optional_native, diagnostics);
    assert(diagnostics.empty() && native_optional.size() == 1);
    assert(native_optional[0].rule == "cx.optional.unchecked-value" &&
        native_optional[0].offset == value_offset && native_optional[0].length == 5 && !native_optional[0].edit);
    auto reject_native = [&](Json edited) {
        diagnostics.clear();
        assert(import_cxc_typed_facts(optional_source, source_path, edited, diagnostics).empty());
    };
    optional_native["observations"].erase(1);
    auto edited = optional_native;
    edited["observations"][0]["optionalValueAccess"]["state"] = "unknown";
    reject_native(edited);
    edited = optional_native;
    edited["observations"][0]["optionalValueAccess"]["receiverTypeId"] = 999;
    reject_native(edited);
    edited = optional_native;
    edited["types"][0]["typeKindName"] = "fundamental";
    reject_native(edited);
    edited = optional_native;
    edited["types"].push_back(edited["types"][0]);
    reject_native(edited);
    edited = optional_native;
    edited["observations"][0]["optionalValueAccess"]["member"]["range"]["file"] = "different.cpp";
    reject_native(edited);
    edited = optional_native;
    edited["observations"][0]["optionalValueAccess"]["member"]["extent"] = "point";
    reject_native(edited);
    edited = optional_native;
    edited["observations"][0]["optionalValueAccess"]["member"]["range"]["endByte"] = optional_source.size()+1;
    reject_native(edited);
    edited = optional_native;
    edited["observations"][0]["optionalValueAccess"]["member"]["column"] = value_offset;
    reject_native(edited);
}
