// SPDX-License-Identifier: Apache-2.0
#include "catalog_transitive.hpp"

#include <algorithm>
#include <cctype>
#include <map>
#include <set>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

namespace cx::upstream_native {
namespace {

std::string field(const Json &v, const char *key) {
    if (!v.is_object()) return {};
    const auto it = v.find(key);
    return it != v.end() && it->is_string() ? it->get<std::string>() : std::string{};
}

struct Node {
    std::size_t catalog;
    Json record;
    std::string id, provider, registry, name;
};
struct Dep {
    std::string name, provider, registry, version, role;
    bool unresolved = true;
    Json raw;
};

bool unresolved_flag(const Json &d) {
    if (d.contains("unresolved") && d["unresolved"].is_boolean()) return d["unresolved"].get<bool>();
    if (d.contains("resolved") && d["resolved"].is_boolean()) return !d["resolved"].get<bool>();
    if (!field(d, "targetId").empty() || !field(d, "resolvedId").empty()) return false;
    return true;
}

void collect(const Json &v, const std::string &role, std::vector<Dep> &out) {
    if (v.is_array()) {
        for (const auto &x : v) collect(x, role, out);
    } else if (v.is_object()) {
        const std::string n = !field(v, "name").empty() ? field(v, "name") :
                              (!field(v, "package").empty() ? field(v, "package") : field(v, "target"));
        if (!n.empty()) {
            Dep d; d.name=n; d.provider=field(v,"provider"); d.registry=field(v,"registry");
            d.version=field(v,"versionExpression"); if (d.version.empty()) d.version=field(v,"version");
            d.role=field(v,"role"); if (d.role.empty()) d.role=role;
            d.unresolved=unresolved_flag(v); d.raw=v; out.push_back(std::move(d));
        } else {
            for (auto it=v.begin(); it!=v.end(); ++it) collect(it.value(), it.key(), out);
        }
    } else if (v.is_string()) {
        Dep d; d.name=v.get<std::string>(); d.role=role; d.raw=v; out.push_back(std::move(d));
    }
}

Json identity(const Node &n) {
    Json out=n.record.value("identity", Json::object());
    if (!out.is_object()) out=Json::object();
    return out;
}

} // namespace

Json explore_catalog_transitive(const std::vector<Catalog> &catalogs, const TransitiveQuery &q) {
    if (q.direction != "dependencies" && q.direction != "dependents")
        fail("invalid_direction", "transitive direction must be dependencies or dependents");
    if (q.id.empty() || q.provider.empty())
        fail("missing_selector", "transitive exploration requires native record id and provider");
    std::vector<Node> nodes;
    for (std::size_t ci=0; ci<catalogs.size(); ++ci) if (catalogs[ci].records.is_array())
        for (const auto &r: catalogs[ci].records) if (r.is_object()) {
            Json ident=r.value("identity",Json::object());
            Node n{ci,r,field(r,"id"),field(ident,"provider"),field(ident,"registry"),field(ident,"name")};
            if (n.provider.empty() && r.contains("package")) n.provider=field(r["package"],"provider");
            if (n.registry.empty() && r.contains("package")) n.registry=field(r["package"],"registry");
            if (n.name.empty() && r.contains("package")) n.name=field(r["package"],"name");
            nodes.push_back(std::move(n));
        }
    auto key=[](const Node &n){return std::to_string(n.catalog)+":"+n.id;};
    std::vector<std::size_t> roots;
    for (std::size_t i=0;i<nodes.size();++i)
        if(nodes[i].id==q.id && nodes[i].provider==q.provider && (q.registry.empty()||nodes[i].registry==q.registry)) roots.push_back(i);
    if (roots.size()!=1) fail(roots.empty()?"record_not_found":"ambiguous_record", "native record selector must identify exactly one supplied record");

    Json result=Json::object(), paths=Json::array(), edges=Json::array(), unresolved=Json::array(), ambiguous=Json::array();
    std::vector<std::size_t> frontier=roots; std::map<std::size_t,std::vector<std::size_t>> node_paths;
    bool node_limit_reached=false;
    node_paths[roots[0]]={roots[0]}; std::set<std::size_t> visited{roots[0]};
    for(std::size_t depth=0; depth<q.max_depth && !frontier.empty() && visited.size()<q.max_nodes; ++depth) {
        std::vector<std::size_t> next;
        for(auto from:frontier) {
            const Node &src=nodes[from];
            struct Relation { Dep declaration; std::vector<std::size_t> matches; bool ambiguous_target=false; std::size_t dependent=0; };
            std::vector<Relation> relations;
            const auto targets=[&](const Node& owner,const Dep& declaration) {
                std::vector<std::size_t> matches;
                for(std::size_t j=0;j<nodes.size();++j) if(nodes[j].name==declaration.name &&
                    (declaration.provider.empty()?nodes[j].provider==owner.provider:nodes[j].provider==declaration.provider) &&
                    (declaration.registry.empty()?nodes[j].registry==owner.registry:nodes[j].registry==declaration.registry)) matches.push_back(j);
                return matches;
            };
            if(q.direction=="dependencies") {
                std::vector<Dep> deps;
                if(src.record.contains("package") && src.record["package"].is_object() && src.record["package"].contains("dependencies")) collect(src.record["package"]["dependencies"],"",deps);
                for(const auto& declaration:deps) relations.push_back({declaration,targets(src,declaration)});
            } else {
                // A leaf can have dependents despite having no own declarations.
                // Follow incoming declarations from their real provider/registry
                // scope; an ambiguous target stays an observation, not a choice.
                for(std::size_t j=0;j<nodes.size();++j) {
                    const auto& owner=nodes[j];
                    if(!owner.record.contains("package") || !owner.record["package"].is_object() || !owner.record["package"].contains("dependencies")) continue;
                    std::vector<Dep> incoming; collect(owner.record["package"]["dependencies"],"",incoming);
                    for(const auto& declaration:incoming) {
                        auto matches=targets(owner,declaration);
                        bool names_current=false; for(auto candidate:matches) if(candidate==from) names_current=true;
                        if(!names_current) continue;
                        const bool ambiguous=matches.size()!=1;
                        relations.push_back({declaration,ambiguous?std::move(matches):std::vector<std::size_t>{j},ambiguous,j});
                    }
                }
            }
            for(const auto &relation:relations) {
                const auto& d=relation.declaration;
                const auto& matches=relation.matches;
                Json edge={{"fromId",src.id},{"fromCatalogIndex",src.catalog},{"dependency",d.raw}};
                if(relation.ambiguous_target) {
                    edge["dependentId"]=nodes[relation.dependent].id;
                    edge["dependentCatalogIndex"]=nodes[relation.dependent].catalog;
                }
                if(matches.size()!=1) { edge["status"]=matches.empty()?"unresolved":"ambiguous"; edge["candidateIds"]=Json::array(); for(auto m:matches) edge["candidateIds"].push_back(Json{{"catalogIndex",nodes[m].catalog},{"id",nodes[m].id}}); edges.push_back(edge); (matches.empty()?unresolved:ambiguous).push_back(edge); continue; }
                auto to=matches[0]; edge["status"]="resolved"; edge["toId"]=nodes[to].id; edge["toCatalogIndex"]=nodes[to].catalog; edges.push_back(edge);
                if(!visited.contains(to)) {
                    if(visited.size()>=q.max_nodes) { node_limit_reached=true; continue; }
                    visited.insert(to); auto p=node_paths[from]; p.push_back(to); node_paths[to]=p; next.push_back(to);
                }
            }
        }
        frontier=std::move(next);
    }
    for(const auto &entry:node_paths) { Json p=Json::array(); for(auto i:entry.second) p.push_back(Json{{"catalogIndex",nodes[i].catalog},{"id",nodes[i].id},{"identity",identity(nodes[i])}}); paths.push_back(std::move(p)); }
    result["format"]="cx-native-catalog-transitive/1"; result["direction"]=q.direction; result["root"]={{"catalogIndex",nodes[roots[0]].catalog},{"id",nodes[roots[0]].id}};
    result["paths"]=std::move(paths); result["edges"]=std::move(edges); result["unresolved"]=std::move(unresolved); result["ambiguous"]=std::move(ambiguous);
    result["nodeBudget"]={{"maxDepth",q.max_depth},{"maxNodes",q.max_nodes},{"visited",visited.size()},{"truncated",node_limit_reached || !frontier.empty()}}; result["consumptionAllowed"]=false; return result;
}
} // namespace cx::upstream_native
