// SPDX-License-Identifier: Apache-2.0
#include "msvc_module_partitions.hpp"

#include <algorithm>
#include <cctype>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace cx::msvc {
namespace {

struct Unit {
    std::size_t index = 0;
    std::string source;
    std::string module;
    std::string partition;
    bool has_partition = false;
    bool exported = false;
    std::string logical;
    std::vector<std::string> imports;
    std::string ifc;
};

std::string safe_component(const std::string& value) {
    static constexpr char hex[] = "0123456789ABCDEF";
    std::string out;
    for (unsigned char c : value) {
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
            (c >= '0' && c <= '9') || c == '_') {
            out.push_back(static_cast<char>(c));
        } else {
            out += "_x";
            out.push_back(hex[c >> 4]);
            out.push_back(hex[c & 15]);
            out.push_back('_');
        }
    }
    return out.empty() ? "empty" : out;
}

void diagnostic(Json& out, const char* code, const std::string& message,
                std::size_t index, const char* severity = "error") {
    out.push_back(Json{{"severity", severity}, {"code", code},
                       {"message", message}, {"moduleIndex", index}});
}

bool has_string(const Json& value, const char* key) {
    return value.is_object() && value.contains(key) && value[key].is_string();
}

std::string logical_name(const Unit& unit) {
    return unit.module + (unit.has_partition ? ":" + unit.partition : "");
}

} // namespace

