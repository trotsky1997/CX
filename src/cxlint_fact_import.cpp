#include "cxlint_fact_import.hpp"
#include "cxlint_lowir_region_rules.hpp"
#include "cxlint_return_pointer_origin.hpp"
#include "cxlint_noexcept_facts.hpp"
#include "cxlint_nodiscard_contract.hpp"
#include "cxlint_local_reference_origin.hpp"
#include "cxlint_resource_escape_facts.hpp"
#include "cxlint_lifetime_rules.hpp"
#include "cxlint_typed_rules.hpp"

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <iterator>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <utility>

namespace cx::lint {
namespace {
constexpr std::size_t max_records = 4096;
constexpr std::size_t max_text = 4096;

bool natural(const Json& value) {
    return value.is_number_unsigned() || (value.is_number_integer() && value.get<std::int64_t>() >= 0);
}

std::string identity(std::string_view value) {
    if (value.empty() || value.find('\0') != std::string_view::npos) return {};
    std::string text(value);
    for (auto& c : text) if (c == '\\') c = '/';
    return std::filesystem::path(text).lexically_normal().generic_string();
}

bool text_field(const Json& row, const char* key, std::string& out) {
    if (!row.contains(key) || !row[key].is_string()) return false;
    out = row[key].get<std::string>();
    return out.size() <= max_text && out.find('\0') == std::string::npos;
}

bool range_field(const Json& row, const char* key, SourceRange& out, std::string_view source) {
    if (!row.contains(key) || !row[key].is_object()) return false;
    const auto& r = row[key];
    if (!r.contains("offset") || !r.contains("length") ||
        !natural(r["offset"]) || !natural(r["length"])) return false;
    const auto offset = r["offset"].get<std::uint64_t>();
    const auto length = r["length"].get<std::uint64_t>();
    const auto size = source.size();
    if (offset > size || length > size - offset) return false;
    const auto boundary = [&](std::size_t point) {
        return point == size || (static_cast<unsigned char>(source[point]) & 0xc0) != 0x80;
    };
    if (!boundary(static_cast<std::size_t>(offset)) ||
        !boundary(static_cast<std::size_t>(offset + length))) return false;
    out = {static_cast<std::size_t>(offset), static_cast<std::size_t>(length)};
    return true;
}

std::optional<std::size_t> source_point(std::string_view source,
                                        const std::vector<std::size_t>& lines,
                                        const Json& row) {
    if (!row.contains("line") || !natural(row["line"]) ||
        !row.contains("column") || !natural(row["column"])) return std::nullopt;
    const auto line = row["line"].get<std::uint64_t>();
    const auto column = row["column"].get<std::uint64_t>();
    if (!line || line > lines.size() || !column) return std::nullopt;
    const auto begin = lines[static_cast<std::size_t>(line - 1)];
    auto end = line < lines.size() ? lines[static_cast<std::size_t>(line)] - 1 : source.size();
    if (end > begin && source[end - 1] == '\r') --end;
    if (column - 1 > end - begin) return std::nullopt;
    const auto offset = begin + static_cast<std::size_t>(column - 1);
    if (offset < source.size() && (static_cast<unsigned char>(source[offset]) & 0xc0) == 0x80)
        return std::nullopt;
    return offset;
}

bool flag(const Json& row, const char* key, bool& out) {
    if (!row.contains(key) || !row[key].is_boolean()) return false;
    out = row[key].get<bool>();
    return true;
}
} // namespace

std::vector<Finding> import_typed_facts(std::string_view source,
                                        std::string_view current_source,
                                        const Json& document,
                                        std::vector<std::string>& diagnostics) {
    std::vector<Finding> findings;
    const auto current = identity(current_source);
    if (current.empty()) {
        diagnostics.emplace_back("current source identity is empty or invalid");
        return findings;
    }
    if (!document.is_object() || !document.contains("format") ||
        !document["format"].is_string() ||
        document["format"].get<std::string>() != "cx-lint-typed-facts/1") {
        diagnostics.emplace_back("unsupported or missing format; expected cx-lint-typed-facts/1");
        return findings;
    }
    if (!document.contains("facts") || !document["facts"].is_array()) {
        diagnostics.emplace_back("facts must be an array");
        return findings;
    }
    const auto& records = document["facts"];
    if (records.size() > max_records) {
        diagnostics.emplace_back("facts exceeds the 4096 record limit");
        return findings;
    }

    std::vector<std::string> backing;
    std::vector<TypedFact> facts;
    std::vector<LifetimeFact> lifetime;
    std::vector<NoexceptThrowFact> noexcept_throws;
    std::vector<NnodiscardContractFact> result_contracts;
    std::vector<LocalReferenceOriginFact> reference_origins;
    backing.reserve(records.size() * 2);
    facts.reserve(records.size());
    for (std::size_t i = 0; i < records.size(); ++i) {
        const auto prefix = "facts[" + std::to_string(i) + "]: ";
        const auto& row = records[i];
        if (!row.is_object()) { diagnostics.push_back(prefix + "record must be an object"); continue; }
        std::string path_name, kind;
        if (!text_field(row, "path", path_name)) { diagnostics.push_back(prefix + "path must be a bounded string"); continue; }
        if (identity(path_name) != current) continue;
        if (!text_field(row, "kind", kind)) { diagnostics.push_back(prefix + "kind must be a bounded string"); continue; }
        if (kind == "use-after-move") {
            UseAfterMoveFact f;
            std::string name;
            if (!range_field(row, "use", f.use, source) ||
                !flag(row, "objectWasMoved", f.object_was_moved) || !flag(row, "useIsAfterMove", f.use_is_after_move) ||
                (row.contains("objectName") && !text_field(row, "objectName", name))) {
                diagnostics.push_back(prefix + "invalid use-after-move range, name or semantic flags"); continue;
            }
            backing.push_back(std::move(name)); f.object_name = backing.back(); lifetime.emplace_back(f);
        } else if (kind == "dangling-reference-return") {
            DanglingReferenceReturnFact f;
            std::string name;
            if (!range_field(row, "returnExpression", f.return_expression, source) ||
                !flag(row, "returnsReference", f.returns_reference) ||
                !flag(row, "refersToLocalStorage", f.refers_to_local_storage) ||
                !flag(row, "storageDiesAtReturn", f.storage_dies_at_return) ||
                (row.contains("sourcePoint") && !flag(row, "sourcePoint", f.source_point)) ||
                (row.contains("objectName") && !text_field(row, "objectName", name))) {
                diagnostics.push_back(prefix + "invalid dangling-reference-return range, name or semantic flags"); continue;
            }
            backing.push_back(std::move(name)); f.object_name = backing.back(); lifetime.emplace_back(f);
        } else if (kind == "redundant-move-temporary") {
            RedundantMoveTemporaryFact f;
            if (!range_field(row, "expression", f.expression, source) ||
                !range_field(row, "removableMove", f.removable_move, source) ||
                !flag(row, "expressionIsTemporary", f.expression_is_temporary) ||
                !flag(row, "moveIsRedundant", f.move_is_redundant) ||
                !flag(row, "removalPreservesSemantics", f.removal_preserves_semantics)) {
                diagnostics.push_back(prefix + "invalid redundant-move-temporary ranges or semantic flags"); continue;
            }
            lifetime.emplace_back(f);
        } else if (kind == "discarded-owning-resource") {
            DiscardedOwningResourceFact f;
            std::string type;
            if (!range_field(row, "expression", f.expression, source) ||
                !flag(row, "ownsResource", f.owns_resource) || !flag(row, "resultIsDiscarded", f.result_is_discarded) ||
                !flag(row, "destructionLosesResource", f.destruction_loses_resource) ||
                (row.contains("resourceType") && !text_field(row, "resourceType", type))) {
                diagnostics.push_back(prefix + "invalid discarded-owning-resource range, type or semantic flags"); continue;
            }
            backing.push_back(std::move(type)); f.resource_type = backing.back(); lifetime.emplace_back(f);
        } else if (kind == "ignored-result") {
            IgnoredResultFact f;
            if (!range_field(row, "expression", f.expression, source) ||
                !range_field(row, "statement", f.statement, source) ||
                !flag(row, "nonvoid", f.nonvoid) || !flag(row, "nodiscard", f.nodiscard) ||
                !flag(row, "standaloneExpressionStatement", f.standalone_expression_statement)) {
                diagnostics.push_back(prefix + "invalid range or required boolean flag for ignored-result"); continue;
            }
            facts.emplace_back(f);
        } else if (kind == "narrowing") {
            NarrowingFact f;
            std::string from, to;
            if (!range_field(row, "conversion", f.conversion, source) ||
                !text_field(row, "sourceType", from) || !text_field(row, "destinationType", to) ||
                !flag(row, "valueMayChange", f.value_may_change)) {
                diagnostics.push_back(prefix + "invalid range, type text, or required boolean flag for narrowing"); continue;
            }
            backing.push_back(std::move(from)); backing.push_back(std::move(to));
            f.source_type = backing[backing.size() - 2]; f.destination_type = backing.back();
            facts.emplace_back(f);
        } else if (kind == "impossible-comparison") {
            ImpossibleComparisonFact f;
            std::string explanation;
            if (!range_field(row, "comparison", f.comparison, source) ||
                !text_field(row, "explanation", explanation) ||
                !flag(row, "compilerProvedImpossible", f.compiler_proved_impossible)) {
                diagnostics.push_back(prefix + "invalid range, explanation, or required boolean flag for impossible-comparison"); continue;
            }
            backing.push_back(std::move(explanation)); f.explanation = backing.back();
            facts.emplace_back(f);
        } else if (kind == "uninitialized-local-read") {
            UninitializedLocalReadFact fact;
            std::string name;
            if (!range_field(row, "access", fact.access, source) ||
                !flag(row, "possibleUninitialized", fact.possible_uninitialized) ||
                (row.contains("slotName") && !text_field(row, "slotName", name))) {
                diagnostics.push_back(prefix + "invalid range, slot or initialization fact"); continue;
            }
            backing.push_back(std::move(name)); fact.slot_name = backing.back(); facts.emplace_back(fact);
        } else if (kind == "nullable-dereference") {
            NullableDereferenceFact fact;
            if (!range_field(row, "access", fact.access, source) ||
                !flag(row, "possibleNull", fact.possible_null) || !flag(row, "explicitNull", fact.explicit_null)) {
                diagnostics.push_back(prefix + "invalid nullable-dereference fact"); continue;
            }
            facts.emplace_back(fact);
        } else if (kind == "optional-value-access") {
            OptionalValueAccessFact fact;
            if (!range_field(row, "access", fact.access, source) ||
                !flag(row, "receiverIsOptional", fact.receiverIsOptional) ||
                !flag(row, "directValueCall", fact.directValueCall) ||
                !flag(row, "engagedOnAllPaths", fact.engagedOnAllPaths)) {
                diagnostics.push_back(prefix + "invalid optional-value-access range or semantic flags"); continue;
            }
            facts.emplace_back(fact);
        } else if (kind == "local-shadow") {
            LocalShadowFact f;
            std::string name, hidden;
            if (!range_field(row, "declaration", f.declaration, source) ||
                !text_field(row, "name", name) || !text_field(row, "hiddenDeclaration", hidden) ||
                !flag(row, "sameScope", f.same_scope) ||
                !flag(row, "distinctSemanticIdentity", f.distinct_semantic_identity) ||
                (row.contains("nestedScope") && !flag(row, "nestedScope", f.nested_scope))) {
                diagnostics.push_back(prefix + "invalid range, text, or required boolean flag for local-shadow"); continue;
            }
            backing.push_back(std::move(name)); backing.push_back(std::move(hidden));
            f.name = backing[backing.size() - 2]; f.hidden_declaration = backing.back();
            facts.emplace_back(f);
        } else if (kind == "nodiscard-contract") {
            NnodiscardContractFact fact;
            SourceRange expression, statement;
            std::string contract, use;
            if (!range_field(row, "expression", expression, source) ||
                !range_field(row, "statement", statement, source) ||
                !text_field(row, "contract", contract) || !text_field(row, "use", use) ||
                !flag(row, "declaredByProvider", fact.declared_by_provider) ||
                !flag(row, "nonvoid", fact.nonvoid_result) ||
                !flag(row, "standaloneExpressionStatement", fact.standalone_expression_statement) ||
                (row.contains("sourcePoint") && !flag(row, "sourcePoint", fact.source_point))) {
                diagnostics.push_back(prefix + "invalid result contract facts"); continue;
            }
            fact.expression = {expression.offset, expression.length};
            fact.statement = {statement.offset, statement.length};
            if (contract == "nodiscard") fact.contract = ResultContract::nodiscard;
            else if (contract == "mandatory-handling") fact.contract = ResultContract::mandatory_handling;
            else if (contract == "ordinary") fact.contract = ResultContract::ordinary;
            else if (contract != "unknown") { diagnostics.push_back(prefix + "unknown result contract"); continue; }
            if (use == "discarded") fact.use = ResultUse::discarded;
            else if (use == "explicitly-discarded") fact.use = ResultUse::explicitly_discarded;
            else if (use == "consumed") fact.use = ResultUse::consumed;
            else if (use != "unknown") { diagnostics.push_back(prefix + "unknown result use"); continue; }
            if (row.contains("reason")) {
                std::string reason;
                if (text_field(row, "reason", reason)) {
                    backing.push_back(std::move(reason));
                    fact.reason = backing.back();
                } else diagnostics.push_back(prefix + "invalid result contract reason");
            }
            result_contracts.push_back(fact);
        } else if (kind == "local-reference-origin") {
            LocalReferenceOriginFact fact;
            std::string name;
            if (!range_field(row, "ownerDeclaration", fact.owner_declaration, source) ||
                !range_field(row, "escapeExpression", fact.escape_expression, source) ||
                !row.contains("ownerIdentity") || !natural(row["ownerIdentity"]) ||
                !row.contains("escapeIdentity") || !natural(row["escapeIdentity"]) ||
                !flag(row, "returnsReferenceOrView", fact.returns_reference_or_view) ||
                !flag(row, "ownerIsLocal", fact.owner_is_local) ||
                !flag(row, "ownerScopeEndsAtEscape", fact.owner_scope_ends_at_escape) ||
                (row.contains("ownerName") && !text_field(row, "ownerName", name))) {
                diagnostics.push_back(prefix + "invalid local reference origin facts"); continue;
            }
            fact.owner_identity = row["ownerIdentity"].get<std::uint64_t>();
            fact.escape_identity = row["escapeIdentity"].get<std::uint64_t>();
            backing.push_back(std::move(name));
            fact.owner_name = backing.back();
            reference_origins.push_back(fact);
        } else if (kind == "noexcept-throw") {
            NoexceptThrowFact f;
            bool nonthrowing=false,escapes=false;
            if(!range_field(row,"throwExpression",f.throw_expression, source)||
               !flag(row,"nonthrowing",nonthrowing)||!flag(row,"escapesBoundary",escapes)){
                diagnostics.push_back(prefix+"invalid noexcept throw range or semantic flags");continue;
            }
            if(nonthrowing)f.boundary=NoexceptBoundaryState::nonthrowing;
            if(escapes)f.escape=ThrowEscapeState::escapes_boundary;
            noexcept_throws.push_back(f);
        } else if (kind == "unreachable-source") {
            UnreachableSourceFact f;
            if (!range_field(row, "location", f.location, source) ||
                !flag(row, "unreachable", f.unreachable)) {
                diagnostics.push_back(prefix + "invalid range or required boolean flag for unreachable-source"); continue;
            }
            facts.emplace_back(f);
        } else diagnostics.push_back(prefix + "unsupported fact kind '" + kind + "'");
    }
    findings = typed_rule_findings(source, facts);
    auto noexcept_results=noexcept_rule_findings(source,noexcept_throws);
    findings.insert(findings.end(),std::make_move_iterator(noexcept_results.begin()),std::make_move_iterator(noexcept_results.end()));
    auto contract_findings = nodiscard_contract_findings(source, result_contracts);
    findings.insert(findings.end(), std::make_move_iterator(contract_findings.begin()), std::make_move_iterator(contract_findings.end()));
    auto origin_findings = local_reference_origin_findings(source, reference_origins);
    findings.insert(findings.end(), std::make_move_iterator(origin_findings.begin()), std::make_move_iterator(origin_findings.end()));
    auto additional = lifetime_rule_findings(source, lifetime);
    findings.insert(findings.end(), std::make_move_iterator(additional.begin()), std::make_move_iterator(additional.end()));
    return findings;
}

std::vector<Finding> import_cxc_typed_facts(std::string_view source, std::string_view current_source,
                                            const Json& report, std::vector<std::string>& diagnostics) {
    if (!report.is_object() || report.value("format", std::string{}) != "cxc.editor-facts.v1" ||
        report.value("columnUnit", std::string{}) != "byte" ||
        !report.contains("types") || !report["types"].is_array() ||
        !report.contains("observations") || !report["observations"].is_array()) {
        diagnostics.emplace_back("expected a CXC editor facts report with byte columns");
        return {};
    }
    std::map<std::uint64_t, std::string> types;
    std::set<std::uint64_t> class_types;
    std::set<std::uint64_t> duplicate_types;
    for (const auto& row : report["types"]) {
        if (row.is_object() && row.contains("id") && natural(row["id"]) &&
            row.contains("spelling") && row["spelling"].is_string()) {
            const auto id = row["id"].get<std::uint64_t>();
            if (!types.emplace(id, row["spelling"].get<std::string>()).second)
                duplicate_types.insert(id);
            if (id && row.contains("typeKindName") && row["typeKindName"] == "class")
                class_types.insert(id);
        }
    }
    const auto current = std::filesystem::absolute(std::filesystem::path(current_source)).lexically_normal();
    Json normalized = {{"format", "cx-lint-typed-facts/1"}, {"facts", Json::array()}};
    std::vector<std::size_t> lines{0};
    for (std::size_t i = 0; i < source.size(); ++i)
        if (source[i] == '\n') lines.push_back(i + 1);
    if(report.contains("noexceptThrows")&&report["noexceptThrows"].is_array())
        for(const auto& row:report["noexceptThrows"]){
            if(normalized["facts"].size()>=max_records)break;
            if(!row.is_object()||!row.value("nonthrowing",false)||!row.value("escapesBoundary",false)||
               !row.contains("file")||!row["file"].is_string())continue;
            const auto name=row["file"].get<std::string>();
            if(name.empty()||std::filesystem::absolute(std::filesystem::path(name)).lexically_normal()!=current)continue;
            const auto point=source_point(source,lines,row);
            if(!point||source.substr(*point,5)!="throw")continue;
            normalized["facts"].push_back({{"path",current.generic_string()},{"kind","noexcept-throw"},
                {"throwExpression",{{"offset",*point},{"length",5}}},{"nonthrowing",true},{"escapesBoundary",true}});
        }
    std::set<std::size_t> optional_accesses;
    for (const auto& row : report["observations"]) {
        if (!row.is_object() || !row.contains("file") || !row["file"].is_string() ||
            !row.contains("line") || !natural(row["line"]) ||
            !row.contains("column") || !natural(row["column"])) continue;
        const auto name = row["file"].get<std::string>();
        if (name.empty() || std::filesystem::absolute(std::filesystem::path(name)).lexically_normal() != current)
            continue;
        const auto point = source_point(source, lines, row);
        if (!point) continue;
        const auto offset = *point;
        if (row.contains("localShadow") && row["localShadow"].is_object()) {
            const auto& shadow = row["localShadow"];
            if (shadow.value("distinctSemanticIdentity", false) &&
                (shadow.value("sameScope", false) || shadow.value("nestedScope", false)) &&
                shadow.contains("name") && shadow["name"].is_string() &&
                shadow.contains("hiddenDeclaration") && shadow["hiddenDeclaration"].is_string()) {
                normalized["facts"].push_back({{"path", current.generic_string()}, {"kind", "local-shadow"},
                    {"declaration", {{"offset", offset}, {"length", std::size_t(0)}}}, {"name", shadow["name"]},
                    {"hiddenDeclaration", shadow["hiddenDeclaration"]}, {"sameScope", shadow.value("sameScope", false)},
                    {"nestedScope", shadow.value("nestedScope", false)}, {"distinctSemanticIdentity", true}});
                if (normalized["facts"].size() >= max_records) break;
            }
        }
        if (row.contains("danglingReferenceReturn") && row["danglingReferenceReturn"].is_object()) {
            const auto& dangling = row["danglingReferenceReturn"];
            if (dangling.value("returnsReference", false) &&
                dangling.value("refersToLocalStorage", false) && dangling.value("storageDiesAtReturn", false)) {
                Json fact{{"path", current.generic_string()}, {"kind", "dangling-reference-return"},
                    {"returnExpression", {{"offset", offset}, {"length", std::size_t(0)}}},
                    {"sourcePoint", true},
                    {"returnsReference", true}, {"refersToLocalStorage", true}, {"storageDiesAtReturn", true}};
                if (dangling.contains("objectName") && dangling["objectName"].is_string())
                    fact["objectName"] = dangling["objectName"];
                normalized["facts"].push_back(std::move(fact));
                if (normalized["facts"].size() >= max_records) break;
            }
        }
        // The native producer establishes selected std::optional member identity
        // and a disengaged temporary. Unknown states are not negative facts.
        if (row.contains("optionalValueAccess") && row["optionalValueAccess"].is_object()) {
            const auto& access = row["optionalValueAccess"];
            if (access.contains("state") && access["state"] == "disengaged-temporary" &&
                access.contains("receiverTypeId") && natural(access["receiverTypeId"]) &&
                class_types.contains(access["receiverTypeId"].get<std::uint64_t>()) &&
                !duplicate_types.contains(access["receiverTypeId"].get<std::uint64_t>()) &&
                access.contains("member") && access["member"].is_object()) {
                const auto& member = access["member"];
                std::string member_file, range_file;
                if (member.contains("extent") && member["extent"] == "byte-range" &&
                    text_field(member, "file", member_file) && !member_file.empty() &&
                    std::filesystem::absolute(member_file).lexically_normal() == current &&
                    member.contains("range") && member["range"].is_object()) {
                    const auto& range = member["range"];
                    const auto member_point = source_point(source, lines, member);
                    if (member_point && text_field(range, "file", range_file) && !range_file.empty() &&
                        std::filesystem::absolute(range_file).lexically_normal() == current &&
                        range.contains("beginByte") && natural(range["beginByte"]) &&
                        range.contains("endByte") && natural(range["endByte"])) {
                        const auto begin = range["beginByte"].get<std::uint64_t>();
                        const auto end = range["endByte"].get<std::uint64_t>();
                        if (begin == *member_point && end >= begin && end - begin == 5 &&
                            end <= source.size() && source.substr(*member_point, 5) == "value" &&
                            optional_accesses.insert(*member_point).second) {
                            normalized["facts"].push_back({{"path", current.generic_string()},
                                {"kind", "optional-value-access"},
                                {"access", {{"offset", *member_point}, {"length", 5}}},
                                {"receiverIsOptional", true}, {"directValueCall", true},
                                {"engagedOnAllPaths", false}});
                            if (normalized["facts"].size() >= max_records) break;
                        }
                    }
                }
            }
        }
        if (!row.contains("computed") || !natural(row["computed"])) continue;
        const auto from = types.find(row["computed"].get<std::uint64_t>());
        if (from == types.end()) continue;
        if (row.contains("ignoredResult")) {
            const auto& ignored = row["ignoredResult"];
            bool nonvoid = false, standalone = false, nodiscard = false;
            const bool valid_flags = ignored.is_object() &&
                (!ignored.contains("nonvoid") || flag(ignored, "nonvoid", nonvoid)) &&
                (!ignored.contains("standaloneExpressionStatement") ||
                    flag(ignored, "standaloneExpressionStatement", standalone)) &&
                (!ignored.contains("nodiscard") || flag(ignored, "nodiscard", nodiscard));
            if (!valid_flags) {
                diagnostics.emplace_back("invalid CXC ignoredResult semantic flags");
            } else if (nonvoid && standalone) {
                const Json point_range{{"offset", offset}, {"length", std::size_t(0)}};
                if (nodiscard) {
                    Json contract{{"path", current.generic_string()}, {"kind", "nodiscard-contract"},
                        {"expression", point_range}, {"statement", point_range}, {"nonvoid", true},
                        {"contract", "nodiscard"}, {"use", "discarded"}, {"declaredByProvider", true},
                        {"sourcePoint", true},
                        {"standaloneExpressionStatement", true}};
                    if (ignored.contains("reason")) contract["reason"] = ignored.at("reason");
                    normalized["facts"].push_back(std::move(contract));
                } else {
                    normalized["facts"].push_back({{"path", current.generic_string()}, {"kind", "ignored-result"},
                        {"expression", point_range}, {"statement", point_range}, {"nonvoid", true},
                        {"nodiscard", false}, {"standaloneExpressionStatement", true}});
                }
                if (normalized["facts"].size() >= max_records) break;
            }
        }
        if (!row.contains("conversion") || !row["conversion"].is_object()) continue;
        const auto& conversion = row["conversion"];
        const auto kind = conversion.value("kind", std::string{});
        if (kind != "integer-range-exclusion" && kind != "float-width-reduction" && kind != "float-to-int-domain") continue;
        if (!conversion.contains("destination") || !natural(conversion["destination"])) continue;
        const auto to = types.find(conversion["destination"].get<std::uint64_t>());
        if (to == types.end()) continue;
        normalized["facts"].push_back({{"path", current.generic_string()}, {"kind", "narrowing"},
            {"conversion", {{"offset", offset}, {"length", std::size_t(0)}}}, {"sourceType", from->second},
            {"destinationType", to->second}, {"valueMayChange", true}});
        if (normalized["facts"].size() >= max_records) break;
    }
    return import_typed_facts(source, current.generic_string(), normalized, diagnostics);
}

std::vector<Finding> import_cxc_lowir_facts(std::string_view source, std::string_view current_source,
                                            const Json& report, std::vector<std::string>& diagnostics,
                                            const Path& directory) {
    if (!report.is_object() || report.value("schema", std::string{}) != "cxc.gpu-stage.v1" ||
        report.value("factsSchema", std::string{}) != "cxc.lowir-facts.v1" ||
        !report.contains("functions") || !report["functions"].is_array()) {
        diagnostics.emplace_back("expected a cxc.lowir-facts.v1 report");
        return {};
    }
    if (current_source.empty() || current_source.find('\0') != std::string_view::npos) {
        diagnostics.emplace_back("current source identity is empty or invalid");
        return {};
    }
    const auto current = std::filesystem::absolute(std::filesystem::path(current_source)).lexically_normal();
    std::vector<std::size_t> lines{0};
    for (std::size_t i = 0; i < source.size(); ++i)
        if (source[i] == '\n') lines.push_back(i + 1);
    std::vector<TypedFact> facts;
    std::vector<LocalAddressEscapeFact> escapes;
    std::vector<LowIRRegionObservation> regions;
    ReturnPointerOriginsReport return_origins{std::string(current_source),{}};
    auto finish=[&]{auto out=typed_rule_findings(source,facts);auto more=local_address_escape_findings(source,escapes);out.insert(out.end(),more.begin(),more.end());auto region_findings=lowir_region_findings(source,current_source,regions);out.insert(out.end(),region_findings.begin(),region_findings.end());auto returning=return_pointer_origin_findings(source,current_source,return_origins);out.insert(out.end(),returning.begin(),returning.end());return out;};
    auto point_for = [&](const Json& row) -> std::optional<std::size_t> {
        if (!row.is_object() || !row.contains("columnUnit") || !row["columnUnit"].is_string() ||
            row["columnUnit"].get_ref<const std::string&>() != "byte" ||
            !row.contains("source") || !row["source"].is_string()) return std::nullopt;
        const auto& name = row["source"].get_ref<const std::string&>();
        if (name.empty() || name.size() > max_text || name.find('\0') != std::string::npos) return std::nullopt;
        auto file = std::filesystem::path(name);
        if (!file.is_absolute() && !directory.empty()) file = directory / file;
        if (std::filesystem::absolute(file).lexically_normal() != current) return std::nullopt;
        return source_point(source, lines, row);
    };
    auto stage_rows = [](const Json& function, const char* stage_name, const char* rows) -> const Json* {
        if (!function.is_object() || !function.contains(stage_name) || !function[stage_name].is_object()) return nullptr;
        const auto& stage = function[stage_name];
        if (!stage.contains("status") || !stage["status"].is_string() ||
            stage["status"].get_ref<const std::string&>() != "computed" ||
            !stage.contains("advisory") || stage["advisory"] != true ||
            !stage.contains(rows) || !stage[rows].is_array()) return nullptr;
        return &stage[rows];
    };
    for (const auto& function : report["functions"]) {
        if (!function.is_object()) continue;
        std::map<std::uint64_t,std::size_t> instruction_points;
        if(function.contains("instructionLocations") && function.at("instructionLocations").is_array())
            for(const auto& location:function.at("instructionLocations")) {
                if(!location.is_object()||!location.contains("instruction")||!natural(location.at("instruction")))continue;
                if(const auto point=point_for(location))instruction_points.emplace(location.at("instruction").get<std::uint64_t>(),*point);
            }
        if(function.contains("returnPointerOrigins") && function.at("returnPointerOrigins").is_array())
            for(const auto& row:function.at("returnPointerOrigins")) {
                if(!row.is_object() || !row.contains("instruction") || !natural(row.at("instruction")) ||
                   !row.contains("evidence") || !row.at("evidence").is_array())continue;
                const auto found=instruction_points.find(row.at("instruction").get<std::uint64_t>());
                if(found==instruction_points.end())continue;
                bool exclusive_reported=false;
                if(function.contains("returnSlotEscapes") && function.at("returnSlotEscapes").is_array())
                    for(const auto& legacy:function.at("returnSlotEscapes"))
                        if(legacy.is_object() && legacy.value("exclusiveOrigin",false) &&
                           legacy.value("instruction",Json{})==row.at("instruction"))exclusive_reported=true;
                if(exclusive_reported)continue;
                ReturnPointerOriginEntry entry;
                const auto line=std::upper_bound(lines.begin(),lines.end(),found->second);
                const auto line_index=static_cast<std::size_t>(line-lines.begin()-1);
                entry.source=std::string(current_source);
                entry.point=ReturnPointerSourcePoint{line_index+1,found->second-lines[line_index]+1};
                for(const auto& evidence:row.at("evidence")) {
                    const auto kind=evidence.is_object() && evidence.contains("kind") && evidence.at("kind").is_number_integer()?evidence.at("kind").get<int>():4;
                    entry.origins.push_back(kind==0?ReturnPointerOriginKind::local_slot:
                        kind>=1&&kind<=3?ReturnPointerOriginKind::non_local:ReturnPointerOriginKind::unknown);
                }
                return_origins.entries.push_back(std::move(entry));
                if(return_origins.entries.size()+facts.size()+regions.size()+escapes.size()>=max_records)return finish();
            }
        const auto region_location=[&](const Json& row)->std::optional<LowIRLocation> {
            if(!row.is_object()||!row.contains("instruction")||!natural(row.at("instruction")))return {};
            const auto found=instruction_points.find(row.at("instruction").get<std::uint64_t>());
            if(found==instruction_points.end())return {};
            return LowIRLocation{current_source,{found->second,0}};
        };
        if(function.contains("localMemoryRanges")&&function.at("localMemoryRanges").is_array())
            for(const auto& row:function.at("localMemoryRanges")) {
                // LowirMemoryRangeStatus::outside_slot = 3 in the v1 schema.
                if(row.is_object()&&row.value("status",0)==3)regions.emplace_back(LocalMemoryRangeObservation{MemoryRangeStatus::outside_slot,region_location(row)});
                if(regions.size()+facts.size()+escapes.size()>=max_records)return finish();
            }
        if(function.contains("localStoreLiveness")&&function.at("localStoreLiveness").is_object())
            for(const auto& row:function.at("localStoreLiveness").value("stores",Json::array())) {
                if(row.is_object()&&row.contains("overwrittenBy")&&natural(row.at("overwrittenBy")))
                    regions.emplace_back(LocalStoreLivenessObservation{StoreLivenessStatus::definitely_overwritten,region_location(row)});
                if(regions.size()+facts.size()+escapes.size()>=max_records)return finish();
            }
        // These records are supplied directly by LowIR for each function.
        // Only an explicit positive proof at a matching byte location is used.
        if (function.contains("unreachableSource") && function["unreachableSource"].is_array()) {
            for (const auto& row : function["unreachableSource"]) {
                bool unreachable = false;
                if (!row.is_object() || !flag(row, "unreachable", unreachable) || !unreachable) continue;
                if (!row.contains("block") || !natural(row["block"]) ||
                    !row.contains("instruction") || !natural(row["instruction"]) ||
                    !row.contains("fileId") || !natural(row["fileId"])) continue;
                const auto point = point_for(row);
                if (!point) continue;
                facts.emplace_back(UnreachableSourceFact{{*point, 0}, true});
                if (facts.size() >= max_records) return finish();
            }
        }
        if (const auto* rows = stage_rows(function, "localInitialization", "diagnostics")) {
            for (const auto& row : *rows) {
                const auto point = point_for(row);
                if (!point) continue;
                std::string_view slot;
                if (row.contains("slotName") && row["slotName"].is_string()) slot = row["slotName"].get_ref<const std::string&>();
                facts.emplace_back(UninitializedLocalReadFact{{*point, 0}, slot, true});
                if (facts.size() >= max_records) return finish();
            }
        }
        if(function.contains("returnSlotEscapes")&&function["returnSlotEscapes"].is_array()){
            for(const auto& row:function["returnSlotEscapes"]){
                const auto point=point_for(row);
                if(!point||!row.value("exclusiveOrigin",false))continue;
                std::string_view slot;
                if(row.contains("slotName")&&row["slotName"].is_string())slot=row["slotName"].get_ref<const std::string&>();
                escapes.push_back({*point,slot,true});
                if(facts.size()+escapes.size()>=max_records)return finish();
            }
        }
        if (const auto* rows = stage_rows(function, "pointerOrigins", "dereferences")) {
            for (const auto& row : *rows) {
                const auto point = point_for(row);
                if (!point) continue;
                const auto kind = row.value("kind", std::string{});
                if (kind != "explicit-null" && kind != "nullable") continue;
                facts.emplace_back(NullableDereferenceFact{{*point, 0}, kind == "explicit-null", true});
                if (facts.size() >= max_records) return finish();
            }
        }
    }
    return finish();
}

} // namespace cx::lint
