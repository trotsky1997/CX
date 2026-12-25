// SPDX-License-Identifier: Apache-2.0
#include "ctu_effects.hpp"
#include "detail.hpp"

#include <algorithm>
#include <map>
#include <set>
#include <stack>
#include <utility>

namespace cx::analyzer {
namespace {

bool is_truthy_boundary_field(const Json& object, const char* key) {
    if (!object.is_object() || !object.contains(key)) return false;
    const auto& value = object.at(key);
    if (value.is_null()) return false;
    if (value.is_boolean()) return value.get<bool>();
    if (value.is_string()) return !value.get<std::string>().empty();
    if (value.is_array() || value.is_object()) return !value.empty();
    return true;
}

Json symbol_json(const ProgramSymbol& id) {
    Json out = Json::object();
    out["materialId"] = id.material_id;
    out["symbol"] = id.symbol;
    return out;
}

ProgramSymbol parse_program_symbol(const Json& value, const char* error_code, const char* context_label) {
    if (!value.is_object()) {
        throw Error(error_code, std::string(context_label) + " must be an object with materialId and symbol");
    }
    const auto material_id = detail::text(value, "materialId");
    if (material_id.empty()) {
        throw Error(error_code, std::string(context_label) + " requires an explicit non-empty materialId");
    }
    if (!value.contains("symbol") || !detail::natural(value.at("symbol"))) {
        throw Error(error_code, std::string(context_label) + " requires a non-negative integer LowIR symbol");
    }
    return ProgramSymbol{material_id, value.at("symbol").get<std::uint64_t>()};
}

void collect_edge_metadata(const Json& source, Json& target) {
    if (!source.is_object()) return;
    for (const char* field : {"targetKind", "boundaryPresent", "abiBoundary", "kind", "symbolName", "linkStatus", "note"}) {
        if (source.contains(field)) target[field] = source.at(field);
    }
}

std::vector<LinkSymbolEdge> parse_link_edges_json(const Json& link_edges, std::size_t max_records) {
    std::vector<LinkSymbolEdge> parsed;
    if (link_edges.is_null()) return parsed;
    if (!link_edges.is_array()) {
        throw Error("invalid_link_edges", "Caller-supplied link-resolution edges must be an array");
    }
    if (link_edges.size() > max_records) {
        throw Error("record_limit", "Link-resolution edges exceed the analyzer budget");
    }
    parsed.reserve(link_edges.size());
    for (const auto& row : link_edges) {
        if (!row.is_object()) {
            throw Error("invalid_link_edge", "Each link-resolution edge must be a JSON object");
        }
        LinkSymbolEdge edge;
        if (row.contains("from") || row.contains("to")) {
            if (!row.contains("from") || !row.contains("to")) {
                throw Error("invalid_link_edge", "Link-resolution edge requires both 'from' and 'to' symbol endpoints");
            }
            edge.from = parse_program_symbol(row.at("from"), "invalid_link_edge", "Link edge 'from'");
            edge.to = parse_program_symbol(row.at("to"), "invalid_link_edge", "Link edge 'to'");
        } else if (row.contains("source") || row.contains("target")) {
            if (!row.contains("source") || !row.contains("target")) {
                throw Error("invalid_link_edge", "Link-resolution edge requires both 'source' and 'target' symbol endpoints");
            }
            edge.from = parse_program_symbol(row.at("source"), "invalid_link_edge", "Link edge 'source'");
            edge.to = parse_program_symbol(row.at("target"), "invalid_link_edge", "Link edge 'target'");
        } else {
            const auto from_material = detail::text(row, "fromMaterialId");
            const auto to_material = detail::text(row, "toMaterialId");
            if (from_material.empty() || !row.contains("fromSymbol") || !detail::natural(row.at("fromSymbol")) ||
                to_material.empty() || !row.contains("toSymbol") || !detail::natural(row.at("toSymbol"))) {
                throw Error("invalid_link_edge", "Link-resolution edge requires explicit (materialId, symbol) endpoints");
            }
            edge.from = ProgramSymbol{from_material, row.at("fromSymbol").get<std::uint64_t>()};
            edge.to = ProgramSymbol{to_material, row.at("toSymbol").get<std::uint64_t>()};
        }
        if (row.contains("metadata") && row.at("metadata").is_object()) {
            edge.metadata = row.at("metadata");
        }
        collect_edge_metadata(row, edge.metadata);
        parsed.push_back(std::move(edge));
    }
    return parsed;
}

ProgramEffectsInput extract_program_input(const Json& item) {
    if (!item.is_object()) {
        throw Error("invalid_ctu_program", "Each CTU program entry must be a JSON object");
    }
    const auto top_material = detail::text(item, "materialId");
    std::string prov_material;
    if (item.contains("provenance")) {
        if (!item.at("provenance").is_object()) {
            throw Error("invalid_ctu_program", "Program provenance must be a JSON object");
        }
        prov_material = detail::text(item.at("provenance"), "materialId");
    }
    if (!top_material.empty() && !prov_material.empty() && top_material != prov_material) {
        throw Error("invalid_ctu_program", "Program materialId does not match provenance.materialId");
    }
    const std::string material_id = !top_material.empty() ? top_material : prov_material;
    if (material_id.empty()) {
        throw Error("missing_material_id", "CTU effect composition requires an explicit non-empty materialId per program");
    }

    ProgramEffectsInput input;
    input.material_id = material_id;
    if (item.contains("interproceduralEffects")) {
        if (!item.at("interproceduralEffects").is_object()) {
            throw Error("unsupported_effect_report", "interproceduralEffects must be a JSON object");
        }
        input.interprocedural_effects = item.at("interproceduralEffects");
    } else if (item.contains("summary")) {
        if (!item.at("summary").is_object()) {
            throw Error("unsupported_effect_report", "Program effect summary must be a JSON object");
        }
        input.interprocedural_effects = item.at("summary");
    } else {
        input.interprocedural_effects = item;
    }

    if (item.contains("provenance")) {
        input.provenance = item.at("provenance");
    } else {
        input.provenance = Json{{"materialId", material_id}};
    }
    if (item.contains("functionNames")) {
        if (!item.at("functionNames").is_object()) {
            throw Error("invalid_ctu_program", "functionNames must be a JSON object");
        }
        input.function_names = item.at("functionNames");
    }
    return input;
}

const Json& unwrap_programs_array(const Json& programs) {
    if (programs.is_array()) return programs;
    if (programs.is_object() && programs.contains("programs") && programs.at("programs").is_array()) {
        return programs.at("programs");
    }
    throw Error("invalid_ctu_program", "CTU composition requires an array of per-Program interproceduralEffects");
}

struct ParsedProgram {
    std::string material_id;
    Json provenance;
    Json summary;
    bool body_coverage_complete = false;
    bool all_nonlocal_calls_have_boundary = false;
    std::optional<bool> reported_body_coverage_complete;
    std::optional<bool> reported_all_nonlocal_calls_have_boundary;
    Json unavailable_definitions;
    Json execution_device;
    std::size_t function_count = 0;
    std::size_t call_count = 0;
    std::size_t resolved_cross_tu_call_count = 0;
    std::size_t unresolved_call_count = 0;
    std::size_t abi_boundary_count = 0;
};

struct FunctionNode {
    ProgramSymbol id;
    std::size_t program_index = 0;
    Json native_function;
    std::map<std::string, bool> direct_effects;
    std::map<std::string, bool> composed_effects;
    bool local_recursive = false;
    bool composed_recursive = false;
    bool cross_tu_recursive = false;
    bool reaches_recursion = false;
    Json uncovered_calls = Json::array();
    Json direct_abi_metadata;
    bool has_direct_abi_boundary = false;
    bool has_direct_unresolved = false;
    bool has_reachable_uncovered = false;
    bool has_reachable_unresolved = false;
    bool has_reachable_abi = false;
    bool has_incomplete_body_coverage = false;
    bool coverage_complete = false;
    std::vector<Json> resolved_calls;
    std::vector<Json> unresolved_calls;
    std::vector<Json> abi_boundaries;
    std::set<ProgramSymbol> reachable_boundary_sources;
};

struct ResolvedLinkEntry {
    LinkSymbolEdge edge;
    std::size_t used_by_calls = 0;
    bool target_defined = false;
};

void merge_effect_map(std::map<std::string, bool>& dst, const std::map<std::string, bool>& src) {
    for (const auto& [key, value] : src) {
        auto [it, inserted] = dst.emplace(key, value);
        if (!inserted) it->second = it->second || value;
    }
}

Json effect_map_to_json(const std::map<std::string, bool>& effects) {
    Json out = Json::object();
    for (const auto& [key, value] : effects) {
        out[key] = value;
    }
    return out;
}

bool has_nonempty_unavailable_definitions(const Json& value) {
    if (value.is_null()) return false;
    if (value.is_boolean()) return value.get<bool>();
    if (value.is_number_unsigned()) return value.get<std::uint64_t>() > 0;
    if (value.is_number_integer()) return value.get<std::int64_t>() > 0;
    if (value.is_array() || value.is_object() || value.is_string()) return !value.empty();
    return true;
}

} // namespace

Json compose_ctu_effects(
    const std::vector<ProgramEffectsInput>& programs,
    const std::vector<LinkSymbolEdge>& link_edges,
    const CtuEffectsLimits& limits) {
    if (programs.size() > limits.max_records) {
        throw Error("record_limit", "Program count exceeds the analyzer budget");
    }
    if (link_edges.size() > limits.max_records) {
        throw Error("record_limit", "Link-resolution edges exceed the analyzer budget");
    }

    // Index caller-supplied linker symbol edges strictly by (materialId, symbol).
    std::map<ProgramSymbol, ResolvedLinkEntry> link_map;
    for (const auto& edge : link_edges) {
        if (edge.from.material_id.empty() || edge.to.material_id.empty()) {
            throw Error("invalid_link_edge", "Link-resolution edge requires explicit non-empty materialIds");
        }
        auto it = link_map.find(edge.from);
        if (it != link_map.end()) {
            if (it->second.edge.to != edge.to) {
                throw Error("ambiguous_link_edge", "Conflicting linker symbol resolutions for the same (materialId, symbol)");
            }
            continue;
        }
        link_map.emplace(edge.from, ResolvedLinkEntry{edge, 0, false});
    }

    std::vector<ParsedProgram> parsed_programs;
    parsed_programs.reserve(programs.size());
    std::map<std::string, std::size_t> program_by_material;

    std::vector<FunctionNode> nodes;
    std::map<ProgramSymbol, std::size_t> node_by_symbol;
    std::size_t total_calls = 0;

    for (const auto& input : programs) {
        if (input.material_id.empty()) {
            throw Error("missing_material_id", "CTU effect composition requires an explicit non-empty materialId per program");
        }
        if (program_by_material.find(input.material_id) != program_by_material.end()) {
            throw Error("duplicate_material_id", "Duplicate materialId in CTU effect composition inputs");
        }
        const auto& summary = input.interprocedural_effects;
        if (!summary.is_object() ||
            detail::text(summary, "scope") != "program-local-direct-definitions" ||
            detail::text(summary, "identity") != "lowir-symbol-id" ||
            !summary.contains("functions") || !summary.at("functions").is_array() ||
            !summary.contains("calls") || !summary.at("calls").is_array()) {
            throw Error("unsupported_effect_report", "Interprocedural effects require program-local-direct-definitions scope and lowir-symbol-id identity");
        }

        if (nodes.size() + summary.at("functions").size() > limits.max_records) {
            throw Error("record_limit", "Interprocedural effect function count exceeds the analyzer budget");
        }
        if (total_calls + summary.at("calls").size() > limits.max_records) {
            throw Error("record_limit", "Interprocedural effect call count exceeds the analyzer budget");
        }

        ParsedProgram prog;
        prog.material_id = input.material_id;
        prog.provenance = input.provenance.is_object() ? input.provenance : Json{{"materialId", input.material_id}};
        if (!prog.provenance.contains("materialId")) prog.provenance["materialId"] = input.material_id;
        prog.summary = summary;
        if (summary.contains("bodyCoverageComplete")) {
            if (!summary.at("bodyCoverageComplete").is_boolean()) {
                throw Error("invalid_effect_report", "bodyCoverageComplete must be a boolean");
            }
            prog.reported_body_coverage_complete = summary.at("bodyCoverageComplete").get<bool>();
            prog.body_coverage_complete = *prog.reported_body_coverage_complete;
        }
        if (summary.contains("allNonlocalCallsHaveBoundary")) {
            if (!summary.at("allNonlocalCallsHaveBoundary").is_boolean()) {
                throw Error("invalid_effect_report", "allNonlocalCallsHaveBoundary must be a boolean");
            }
            prog.reported_all_nonlocal_calls_have_boundary = summary.at("allNonlocalCallsHaveBoundary").get<bool>();
            prog.all_nonlocal_calls_have_boundary = *prog.reported_all_nonlocal_calls_have_boundary;
        }
        if (summary.contains("unavailableDefinitions")) prog.unavailable_definitions = summary.at("unavailableDefinitions");
        if (summary.contains("executionDevice")) prog.execution_device = summary.at("executionDevice");
        prog.function_count = summary.at("functions").size();
        prog.call_count = summary.at("calls").size();
        total_calls += prog.call_count;

        const std::size_t prog_idx = parsed_programs.size();
        program_by_material.emplace(prog.material_id, prog_idx);
        parsed_programs.push_back(std::move(prog));

        for (const auto& fn : summary.at("functions")) {
            if (!fn.is_object() || !fn.contains("symbol") || !detail::natural(fn.at("symbol"))) {
                throw Error("invalid_effect_function", "Each effect function record requires a non-negative integer LowIR symbol");
            }
            const ProgramSymbol sym_id{input.material_id, fn.at("symbol").get<std::uint64_t>()};
            if (node_by_symbol.find(sym_id) != node_by_symbol.end()) {
                throw Error("duplicate_symbol_id", "Duplicate LowIR symbol ID within the same materialId");
            }

            FunctionNode node;
            node.id = sym_id;
            node.program_index = prog_idx;

            if (fn.contains("nativeFunction") && fn.at("nativeFunction").is_object()) {
                node.native_function = fn.at("nativeFunction");
            } else {
                const auto sym_key = fn.at("symbol").dump();
                if (input.function_names.is_object() && input.function_names.contains(sym_key)) {
                    node.native_function = input.function_names.at(sym_key);
                } else if (fn.contains("name") || fn.contains("objectName")) {
                    node.native_function = Json{
                        {"name", fn.value("name", Json{})},
                        {"objectName", fn.value("objectName", Json{})}
                    };
                }
            }

            if (fn.contains("effects")) {
                if (!fn.at("effects").is_object()) {
                    throw Error("invalid_effect_flags", "Function effects must be a JSON object of boolean flags");
                }
                for (const auto& [effect_name, effect_val] : fn.at("effects").items()) {
                    if (!effect_val.is_boolean()) {
                        throw Error("invalid_effect_flags", "Each may-effect flag must be a boolean");
                    }
                    node.direct_effects[effect_name] = effect_val.get<bool>();
                }
            }

            if (fn.contains("recursive")) {
                if (!fn.at("recursive").is_boolean()) {
                    throw Error("invalid_effect_function", "Function recursive flag must be a boolean");
                }
                node.local_recursive = fn.at("recursive").get<bool>();
            }

            if (fn.contains("uncoveredCalls")) {
                if (!fn.at("uncoveredCalls").is_array()) {
                    throw Error("invalid_effect_function", "uncoveredCalls must be a JSON array");
                }
                node.uncovered_calls = fn.at("uncoveredCalls");
            }

            if (is_truthy_boundary_field(fn, "abiBoundary") ||
                is_truthy_boundary_field(fn, "external") ||
                (fn.contains("boundaryPresent") && fn.at("boundaryPresent") == true)) {
                node.has_direct_abi_boundary = true;
                Json boundary = Json::object();
                boundary["kind"] = "function-abi-boundary";
                boundary["materialId"] = sym_id.material_id;
                boundary["symbol"] = sym_id.symbol;
                if (fn.contains("abiBoundary")) boundary["abiBoundary"] = fn.at("abiBoundary");
                if (fn.contains("external")) boundary["external"] = fn.at("external");
                if (fn.contains("boundaryPresent")) boundary["boundaryPresent"] = fn.at("boundaryPresent");
                node.direct_abi_metadata = boundary;
                node.abi_boundaries.push_back(std::move(boundary));
            }

            node.has_incomplete_body_coverage = !parsed_programs[prog_idx].body_coverage_complete;
            node.has_reachable_uncovered = !node.uncovered_calls.empty();
            node.has_reachable_abi = node.has_direct_abi_boundary;

            const std::size_t node_idx = nodes.size();
            node_by_symbol.emplace(sym_id, node_idx);
            nodes.push_back(std::move(node));
        }
    }

    if (parsed_programs.empty()) {
        Json empty_cov = Json::object();
        empty_cov["programCount"] = 0;
        empty_cov["functionCount"] = 0;
        empty_cov["linkEdgeCount"] = link_map.size();
        empty_cov["resolvedCrossTuCallCount"] = 0;
        empty_cov["unresolvedCallCount"] = 0;
        empty_cov["abiBoundaryCount"] = 0;
        empty_cov["uncoveredCallFunctionCount"] = 0;
        empty_cov["recursiveFunctionCount"] = 0;
        empty_cov["crossTuRecursiveFunctionCount"] = 0;
        empty_cov["allProgramsBodyCoverageComplete"] = false;
        empty_cov["allOriginalNonlocalCallsHaveBoundary"] = false;
        empty_cov["allRemainingUnresolvedHaveBoundary"] = false;
        empty_cov["hasUnresolvedCalls"] = false;
        empty_cov["hasUncoveredCalls"] = false;
        empty_cov["hasAbiBoundaries"] = false;
        empty_cov["hasRecursion"] = false;

        Json result = Json::object();
        result["format"] = "cx-analyzer-ctu-effects/1";
        result["status"] = "unknown";
        result["scope"] = "cross-translation-unit-effect-closure";
        result["identity"] = "material-id-and-lowir-symbol-id";
        result["programs"] = Json::array();
        result["functions"] = Json::array();
        result["resolvedLinkEdges"] = Json::array();
        result["unresolvedCalls"] = Json::array();
        result["abiBoundaries"] = Json::array();
        result["coverageBoundaries"] = Json::array();
        result["coverage"] = std::move(empty_cov);
        return result;
    }

    // Build directed call graph and classify resolved vs boundary calls.
    std::vector<std::vector<std::size_t>> adj(nodes.size());
    std::vector<Json> global_unresolved_calls;
    std::vector<Json> global_abi_boundaries;
    std::vector<Json> global_coverage_boundaries;

    // Record program-level and function-level coverage boundaries first.
    for (const auto& prog : parsed_programs) {
        if (!prog.body_coverage_complete) {
            Json b = Json::object();
            b["kind"] = "incomplete-body-coverage";
            b["materialId"] = prog.material_id;
            b["bodyCoverageComplete"] = false;
            if (prog.reported_body_coverage_complete.has_value()) {
                b["reportedBodyCoverageComplete"] = *prog.reported_body_coverage_complete;
            }
            global_coverage_boundaries.push_back(std::move(b));
        }
        if (has_nonempty_unavailable_definitions(prog.unavailable_definitions)) {
            Json b = Json::object();
            b["kind"] = "unavailable-definitions";
            b["materialId"] = prog.material_id;
            b["unavailableDefinitions"] = prog.unavailable_definitions;
            global_coverage_boundaries.push_back(std::move(b));
        }
        if (!prog.all_nonlocal_calls_have_boundary) {
            Json b = Json::object();
            b["kind"] = "nonlocal-calls-missing-boundary";
            b["materialId"] = prog.material_id;
            b["allNonlocalCallsHaveBoundary"] = false;
            global_coverage_boundaries.push_back(std::move(b));
        }
    }

    for (const auto& node : nodes) {
        if (!node.uncovered_calls.empty()) {
            Json b = Json::object();
            b["kind"] = "uncovered-calls";
            b["materialId"] = node.id.material_id;
            b["symbol"] = node.id.symbol;
            b["uncoveredCalls"] = node.uncovered_calls;
            global_coverage_boundaries.push_back(std::move(b));
        }
        for (const auto& abi : node.abi_boundaries) {
            global_abi_boundaries.push_back(abi);
            global_coverage_boundaries.push_back(abi);
        }
    }

    bool all_remaining_unresolved_have_boundary = true;

    for (std::size_t prog_idx = 0; prog_idx < parsed_programs.size(); ++prog_idx) {
        auto& prog = parsed_programs[prog_idx];
        const auto& calls = prog.summary.at("calls");

        for (const auto& call : calls) {
            if (!call.is_object() || !call.contains("caller") || !detail::natural(call.at("caller"))) {
                throw Error("invalid_effect_call", "Each call record requires a non-negative integer caller symbol");
            }
            const auto caller_sym = call.at("caller").get<std::uint64_t>();
            const ProgramSymbol caller_id{prog.material_id, caller_sym};
            const auto caller_it = node_by_symbol.find(caller_id);
            const bool caller_defined = (caller_it != node_by_symbol.end());
            if (!caller_defined) {
                Json b = Json::object();
                b["kind"] = "missing-caller-definition";
                b["materialId"] = prog.material_id;
                b["caller"] = caller_sym;
                global_coverage_boundaries.push_back(std::move(b));
            }

            const std::string target_kind = detail::text(call, "targetKind");
            const bool has_boundary_present_field = call.contains("boundaryPresent");
            if (has_boundary_present_field && !call.at("boundaryPresent").is_boolean()) {
                throw Error("invalid_effect_call", "boundaryPresent must be a boolean when present");
            }
            const bool boundary_present = has_boundary_present_field && call.at("boundaryPresent").get<bool>();
            const bool call_has_abi_marker =
                target_kind == "abi" ||
                target_kind == "abi-boundary" ||
                target_kind == "ffi" ||
                is_truthy_boundary_field(call, "abiBoundary");

            const auto attach_call_fields = [&](Json& record) {
                if (call.contains("instruction")) record["instruction"] = call.at("instruction");
                if (!target_kind.empty()) record["targetKind"] = target_kind;
                if (has_boundary_present_field) record["boundaryPresent"] = boundary_present;
                if (call.contains("abiBoundary")) record["abiBoundary"] = call.at("abiBoundary");
            };

            const bool callee_is_null = !call.contains("callee") || call.at("callee").is_null();
            if (callee_is_null) {
                Json unres = Json::object();
                unres["kind"] = "unresolved-call";
                unres["materialId"] = prog.material_id;
                unres["caller"] = caller_sym;
                unres["callee"] = Json{};
                unres["reason"] = (target_kind == "indirect") ? "indirect-call" : "null-callee";
                attach_call_fields(unres);

                if (!boundary_present) all_remaining_unresolved_have_boundary = false;
                prog.unresolved_call_count++;
                global_unresolved_calls.push_back(unres);
                global_coverage_boundaries.push_back(unres);

                if (call_has_abi_marker || boundary_present) {
                    Json abi = unres;
                    abi["kind"] = "abi-boundary";
                    prog.abi_boundary_count++;
                    global_abi_boundaries.push_back(abi);
                    if (caller_defined) {
                        auto& caller_node = nodes[caller_it->second];
                        caller_node.has_direct_abi_boundary = true;
                        caller_node.has_reachable_abi = true;
                        caller_node.abi_boundaries.push_back(std::move(abi));
                    }
                }
                if (caller_defined) {
                    auto& caller_node = nodes[caller_it->second];
                    caller_node.has_direct_unresolved = true;
                    caller_node.has_reachable_unresolved = true;
                    caller_node.unresolved_calls.push_back(std::move(unres));
                }
                continue;
            }

            if (!detail::natural(call.at("callee"))) {
                throw Error("invalid_effect_call", "Call callee must be null or a non-negative integer LowIR symbol");
            }
            const auto callee_local_sym = call.at("callee").get<std::uint64_t>();
            const ProgramSymbol local_ref{prog.material_id, callee_local_sym};

            const auto link_it = link_map.find(local_ref);
            if (link_it != link_map.end()) {
                link_it->second.used_by_calls++;
                const ProgramSymbol& target = link_it->second.edge.to;
                const auto target_it = node_by_symbol.find(target);
                const bool target_defined = (target_it != node_by_symbol.end());
                if (target_defined) link_it->second.target_defined = true;

                const auto& edge_meta = link_it->second.edge.metadata;
                const bool edge_abi_marker =
                    call_has_abi_marker ||
                    detail::text(edge_meta, "targetKind") == "abi" ||
                    is_truthy_boundary_field(edge_meta, "abiBoundary");

                bool cross_device_boundary = false;
                if (target_defined) {
                    const auto& target_prog = parsed_programs[nodes[target_it->second].program_index];
                    if (!prog.execution_device.is_null() && !target_prog.execution_device.is_null() &&
                        prog.execution_device != target_prog.execution_device) {
                        cross_device_boundary = true;
                    }
                }

                if (target_defined) {
                    const bool cross_tu = (target.material_id != prog.material_id);
                    if (cross_tu) prog.resolved_cross_tu_call_count++;
                    if (caller_defined) {
                        adj[caller_it->second].push_back(target_it->second);
                        Json resolved = Json::object();
                        resolved["callerMaterialId"] = prog.material_id;
                        resolved["callerSymbol"] = caller_sym;
                        resolved["calleeLocalSymbol"] = callee_local_sym;
                        resolved["targetMaterialId"] = target.material_id;
                        resolved["targetSymbol"] = target.symbol;
                        resolved["resolutionKind"] = "linker-edge";
                        resolved["crossTranslationUnit"] = cross_tu;
                        attach_call_fields(resolved);
                        nodes[caller_it->second].resolved_calls.push_back(std::move(resolved));
                    }

                    if (edge_abi_marker || cross_device_boundary) {
                        Json abi = Json::object();
                        abi["kind"] = cross_device_boundary ? "cross-device-abi-boundary" : "abi-boundary";
                        abi["materialId"] = prog.material_id;
                        abi["caller"] = caller_sym;
                        abi["calleeLocalSymbol"] = callee_local_sym;
                        abi["resolvedTarget"] = symbol_json(target);
                        attach_call_fields(abi);
                        if (cross_device_boundary) {
                            abi["callerExecutionDevice"] = prog.execution_device;
                            abi["targetExecutionDevice"] = parsed_programs[nodes[target_it->second].program_index].execution_device;
                        }
                        prog.abi_boundary_count++;
                        global_abi_boundaries.push_back(abi);
                        global_coverage_boundaries.push_back(abi);
                        if (caller_defined) {
                            auto& caller_node = nodes[caller_it->second];
                            caller_node.has_direct_abi_boundary = true;
                            caller_node.has_reachable_abi = true;
                            caller_node.abi_boundaries.push_back(std::move(abi));
                        }
                    }
                } else {
                    Json unres = Json::object();
                    unres["kind"] = "unresolved-call";
                    unres["materialId"] = prog.material_id;
                    unres["caller"] = caller_sym;
                    unres["callee"] = callee_local_sym;
                    unres["resolvedTarget"] = symbol_json(target);
                    unres["reason"] = "resolved-target-definition-unavailable";
                    attach_call_fields(unres);

                    const bool effective_boundary =
                        boundary_present ||
                        (edge_meta.contains("boundaryPresent") && edge_meta.at("boundaryPresent") == true);
                    if (!effective_boundary) all_remaining_unresolved_have_boundary = false;

                    prog.unresolved_call_count++;
                    global_unresolved_calls.push_back(unres);
                    global_coverage_boundaries.push_back(unres);

                    if (edge_abi_marker || effective_boundary) {
                        Json abi = unres;
                        abi["kind"] = "abi-boundary";
                        prog.abi_boundary_count++;
                        global_abi_boundaries.push_back(abi);
                        if (caller_defined) {
                            auto& caller_node = nodes[caller_it->second];
                            caller_node.has_direct_abi_boundary = true;
                            caller_node.has_reachable_abi = true;
                            caller_node.abi_boundaries.push_back(std::move(abi));
                        }
                    }
                    if (caller_defined) {
                        auto& caller_node = nodes[caller_it->second];
                        caller_node.has_direct_unresolved = true;
                        caller_node.has_reachable_unresolved = true;
                        caller_node.unresolved_calls.push_back(std::move(unres));
                    }
                }
                continue;
            }

            // No linker edge: resolve ONLY if local_ref is defined inside the SAME materialId.
            const auto local_target_it = node_by_symbol.find(local_ref);
            if (local_target_it != node_by_symbol.end()) {
                if (caller_defined) {
                    adj[caller_it->second].push_back(local_target_it->second);
                    Json resolved = Json::object();
                    resolved["callerMaterialId"] = prog.material_id;
                    resolved["callerSymbol"] = caller_sym;
                    resolved["calleeLocalSymbol"] = callee_local_sym;
                    resolved["targetMaterialId"] = prog.material_id;
                    resolved["targetSymbol"] = callee_local_sym;
                    resolved["resolutionKind"] = "program-local-definition";
                    resolved["crossTranslationUnit"] = false;
                    attach_call_fields(resolved);
                    nodes[caller_it->second].resolved_calls.push_back(std::move(resolved));
                }
                if (call_has_abi_marker) {
                    Json abi = Json::object();
                    abi["kind"] = "abi-boundary";
                    abi["materialId"] = prog.material_id;
                    abi["caller"] = caller_sym;
                    abi["callee"] = callee_local_sym;
                    attach_call_fields(abi);
                    prog.abi_boundary_count++;
                    global_abi_boundaries.push_back(abi);
                    global_coverage_boundaries.push_back(abi);
                    if (caller_defined) {
                        auto& caller_node = nodes[caller_it->second];
                        caller_node.has_direct_abi_boundary = true;
                        caller_node.has_reachable_abi = true;
                        caller_node.abi_boundaries.push_back(std::move(abi));
                    }
                }
                continue;
            }

            // Unresolved external local symbol (never merge by name or integer ID).
            Json unres = Json::object();
            unres["kind"] = "unresolved-call";
            unres["materialId"] = prog.material_id;
            unres["caller"] = caller_sym;
            unres["callee"] = callee_local_sym;
            unres["reason"] = "unresolved-external-symbol";
            attach_call_fields(unres);

            if (!boundary_present) all_remaining_unresolved_have_boundary = false;
            prog.unresolved_call_count++;
            global_unresolved_calls.push_back(unres);
            global_coverage_boundaries.push_back(unres);

            if (call_has_abi_marker || boundary_present) {
                Json abi = unres;
                abi["kind"] = "abi-boundary";
                prog.abi_boundary_count++;
                global_abi_boundaries.push_back(abi);
                if (caller_defined) {
                    auto& caller_node = nodes[caller_it->second];
                    caller_node.has_direct_abi_boundary = true;
                    caller_node.has_reachable_abi = true;
                    caller_node.abi_boundaries.push_back(std::move(abi));
                }
            }
            if (caller_defined) {
                auto& caller_node = nodes[caller_it->second];
                caller_node.has_direct_unresolved = true;
                caller_node.has_reachable_unresolved = true;
                caller_node.unresolved_calls.push_back(std::move(unres));
            }
        }
    }

    // Deduplicate adjacency lists for deterministic Tarjan traversal.
    for (auto& edges : adj) {
        std::sort(edges.begin(), edges.end());
        edges.erase(std::unique(edges.begin(), edges.end()), edges.end());
    }

    // Tarjan's strongly connected components (yields SCCs in bottom-up topological order).
    const std::size_t n = nodes.size();
    std::vector<std::size_t> index_of(n, 0);
    std::vector<std::size_t> lowlink(n, 0);
    std::vector<bool> visited(n, false);
    std::vector<bool> on_stack(n, false);
    std::stack<std::size_t> st;
    std::size_t next_index = 0;
    std::vector<std::vector<std::size_t>> sccs;
    std::vector<std::size_t> scc_of(n, 0);

    const auto strongconnect = [&](auto& self, std::size_t v) -> void {
        visited[v] = true;
        index_of[v] = next_index;
        lowlink[v] = next_index;
        next_index++;
        st.push(v);
        on_stack[v] = true;

        for (const std::size_t w : adj[v]) {
            if (!visited[w]) {
                self(self, w);
                lowlink[v] = std::min(lowlink[v], lowlink[w]);
            } else if (on_stack[w]) {
                lowlink[v] = std::min(lowlink[v], index_of[w]);
            }
        }

        if (lowlink[v] == index_of[v]) {
            std::vector<std::size_t> component;
            const std::size_t scc_id = sccs.size();
            while (true) {
                const std::size_t w = st.top();
                st.pop();
                on_stack[w] = false;
                scc_of[w] = scc_id;
                component.push_back(w);
                if (w == v) break;
            }
            sccs.push_back(std::move(component));
        }
    };

    for (std::size_t i = 0; i < n; ++i) {
        if (!visited[i]) strongconnect(strongconnect, i);
    }

    struct SccClosure {
        std::map<std::string, bool> effects;
        bool self_recursive = false;
        bool cross_tu_recursive = false;
        bool reaches_recursion = false;
        bool has_reachable_uncovered = false;
        bool has_reachable_unresolved = false;
        bool has_reachable_abi = false;
        bool has_incomplete_body_coverage = false;
        std::set<ProgramSymbol> boundary_sources;
    };

    std::vector<SccClosure> scc_closures(sccs.size());
    for (std::size_t scc_idx = 0; scc_idx < sccs.size(); ++scc_idx) {
        const auto& comp = sccs[scc_idx];
        auto& closure = scc_closures[scc_idx];

        std::set<std::string> comp_materials;
        bool has_self_edge = false;
        for (const std::size_t u : comp) {
            comp_materials.insert(nodes[u].id.material_id);
            if (std::binary_search(adj[u].begin(), adj[u].end(), u)) {
                has_self_edge = true;
            }
        }
        closure.self_recursive = (comp.size() > 1) || has_self_edge;
        closure.cross_tu_recursive = (comp.size() > 1 && comp_materials.size() > 1);
        closure.reaches_recursion = closure.self_recursive;

        for (const std::size_t u : comp) {
            const auto& node = nodes[u];
            merge_effect_map(closure.effects, node.direct_effects);
            if (node.local_recursive) closure.reaches_recursion = true;
            if (!node.uncovered_calls.empty()) closure.has_reachable_uncovered = true;
            if (node.has_direct_unresolved) closure.has_reachable_unresolved = true;
            if (node.has_direct_abi_boundary) closure.has_reachable_abi = true;
            if (node.has_incomplete_body_coverage) closure.has_incomplete_body_coverage = true;

            if (!node.uncovered_calls.empty() || node.has_direct_unresolved ||
                node.has_direct_abi_boundary || node.has_incomplete_body_coverage) {
                closure.boundary_sources.insert(node.id);
            }

            for (const std::size_t v : adj[u]) {
                const std::size_t target_scc = scc_of[v];
                if (target_scc == scc_idx) continue;
                const auto& child = scc_closures[target_scc];
                merge_effect_map(closure.effects, child.effects);
                if (child.reaches_recursion) closure.reaches_recursion = true;
                if (child.has_reachable_uncovered) closure.has_reachable_uncovered = true;
                if (child.has_reachable_unresolved) closure.has_reachable_unresolved = true;
                if (child.has_reachable_abi) closure.has_reachable_abi = true;
                if (child.has_incomplete_body_coverage) closure.has_incomplete_body_coverage = true;
                closure.boundary_sources.insert(child.boundary_sources.begin(), child.boundary_sources.end());
            }
        }

        for (const std::size_t u : comp) {
            auto& node = nodes[u];
            node.composed_effects = closure.effects;
            node.composed_recursive = node.local_recursive || closure.self_recursive;
            node.cross_tu_recursive = closure.cross_tu_recursive;
            node.reaches_recursion = closure.reaches_recursion;
            node.has_reachable_uncovered = closure.has_reachable_uncovered;
            node.has_reachable_unresolved = closure.has_reachable_unresolved;
            node.has_reachable_abi = closure.has_reachable_abi;
            node.has_incomplete_body_coverage = closure.has_incomplete_body_coverage;
            node.coverage_complete = !(closure.has_reachable_uncovered ||
                                       closure.has_reachable_unresolved ||
                                       closure.has_incomplete_body_coverage);
            node.reachable_boundary_sources = closure.boundary_sources;
        }
    }

    // Build deterministic output arrays.
    std::vector<std::size_t> program_order(parsed_programs.size());
    for (std::size_t i = 0; i < parsed_programs.size(); ++i) program_order[i] = i;
    std::sort(program_order.begin(), program_order.end(), [&](std::size_t a, std::size_t b) {
        return parsed_programs[a].material_id < parsed_programs[b].material_id;
    });

    bool all_programs_body_coverage_complete = true;
    bool all_original_nonlocal_have_boundary = true;
    std::size_t total_resolved_cross_tu = 0;

    Json programs_json = Json::array();
    for (const std::size_t idx : program_order) {
        const auto& prog = parsed_programs[idx];
        if (!prog.body_coverage_complete) all_programs_body_coverage_complete = false;
        if (!prog.all_nonlocal_calls_have_boundary) all_original_nonlocal_have_boundary = false;
        total_resolved_cross_tu += prog.resolved_cross_tu_call_count;

        Json p = Json::object();
        p["materialId"] = prog.material_id;
        p["provenance"] = prog.provenance;
        p["scope"] = prog.summary.at("scope");
        p["identity"] = prog.summary.at("identity");
        p["bodyCoverageComplete"] = prog.body_coverage_complete;
        p["allNonlocalCallsHaveBoundary"] = prog.all_nonlocal_calls_have_boundary;
        if (!prog.unavailable_definitions.is_null()) p["unavailableDefinitions"] = prog.unavailable_definitions;
        if (!prog.execution_device.is_null()) p["executionDevice"] = prog.execution_device;
        p["functionCount"] = prog.function_count;
        p["callCount"] = prog.call_count;
        p["resolvedCrossTuCallCount"] = prog.resolved_cross_tu_call_count;
        p["unresolvedCallCount"] = prog.unresolved_call_count;
        p["abiBoundaryCount"] = prog.abi_boundary_count;
        programs_json.push_back(std::move(p));
    }

    std::vector<std::size_t> node_order(nodes.size());
    for (std::size_t i = 0; i < nodes.size(); ++i) node_order[i] = i;
    std::sort(node_order.begin(), node_order.end(), [&](std::size_t a, std::size_t b) {
        return nodes[a].id < nodes[b].id;
    });

    std::size_t uncovered_fn_count = 0;
    std::size_t recursive_fn_count = 0;
    std::size_t cross_tu_recursive_fn_count = 0;

    Json functions_json = Json::array();
    for (const std::size_t idx : node_order) {
        const auto& node = nodes[idx];
        if (!node.uncovered_calls.empty()) uncovered_fn_count++;
        if (node.composed_recursive) recursive_fn_count++;
        if (node.cross_tu_recursive) cross_tu_recursive_fn_count++;

        Json fn = Json::object();
        fn["materialId"] = node.id.material_id;
        fn["symbol"] = node.id.symbol;
        if (!node.native_function.is_null()) fn["nativeFunction"] = node.native_function;
        fn["directEffects"] = effect_map_to_json(node.direct_effects);
        fn["effects"] = effect_map_to_json(node.composed_effects);
        fn["recursive"] = node.composed_recursive;
        fn["crossTuRecursive"] = node.cross_tu_recursive;
        fn["reachesRecursion"] = node.reaches_recursion;
        fn["uncoveredCalls"] = node.uncovered_calls;
        fn["hasReachableUncoveredCalls"] = node.has_reachable_uncovered;
        fn["hasReachableUnresolvedCalls"] = node.has_reachable_unresolved;
        fn["hasReachableAbiBoundaries"] = node.has_reachable_abi;
        fn["coverageComplete"] = node.coverage_complete;

        Json resolved_arr = Json::array();
        for (const auto& r : node.resolved_calls) resolved_arr.push_back(r);
        fn["resolvedCalls"] = std::move(resolved_arr);

        Json unresolved_arr = Json::array();
        for (const auto& u : node.unresolved_calls) unresolved_arr.push_back(u);
        fn["unresolvedCalls"] = std::move(unresolved_arr);

        Json abi_arr = Json::array();
        for (const auto& a : node.abi_boundaries) abi_arr.push_back(a);
        fn["abiBoundaries"] = std::move(abi_arr);

        Json boundary_sources_arr = Json::array();
        for (const auto& src : node.reachable_boundary_sources) {
            boundary_sources_arr.push_back(symbol_json(src));
        }
        fn["reachableBoundarySources"] = std::move(boundary_sources_arr);

        functions_json.push_back(std::move(fn));
    }

    Json link_edges_json = Json::array();
    for (const auto& [from_sym, entry] : link_map) {
        Json rec = Json::object();
        rec["from"] = symbol_json(entry.edge.from);
        rec["to"] = symbol_json(entry.edge.to);
        rec["usedByCalls"] = entry.used_by_calls;
        rec["targetDefined"] = entry.target_defined;
        if (!entry.edge.metadata.empty()) rec["metadata"] = entry.edge.metadata;
        link_edges_json.push_back(std::move(rec));
    }

    Json unresolved_json = Json::array();
    for (const auto& item : global_unresolved_calls) unresolved_json.push_back(item);

    Json abi_json = Json::array();
    for (const auto& item : global_abi_boundaries) abi_json.push_back(item);

    Json coverage_boundaries_json = Json::array();
    for (const auto& item : global_coverage_boundaries) coverage_boundaries_json.push_back(item);

    const bool has_unresolved_calls = !unresolved_json.empty();
    const bool has_uncovered_calls = uncovered_fn_count > 0;
    const bool has_abi_boundaries = !abi_json.empty();
    const bool has_recursion = recursive_fn_count > 0;

    const bool is_complete =
        all_programs_body_coverage_complete &&
        all_original_nonlocal_have_boundary &&
        !has_unresolved_calls &&
        !has_uncovered_calls &&
        coverage_boundaries_json.empty();

    Json coverage = Json::object();
    coverage["programCount"] = parsed_programs.size();
    coverage["functionCount"] = nodes.size();
    coverage["linkEdgeCount"] = link_map.size();
    coverage["resolvedCrossTuCallCount"] = total_resolved_cross_tu;
    coverage["unresolvedCallCount"] = unresolved_json.size();
    coverage["abiBoundaryCount"] = abi_json.size();
    coverage["uncoveredCallFunctionCount"] = uncovered_fn_count;
    coverage["recursiveFunctionCount"] = recursive_fn_count;
    coverage["crossTuRecursiveFunctionCount"] = cross_tu_recursive_fn_count;
    coverage["allProgramsBodyCoverageComplete"] = all_programs_body_coverage_complete;
    coverage["allOriginalNonlocalCallsHaveBoundary"] = all_original_nonlocal_have_boundary;
    coverage["allRemainingUnresolvedHaveBoundary"] = all_remaining_unresolved_have_boundary;
    coverage["hasUnresolvedCalls"] = has_unresolved_calls;
    coverage["hasUncoveredCalls"] = has_uncovered_calls;
    coverage["hasAbiBoundaries"] = has_abi_boundaries;
    coverage["hasRecursion"] = has_recursion;

    Json result = Json::object();
    result["format"] = "cx-analyzer-ctu-effects/1";
    result["status"] = is_complete ? "complete" : "partial-with-boundaries";
    result["scope"] = "cross-translation-unit-effect-closure";
    result["identity"] = "material-id-and-lowir-symbol-id";
    result["programs"] = std::move(programs_json);
    result["functions"] = std::move(functions_json);
    result["resolvedLinkEdges"] = std::move(link_edges_json);
    result["unresolvedCalls"] = std::move(unresolved_json);
    result["abiBoundaries"] = std::move(abi_json);
    result["coverageBoundaries"] = std::move(coverage_boundaries_json);
    result["coverage"] = std::move(coverage);
    return result;
}

Json compose_ctu_effects(
    const Json& programs,
    const Json& link_edges,
    const CtuEffectsLimits& limits) {
    const auto& programs_array = unwrap_programs_array(programs);
    if (programs_array.size() > limits.max_records) {
        throw Error("record_limit", "Program count exceeds the analyzer budget");
    }

    std::vector<ProgramEffectsInput> parsed_programs;
    parsed_programs.reserve(programs_array.size());
    for (const auto& item : programs_array) {
        parsed_programs.push_back(extract_program_input(item));
    }

    auto parsed_edges = parse_link_edges_json(link_edges, limits.max_records);
    return compose_ctu_effects(parsed_programs, parsed_edges, limits);
}

Json compose_ctu_effects(const Json& request) {
    if (!request.is_object()) {
        throw Error("invalid_effect_query", "CTU effects request must be a JSON object");
    }

    CtuEffectsLimits limits;
    if (request.contains("maxRecords")) {
        if (!detail::natural(request.at("maxRecords")) || request.at("maxRecords").get<std::uint64_t>() == 0) {
            throw Error("invalid_effect_query", "maxRecords must be a positive integer");
        }
        limits.max_records = request.at("maxRecords").get<std::size_t>();
    }

    if (request.contains("symbol") && !detail::natural(request.at("symbol"))) {
        throw Error("invalid_effect_query", "symbol must be a report-local LowIR symbol identifier");
    }

    const Json empty_array = Json::array();
    const Json& programs_value = request.contains("programs") ? request.at("programs") : empty_array;
    const Json& link_edges_value = request.contains("linkEdges")
        ? request.at("linkEdges")
        : (request.contains("linkResolutions") ? request.at("linkResolutions") : empty_array);

    Json result = compose_ctu_effects(programs_value, link_edges_value, limits);
    if (request.contains("snapshot")) {
        result["snapshot"] = request.at("snapshot");
    }

    const auto filter_material = detail::text(request, "materialId");
    const bool has_symbol_filter = request.contains("symbol");
    const std::uint64_t filter_symbol = has_symbol_filter ? request.at("symbol").get<std::uint64_t>() : 0;

    if (!filter_material.empty() || has_symbol_filter) {
        Json filtered = Json::array();
        for (const auto& fn : result.at("functions")) {
            if (!filter_material.empty() && fn.at("materialId") != filter_material) continue;
            if (has_symbol_filter && fn.at("symbol").get<std::uint64_t>() != filter_symbol) continue;
            filtered.push_back(fn);
        }
        result["functions"] = std::move(filtered);
        if (result.at("functions").empty()) {
            result["status"] = "unknown";
        }
    }

    return result;
}

std::optional<Json> find_ctu_function(
    const Json& composed_effects,
    const std::string& material_id,
    std::uint64_t symbol) {
    if (!composed_effects.is_object() ||
        !composed_effects.contains("functions") ||
        !composed_effects.at("functions").is_array()) {
        return std::nullopt;
    }
    for (const auto& fn : composed_effects.at("functions")) {
        if (!fn.is_object()) continue;
        if (detail::text(fn, "materialId") == material_id &&
            fn.contains("symbol") && detail::natural(fn.at("symbol")) &&
            fn.at("symbol").get<std::uint64_t>() == symbol) {
            return std::optional<Json>(std::in_place, fn);
        }
    }
    return std::nullopt;
}

} // namespace cx::analyzer