Json module_partition_plan(const Json& modules, const string& configuration) {
    Json result{{"units", Json::array()}, {"diagnostics", Json::array()},
                {"configuration", configuration}};
    if (!modules.is_array()) {
        diagnostic(result["diagnostics"], "invalid_module_graph",
                   "normalized modules must be an array", 0);
        return result;
    }

    const std::string config = safe_component(configuration);
    std::vector<Unit> units;
    units.reserve(modules.size());
    for (std::size_t i = 0; i < modules.size(); ++i) {
        const auto& row = modules[i];
        if (!has_string(row, "module")) {
            diagnostic(result["diagnostics"], "invalid_module_declaration",
                       "module declaration requires a string module name", i);
            continue;
        }
        if (!row.contains("interface") || !row["interface"].is_boolean()) {
            diagnostic(result["diagnostics"], "invalid_module_declaration",
                       "module declaration requires a boolean interface field", i);
            continue;
        }
        if (row.contains("partition") && !row["partition"].is_null() &&
            !row["partition"].is_string()) {
            diagnostic(result["diagnostics"], "unsupported_partition_shape",
                       "partition must be a string or null", i);
            continue;
        }

        Unit unit;
        unit.index = i;
        unit.source = has_string(row, "source") ? row["source"].get<std::string>() : "";
        unit.module = row["module"].get<std::string>();
        unit.exported = row["interface"].get<bool>();
        unit.has_partition = row.contains("partition") && !row["partition"].is_null();
        if (unit.has_partition) unit.partition = row["partition"].get<std::string>();
        if (unit.module.empty() || (unit.has_partition && unit.partition.empty())) {
            diagnostic(result["diagnostics"], "invalid_module_declaration",
                       "module and partition names must not be empty", i);
            continue;
        }
        unit.logical = logical_name(unit);
        if (row.contains("imports")) {
            if (!row["imports"].is_array()) {
                diagnostic(result["diagnostics"], "unsupported_import_shape",
                           "imports must be an array", i);
            } else {
                for (const auto& imp : row["imports"]) {
                    if (!has_string(imp, "resolved")) {
                        diagnostic(result["diagnostics"], "unsupported_import_shape",
                                   "named import requires a string resolved name", i);
                        continue;
                    }
                    unit.imports.push_back(imp["resolved"].get<std::string>());
                }
            }
        }
        units.push_back(std::move(unit));
    }

    // A primary interface and every partition interface are providers. A
    // non-exported partition is an implementation partition: it is also
    // compiled to an IFC so units in that module can import it, but is not a
    // valid provider for imports from another primary module.
    std::map<std::string, std::vector<std::size_t>> providers;
    for (std::size_t i = 0; i < units.size(); ++i) {
        const auto& u = units[i];
        if (u.exported || u.has_partition) providers[u.logical].push_back(i);
    }
    for (const auto& entry : providers) {
        if (entry.second.size() > 1) {
            for (auto i : entry.second)
                diagnostic(result["diagnostics"], "duplicate_module_provider",
                           "multiple declarations provide module '" + entry.first + "'", units[i].index);
        }
    }

    for (auto& u : units) {
        // Ordinary implementation units do not produce an IFC. Partition
        // implementation units do, since imports may name the partition.
        const bool produces_ifc = u.exported || u.has_partition;
        if (produces_ifc) {
            u.ifc = "ifc/" + config + "/" + safe_component(u.logical) + ".ifc";
        }
    }

    // Topological order among IFC-producing units. Imports outside the graph
    // and implementation-partition imports from another primary module are
    // explicit errors. Cycles are diagnosed and the affected nodes remain
    // absent from the ordered output.
    std::vector<std::vector<std::size_t>> edges(units.size());
    std::vector<int> indegree(units.size(), 0);
    for (std::size_t i = 0; i < units.size(); ++i) {
        auto& consumer = units[i];
        for (const auto& imported : consumer.imports) {
            auto found = providers.find(imported);
            if (found == providers.end()) {
                diagnostic(result["diagnostics"], "missing_module_provider",
                           "no provider found for imported module '" + imported + "'", consumer.index);
                continue;
            }
            if (found->second.size() != 1) continue;
            auto provider = found->second.front();
            const auto& p = units[provider];
            if (p.has_partition && !p.exported && p.module != consumer.module) {
                diagnostic(result["diagnostics"], "unsupported_implementation_partition_import",
                           "implementation partition '" + imported + "' cannot be imported by another primary module", consumer.index);
                continue;
            }
            if (provider == i) {
                diagnostic(result["diagnostics"], "module_self_import",
                           "module declaration imports itself", consumer.index);
                continue;
            }
            if (!consumer.ifc.empty() && !p.ifc.empty()) {
                edges[provider].push_back(i);
                ++indegree[i];
            }
        }
    }

    std::set<std::size_t> ready;
    for (std::size_t i = 0; i < units.size(); ++i)
        if (!units[i].ifc.empty() && indegree[i] == 0) ready.insert(i);
    std::vector<std::size_t> ordered;
    while (!ready.empty()) {
        auto i = *ready.begin();
        ready.erase(ready.begin());
        ordered.push_back(i);
        for (auto next : edges[i]) if (--indegree[next] == 0) ready.insert(next);
    }
    std::size_t ifc_count = 0;
    for (const auto& u : units) if (!u.ifc.empty()) ++ifc_count;
    if (ordered.size() != ifc_count) {
        for (std::size_t i = 0; i < units.size(); ++i)
            if (!units[i].ifc.empty() && indegree[i] > 0)
                diagnostic(result["diagnostics"], "module_dependency_cycle",
                           "module dependency graph contains a cycle", units[i].index);
    }

    for (auto i : ordered) {
        const auto& u = units[i];
        Json required = Json::array();
        for (const auto& imported : u.imports) {
            auto found = providers.find(imported);
            if (found == providers.end() || found->second.size() != 1) continue;
            const auto& p = units[found->second.front()];
            if (!p.ifc.empty()) required.push_back(p.ifc);
        }
        result["units"].push_back(Json{{"source", u.source}, {"module", u.module},
            {"partition", u.has_partition ? Json(u.partition) : Json(nullptr)},
            {"interface", u.exported}, {"kind", u.has_partition ? (u.exported ? "interface_partition" : "implementation_partition") : (u.exported ? "primary_interface" : "implementation_unit")},
            {"ifc", u.ifc}, {"requiredIfc", std::move(required)}, {"moduleIndex", u.index}});
    }
    return result;
}

} // namespace cx::msvc
