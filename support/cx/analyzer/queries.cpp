// SPDX-License-Identifier: Apache-2.0
#include "context.hpp"
#include "detail.hpp"
#include "type_graph.hpp"
#include "callable_signature.hpp"
#include "type_decomposition.hpp"
#include "call_graph_query.hpp"
#include "call_path_query.hpp"
#include "ctu_effects.hpp"
#include "coff_ctu_links.hpp"
#include "atomic_observations.hpp"
#include "ownership_query.hpp"
#include "explain_reason.hpp"
#include "lowir_range_query.hpp"
#include "memory_region_query.hpp"
#include "type_context_query.hpp"
#include "lifetime_timeline.hpp"
#include "exception_flow_query.hpp"
#include "semantic_entities.hpp"
#include "dependency_invalidation.hpp"
#include "diagnostic_related_paths.hpp"
#include "constraint_query.hpp"
#include "return_origin_query.hpp"
#include "atomic_candidates_query.hpp"
#include "lock_order_query.hpp"
#include "cleanup_exit_query.hpp"
#include "direct_call_constant_query.hpp"
#include "phi_edge_query.hpp"
#include "direct_return_alias_query.hpp"
#include "unwind_call_query.hpp"
#include "call_effect_coverage_query.hpp"
#include "phi_incoming_constants_query.hpp"
#include <algorithm>
#include <map>
#include <queue>
#include <set>
namespace cx::analyzer {
Json Context::query(const Json& request) const {
    if (!request.is_object()) throw Error("invalid_query", "Analyzer query must be an object");
    if (request.contains("snapshot") && request.at("snapshot") != snapshot_) return {{"snapshot", snapshot_}, {"status", "stale"}, {"observations", Json::array()}};
    const auto kind = detail::text(request, "kind");
    if (kind == "path") return path_query(request);
    if (kind == "diagnosticPaths") return project_related_paths(analyze(),{limits_.path_nodes,64});
    if (kind == "dependencyInvalidation") {
        for(const char* field:{"nodes","edges","updates"})
            if(!request.contains(field)||!request.at(field).is_array())
                throw Error("invalid_dependency_query","Expected explicit nodes, edges and updates arrays");
        auto identify=[](const Json& row) -> DependencyId {
            const auto type=row.at("kind").get<std::string>();
            const auto id=row.at("id").get<std::string>();
            if(type=="document")return {DependencyKind::document,id};
            if(type=="translation")return {DependencyKind::translation,id};
            if(type=="material")return {DependencyKind::material,id};
            throw Error("invalid_dependency_kind","Expected document, translation or material identity");
        };
        std::vector<DependencyNode> nodes;std::vector<DependencyEdge> edges;std::vector<DependencyNode> updates;
        for(const auto& row:request.at("nodes"))nodes.push_back({identify(row),row.at("version").get<std::int64_t>()});
        for(const auto& row:request.at("edges"))edges.push_back({identify(row.at("dependent")),identify(row.at("prerequisite"))});
        for(const auto& row:request.at("updates"))updates.push_back({identify(row),row.at("version").get<std::int64_t>()});
        DependencyInvalidation graph(nodes,edges);
        auto result=graph.update_versions(updates,{limits_.path_nodes,limits_.path_nodes});
        const auto describe=[](const DependencyId& id) {return Json{{"kind",id.kind==DependencyKind::document?"document":id.kind==DependencyKind::translation?"translation":"material"},{"id",id.id}};};
        Json affected=Json::array();
        for(const auto& item:result.affected) {Json path=Json::array();for(const auto& id:item.reason_path)path.push_back(describe(id));affected.push_back({{"identity",describe(item.id)},{"reasonPath",std::move(path)}});}
        return {{"snapshot",snapshot_},{"status",result.truncated?"partial":"available"},{"affected",std::move(affected)},{"truncated",result.truncated}};
    }
    if (kind == "effects") return effects_query(request);
    if (kind == "typeGraph" || kind == "callableSignature" || kind == "typeDecomposition" || kind == "typeShapes" || kind == "callGraph" || kind == "callPath" || kind == "atomics" ||
        kind == "ranges" || kind == "memoryRegions" || kind == "typeContext" || kind == "lifetimeTimeline" || kind == "exceptionFlow" || kind == "entities" || kind == "constraintContext" || kind == "returnOrigins" || kind == "atomicCandidates" || kind == "lockOrder" || kind == "cleanupExits" || kind == "directCallConstants" || kind == "phiEdgeRanges" || kind == "directReturnAliases" || kind == "unwindCalls" || kind == "callEffectCoverage" || kind == "phiIncomingConstants")
        return compiler_material_query(request, kind);
    if (kind == "ownership") return ownership_query(analyze(),request);
    if (kind == "explain") return explain_reason(analyze(),request);
    if (kind == "coffCtuLinks") {
        auto result=compose_coff_ctu_links(request);
        result["snapshot"]=snapshot_;
        return result;
    }
    if (kind == "ctuEffects") {
        const bool native=request.contains("coffLinks");
        if(native==request.contains("linkEdges"))
            throw Error("invalid_ctu_query","ctuEffects requires either explicit linkEdges or coffLinks");
        auto input=request;
        Json native_links;
        if(native) {
            native_links=compose_coff_ctu_links(request.at("coffLinks"));
            input["linkEdges"]=native_links.at("linkEdges");
        } else if(!input.at("linkEdges").is_array()) {
            throw Error("invalid_ctu_query","linkEdges must be an array");
        }
        input["programs"]=effects_query(Json::object()).at("programs");
        input["snapshot"]=snapshot_;
        auto result=compose_ctu_effects(input);
        if(native) result["nativeLinkCoverage"]=std::move(native_links);
        return result;
    }
    if (!kind.empty() && kind != "type" && kind != "call" && kind != "constraint") throw Error("unsupported_query", "Use type, call, constraint, path, effects, typeGraph, typeShapes, callGraph, callPath, ctuEffects, coffCtuLinks, atomics, ownership or explain");
    const auto source = detail::source(detail::text(request, "source"), directory_);
    const auto found = documents_.find(source);
    Json result{{"format", "cx-analyzer-query/1"}, {"snapshot", snapshot_}, {"status", "unknown"}, {"source", source}, {"observations", Json::array()}};
    if (found == documents_.end()) { result["reason"] = "No explicit owned source binding"; return result; }
    if (request.contains("version") && request.at("version") != found->second.version) { result["status"] = "stale"; return result; }
    std::optional<std::size_t> offset;
    if (request.contains("offset") && detail::natural(request.at("offset")) && request.at("offset").get<std::uint64_t>() <= found->second.text.size()) offset = request.at("offset").get<std::size_t>();
    else if (request.contains("line") && request.contains("column")) offset = detail::byte_point(found->second.text, request);
    if (!offset || (*offset < found->second.text.size() && (static_cast<unsigned char>(found->second.text[*offset]) & 0xc0) == 0x80)) throw Error("invalid_query_point", "Query requires an exact byte offset or 1-based byte line/column");
    result["offset"] = *offset; result["version"] = found->second.version;
    const auto material = detail::text(request, "materialId");
    for (const auto& observation : observations_) {
        if (observation.at("source") != source) continue;
        if (!material.empty() && observation.at("provenance").at("materialId") != material) continue;
        const auto begin = observation.at("offset").get<std::size_t>(), length = observation.at("length").get<std::size_t>();
        if (length ? *offset < begin || *offset - begin >= length : *offset != begin) continue;
        if (kind == "call" && !observation.contains("callContext")) continue;
        if (kind == "constraint" && !observation.contains("constraintContext")) continue;
        if ((kind.empty() || kind == "type") && observation.at("computed").is_null() && observation.at("declared").is_null() && observation.at("expected").is_null()) continue;
        result["observations"].push_back(observation);
    }
    if (!result.at("observations").empty()) result["status"] = result.at("observations").size() == 1 ? "available" : "multiple-observations";
    result["typeCompatibilityInferred"] = false;
    return result;
}
Json Context::compiler_material_query(const Json& request,const std::string& kind) const {
    const auto requested=detail::text(request,"materialId");
    const Json* selected=nullptr;
    std::string identity;
    Json candidates=Json::array();
    for(const auto& [id,report]:raw_reports_) {
        if(!requested.empty() && requested!=id) continue;
        const bool semantic=detail::text(report,"format")=="cxc.editor-facts.v1";
        const bool lowir=detail::text(report,"factsSchema")=="cxc.lowir-facts.v1";
        if((kind=="typeGraph" || kind=="callableSignature" || kind=="typeDecomposition" || kind=="typeShapes" || kind=="typeContext" || kind=="entities" || kind=="constraintContext") ? !semantic : !lowir) continue;
        candidates.push_back(id);
        selected=&report; identity=id;
    }
    if(candidates.size()!=1)
        return {{"snapshot",snapshot_},{"status",candidates.empty()?"unknown":"ambiguous-material"},
            {"candidateMaterials",std::move(candidates)}};
    Json result;
    if(kind=="typeGraph" || kind=="callableSignature" || kind=="typeDecomposition") {
        if(!request.contains("typeId") || !detail::natural(request.at("typeId")))
            throw Error("invalid_type_graph_query","typeGraph requires a report-local typeId");
        const auto max_nodes=request.value("maxNodes",limits_.path_nodes);
        result=type_graph(*selected,request.at("typeId"),std::min(max_nodes,limits_.path_nodes));
        if(kind=="callableSignature" || kind=="typeDecomposition") {
            Json rows=Json::array();
            for(const auto& node:result.at("nodes"))rows.push_back(node.at("record"));
            auto signature=kind=="callableSignature"
                ? callable_signature(request.at("typeId"),rows,result.at("truncated").get<bool>())
                : type_decomposition(request.at("typeId"),rows,result.at("truncated").get<bool>());
            signature["unit"]=result.at("unit");
            result=std::move(signature);
        }
    } else if(kind=="typeShapes") {
        if(!selected->contains("typeShapeQueries") || !selected->at("typeShapeQueries").is_object())
            result={{"status","unavailable"},{"rows",Json::array()}};
        else {
            result=selected->at("typeShapeQueries");
            Json rows=Json::array();
            if(result.contains("rows") && result.at("rows").is_array())
                for(const auto& row:result.at("rows")) {
                    if(request.contains("sourceTypeId") && row.value("sourceTypeId",Json{})!=request.at("sourceTypeId")) continue;
                    if(request.contains("targetTypeId") && row.value("targetTypeId",Json{})!=request.at("targetTypeId")) continue;
                    if(rows.size()>=limits_.records)break;
                    rows.push_back(row);
                }
            result["rows"]=std::move(rows);
        }
    } else {
        auto query=request;
        query.erase("materialId");
        if(kind=="callGraph")result=call_graph_query(*selected,query);
        else if(kind=="callPath") {
            const auto maximum=std::min<std::size_t>(limits_.path_nodes,4096);
            if(!maximum)throw Error("invalid_call_path_query","No call path query budget available");
            if(!query.contains("maxNodes"))query["maxNodes"]=maximum;
            else if(detail::natural(query.at("maxNodes")))query["maxNodes"]=std::min<std::uint64_t>(query.at("maxNodes").get<std::uint64_t>(),maximum);
            result=call_path_query(*selected,query);
        }
        else if(kind=="atomics")result=atomic_observations(*selected,query);
        else if(kind=="ranges")result=lowir_range_query(*selected,query,limits_.records);
        else if(kind=="memoryRegions")result=memory_region_query(*selected,query);
        else if(kind=="typeContext")result=type_context_query(*selected,query,limits_.path_nodes);
        else if(kind=="lifetimeTimeline") {
            Json filters=Json::object();
            for(const char* key:{"function","slot","temp"})if(query.contains(key))filters[key]=query.at(key);
            if(query.contains("symbol"))filters["function"]=query.at("symbol");
            result=lifetime_timeline_query(*selected,filters);
        }
        else if(kind=="exceptionFlow")result=exception_flow_query(*selected,query,std::min<std::size_t>(limits_.records,256));
        else if(kind=="constraintContext") {
            // Bind every returned constraint/candidate/type to the selected
            // snapshot material, not just the outer result envelope.
            query["materialId"]=identity;
            result=constraint_query(*selected,query,limits_.records);
        }
        else if(kind=="returnOrigins")result=return_origin_query(*selected,query,{limits_.path_nodes,limits_.records});
        else if(kind=="atomicCandidates")result=atomic_candidates_query(*selected,query);
        else if(kind=="lockOrder")result=lock_order_query(*selected,query);
        else if(kind=="cleanupExits")result=cleanup_exit_query(*selected,query);
        else if(kind=="directCallConstants")result=direct_call_constant_query(*selected,query,{limits_.records});
        else if(kind=="phiEdgeRanges")result=phi_edge_query(*selected,query,limits_.records);
        else if(kind=="directReturnAliases")result=direct_return_alias_query(*selected,query,{limits_.path_nodes,limits_.records});
        else if(kind=="unwindCalls")result=unwind_call_query(*selected,query);
        else if(kind=="callEffectCoverage") {
            query.erase("kind"); query.erase("snapshot");
            result=call_effect_coverage_query(*selected,query,limits_.records);
        }
        else if(kind=="phiIncomingConstants")result=phi_incoming_constants_query(*selected,query,limits_.records);
        else if(kind=="entities") {
            if(query.contains("entityId"))result=semantic_entities_by_id(*selected,query.at("entityId"));
            else if(query.contains("name"))result=semantic_entities_by_name(*selected,query.at("name").get<std::string>());
            else throw Error("entity_selector_required","Query requires a report-local entityId or exact name");
        }
    }
    result["materialId"]=identity;
    result["snapshot"]=snapshot_;
    return result;
}
Json Context::effects_query(const Json& request) const {
    Json result{{"format","cx-analyzer-effects-query/1"},{"snapshot",snapshot_},{"status","unknown"},
        {"scope","program-local-direct-definitions"},{"programs",Json::array()}};
    if(request.contains("symbol") && !detail::natural(request.at("symbol")))
        throw Error("invalid_effect_query","symbol must be a report-local LowIR symbol identifier");
    const auto material=detail::text(request,"materialId");
    const auto name=detail::text(request,"function");
    for(const auto& stored:effect_materials_) {
        if(!material.empty() && stored.at("materialId")!=material) continue;
        const auto& summary=stored.at("summary");
        const auto& names=stored.at("functionNames");
        Json matched=Json::array();
        for(auto row:summary.at("functions")) {
            if(!row.is_object() || !row.contains("symbol") || !detail::natural(row.at("symbol"))) continue;
            if(request.contains("symbol") && row.at("symbol")!=request.at("symbol")) continue;
            const auto identity=row.at("symbol").dump();
            if(names.contains(identity)) {
                row["nativeFunction"]=names.at(identity);
            }
            if(!name.empty() && (!row.contains("nativeFunction") || detail::text(row.at("nativeFunction"),"name")!=name)) continue;
            matched.push_back(std::move(row));
        }
        if(matched.empty())continue;
        auto program=summary;
        program["functions"]=std::move(matched);
        program["materialId"]=stored.at("materialId");
        program["provenance"]=stored.at("provenance");
        result["programs"].push_back(std::move(program));
    }
    if(!result.at("programs").empty()) result["status"]="reported-subset";
    return result;
}
Json Context::path_query(const Json& request) const {
    if (!request.contains("toBlock") || !detail::natural(request.at("toBlock"))) throw Error("invalid_path_query", "Path query requires an original LowIR toBlock id");
    const auto target = request.at("toBlock").get<std::uint64_t>();
    Json result{{"format", "cx-analyzer-path-query/1"}, {"snapshot", snapshot_}, {"status", "unknown"}, {"paths", Json::array()}, {"concreteExecutionPath", false}};
    const auto name = detail::text(request, "function"), material = detail::text(request, "materialId");
    for (const auto& stored : functions_) {
        const auto& function = stored.at("function");
        if ((!name.empty() && detail::text(function, "name") != name) || (!material.empty() && stored.at("materialId") != material)) continue;
        Json path{{"status", "unknown"}, {"function", function.value("name", Json{})}, {"provenance", stored.at("provenance")}, {"toBlock", target},
            {"blocks", Json::array()}, {"steps", Json::array()}, {"feasibility", "reported-cfg-overapproximation"}, {"concreteExecutionPath", false}};
        const auto finish = [&] { result["paths"].push_back(path); };
        if (!function.contains("feasibleCfg") || !function.at("feasibleCfg").is_object()) { path["reason"] = "No feasible CFG facts"; finish(); continue; }
        const auto& cfg = function.at("feasibleCfg");
        if (detail::text(cfg, "status") != "computed" || (cfg.contains("completed") && cfg.at("completed") != true) || !cfg.contains("blockIds") || !cfg.at("blockIds").is_array() ||
            !cfg.contains("reachable") || !cfg.at("reachable").is_array() || cfg.at("blockIds").size() != cfg.at("reachable").size() || cfg.at("blockIds").size() > limits_.path_nodes ||
            !cfg.contains("edges") || !cfg.at("edges").is_array() || cfg.at("edges").size() > limits_.records) { path["reason"] = "The reported CFG is unavailable or exceeds this query's bounded subset"; finish(); continue; }
        std::map<std::uint64_t, std::size_t> ids;
        bool complete = true;
        for (std::size_t i = 0; i < cfg.at("blockIds").size(); ++i) {
            const auto& id = cfg.at("blockIds").at(i);
            if (!detail::natural(id) || !ids.emplace(id.get<std::uint64_t>(), i).second) { complete = false; break; }
        }
        std::optional<std::uint64_t> entry;
        if (request.contains("fromBlock") && detail::natural(request.at("fromBlock"))) entry = request.at("fromBlock").get<std::uint64_t>();
        else if (function.contains("cfg") && function.at("cfg").is_object() && function.at("cfg").contains("entry") && detail::natural(function.at("cfg").at("entry")) &&
            function.at("cfg").contains("blockIds") && function.at("cfg").at("blockIds").is_array()) {
            const auto dense = function.at("cfg").at("entry").get<std::uint64_t>();
            if (dense < function.at("cfg").at("blockIds").size() && detail::natural(function.at("cfg").at("blockIds").at(dense))) entry = function.at("cfg").at("blockIds").at(dense).get<std::uint64_t>();
        }
        if (!complete || !entry || !ids.contains(*entry) || !ids.contains(target)) { path["reason"] = "Original block identities or entry are unavailable"; finish(); continue; }
        path["fromBlock"] = *entry;
        std::map<std::uint64_t, std::vector<Json>> outgoing;
        Json eliminated = Json::array();
        for (const auto& edge : cfg.at("edges")) {
            if (!edge.is_object() || !edge.contains("from") || !detail::natural(edge.at("from")) || !edge.contains("to") || !detail::natural(edge.at("to")) ||
                !edge.contains("eliminated") || !edge.at("eliminated").is_boolean()) { complete = false; continue; }
            const auto from = edge.at("from").get<std::uint64_t>(), to = edge.at("to").get<std::uint64_t>();
            if (!ids.contains(from) || !ids.contains(to)) { complete = false; continue; }
            if (edge.at("eliminated") == true) eliminated.push_back(edge); else outgoing[from].push_back(edge);
        }
        std::queue<std::uint64_t> queue; std::set<std::uint64_t> visited{*entry}; std::map<std::uint64_t, Json> previous;
        queue.push(*entry);
        while (!queue.empty() && !visited.contains(target)) {
            const auto from = queue.front(); queue.pop();
            for (const auto& edge : outgoing[from]) { const auto to = edge.at("to").get<std::uint64_t>(); if (visited.insert(to).second) { previous[to] = edge; queue.push(to); } }
        }
        if (visited.contains(target)) {
            std::vector<std::uint64_t> blocks{target}; std::vector<Json> steps;
            for (auto at = target; at != *entry;) { const auto& edge = previous.at(at); steps.push_back(edge); at = edge.at("from").get<std::uint64_t>(); blocks.push_back(at); }
            std::reverse(blocks.begin(), blocks.end()); std::reverse(steps.begin(), steps.end());
            path["blocks"] = blocks; path["steps"] = steps; path["status"] = "retained-path-in-reported-cfg";
            path["reason"] = "These explicit edges were not disproven by the reported constant-propagation facts; this is not a concrete execution proof";
        } else {
            path["status"] = complete ? "no-retained-path-in-reported-cfg" : "unknown";
            path["reason"] = complete ? "No retained edge path connects the requested original blocks" : "Incomplete edge records cannot establish absence of a path";
        }
        path["reportedReachable"] = cfg.at("reachable").at(ids.at(target)); path["eliminatedEdges"] = eliminated;
        finish();
    }
    if (!result.at("paths").empty()) result["status"] = "reported-subset";
    return result;
}
}
