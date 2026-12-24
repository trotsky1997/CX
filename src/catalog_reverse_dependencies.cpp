// SPDX-License-Identifier: Apache-2.0
#include "catalog_reverse_dependencies.hpp"
#include "catalog_query.hpp"
#include <algorithm>
#include <deque>
#include <map>
#include <set>

namespace cx::upstream_native {
namespace {

string field(const Json &object, const char *name) {
    if (!object.is_object()) return {};
    const auto it = object.find(name);
    if (it == object.end() || it->is_null()) return {};
    if (!it->is_string()) fail("catalog_reverse_dependencies", string(name) + " must be a string");
    return it->get<string>();
}

string selector(const Json &identity, const char *name) {
    return field(identity, name);
}

void validate_query(const ReverseDependencyQuery &query) {
    for (const auto *value : {&query.upstream, &query.package, &query.provider,
                              &query.registry, &query.version}) {
        if (value->size() > 4096 || std::ranges::any_of(*value, [](unsigned char c) {
                return c < 32 || c == 127;
            }))
            fail("catalog_reverse_dependencies", "selector contains an invalid value");
    }
    if (query.upstream.empty())
        fail("catalog_reverse_dependencies", "upstream record ID is required");
    if (query.offset > 1000000)
        fail("catalog_reverse_dependencies", "offset exceeds the supported bound");
    if (query.limit > 1000)
        fail("catalog_reverse_dependencies", "limit exceeds 1000");
}

} // namespace

Json query_catalog_reverse_dependencies(const Json &catalog,
                                        const ReverseDependencyQuery &query) {
    validate_query(query);
    if (!catalog.is_object())
        fail("catalog_reverse_dependencies", "catalog must be an object");

    const auto records_it = catalog.find("records");
    const auto edges_it = catalog.find("edges");
    if (records_it == catalog.end() || !records_it->is_array() ||
        edges_it == catalog.end() || !edges_it->is_array())
        fail("catalog_reverse_dependencies", "catalog requires records and edges arrays");

    // CatalogQuery streams aggregate JSON through SQLite's JSON reader, keeping
    // the catalog's record scan bounded to one projected row at a time.
    const string serialized = catalog.dump();
    CatalogQuery rows(serialized,
        "SELECT CAST(key AS TEXT), json_extract(value, '$.id'), "
        "json_extract(value, '$.identity.name'), "
        "json_extract(value, '$.identity.provider'), "
        "json_extract(value, '$.identity.registry'), "
        "json_extract(value, '$.identity.version') "
        "FROM json_each(?1, '$.records') ORDER BY CAST(key AS INTEGER)");

    struct Record { string id, name, provider, registry, version; Json value; };
    std::map<string, Record> by_id;
    while (rows.next()) {
        Record record;
        record.id = rows.text(1);
        record.name = rows.text(2);
        record.provider = rows.text(3);
        record.registry = rows.text(4);
        record.version = rows.text(5);
        if (record.id.empty())
            fail("catalog_reverse_dependencies", "record is missing an ID");
        if (!by_id.emplace(record.id, std::move(record)).second)
            fail("catalog_reverse_dependencies", "duplicate record ID");
    }

    std::map<string, std::set<string>> reverse;
    for (const auto &edge : *edges_it) {
        if (!edge.is_object())
            fail("catalog_reverse_dependencies", "dependency edge must be an object");
        const auto from = field(edge, "from");
        const auto to = field(edge, "to");
        if (from.empty() || to.empty())
            fail("catalog_reverse_dependencies", "dependency edge requires from and to IDs");
        if (!by_id.contains(from) || !by_id.contains(to))
            fail("catalog_reverse_dependencies", "dependency edge references an unknown record");
        reverse[to].insert(from);
    }
    if (!by_id.contains(query.upstream))
        fail("catalog_reverse_dependencies", "upstream record ID was not found");

    std::map<string, size_t> distance;
    std::deque<string> pending;
    distance.emplace(query.upstream, 0);
    pending.push_back(query.upstream);
    while (!pending.empty()) {
        const auto current = std::move(pending.front());
        pending.pop_front();
        const auto depth = distance.at(current);
        if (!query.transitive && depth != 0) continue;
        const auto found = reverse.find(current);
        if (found == reverse.end()) continue;
        for (const auto &dependent : found->second) {
            if (distance.contains(dependent)) continue;
            distance.emplace(dependent, depth + 1);
            pending.push_back(dependent);
        }
    }

    std::vector<const Record *> matches;
    for (const auto &[id, depth] : distance) {
        if (id == query.upstream) continue;
        const auto &record = by_id.at(id);
        if (!query.package.empty() && record.name != query.package) continue;
        if (!query.provider.empty() && record.provider != query.provider) continue;
        if (!query.registry.empty() && record.registry != query.registry) continue;
        if (!query.version.empty() && record.version != query.version) continue;
        matches.push_back(&record);
    }
    std::ranges::sort(matches, [](const Record *left, const Record *right) {
        return std::tie(left->name, left->version, left->provider, left->registry, left->id) <
               std::tie(right->name, right->version, right->provider, right->registry, right->id);
    });

    Json result = Json::array();
    const auto start = std::min(query.offset, matches.size());
    const auto finish = std::min(matches.size(), start + query.limit);
    for (auto i = start; i < finish; ++i) {
        const auto &record = *matches[i];
        result.push_back({{"id", record.id}, {"identity", {{"name", record.name},
                            {"provider", record.provider}, {"registry", record.registry},
                            {"version", record.version}}},
                          {"depth", distance.at(record.id)}});
    }
    return {{"records", std::move(result)}, {"total", matches.size()},
            {"offset", query.offset}, {"limit", query.limit},
            {"upstream", query.upstream}, {"transitive", query.transitive}};
}

} // namespace cx::upstream_native
