// SPDX-License-Identifier: Apache-2.0
#include "catalog_page.hpp"

#include <algorithm>
#include <queue>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

namespace cx::upstream_native {
namespace {

std::string field(const Json& object, const char* key) {
    if (!object.is_object()) return {};
    const auto it = object.find(key);
    return it != object.end() && it->is_string() ? it->get<std::string>() : std::string{};
}

Json identity(const Json& record) {
    if (record.is_object()) {
        const auto it = record.find("identity");
        if (it != record.end() && it->is_object()) return *it;
    }
    return Json::object();
}

Json package(const Json& record) {
    if (record.is_object()) {
        const auto it = record.find("package");
        if (it != record.end()) return *it;
    }
    return Json::object();
}

std::string ascii_lower(std::string_view value) {
    std::string result;
    result.reserve(value.size());
    for (unsigned char ch : value) {
        result.push_back(static_cast<char>(ch >= 'A' && ch <= 'Z' ? ch + ('a' - 'A') : ch));
    }
    return result;
}

bool matches_field(const std::string& wanted, const Json& object, const char* key) {
    if (wanted.empty()) return true;
    if (!object.is_object()) return false;
    const auto it = object.find(key);
    return it != object.end() && it->is_string() && it->get<std::string>() == wanted;
}

bool matches(const Query& query, const Json& record, const std::string& lower_text) {
    const Json id = identity(record);
    const Json pkg = package(record);
    return matches_field(query.name, id, "name") &&
           matches_field(query.provider, id, "provider") &&
           matches_field(query.registry, id, "registry") &&
           matches_field(query.version, id, "version") &&
           matches_field(query.id, record, "id") &&
           matches_field(query.role, record, "role") &&
           matches_field(query.name, pkg, "name") &&
           matches_field(query.version, pkg, "version") &&
           (lower_text.empty() || ascii_lower(record.dump()).find(lower_text) != std::string::npos);
}

// Match the ordering of query_catalog, with input positions as the final
// tie-breaker. No record is coalesced with another source's record.
using SortKey = std::tuple<std::string, std::string, std::string, std::string,
                           std::string, std::string, std::string, std::size_t, std::size_t>;

SortKey sort_key(const Json& record, std::size_t catalog_index, std::size_t record_index) {
    const Json id = identity(record);
    std::string revision;
    const auto rev = id.find("revision");
    if (rev != id.end() && !rev->is_null()) {
        revision = rev->is_string() ? rev->get<std::string>() : rev->dump();
    }
    const auto variant = id.find("variant");
    return {field(id, "provider"), field(id, "registry"), field(id, "name"),
            field(id, "version"), std::move(revision),
            variant == id.end() ? std::string("null") : variant->dump(),
            field(record, "id"), catalog_index, record_index};
}

struct Entry {
    SortKey key;
    std::size_t catalog_index;
    std::size_t record_index;
    bool operator<(const Entry& other) const { return key < other.key; }
};

std::string query_identity(const Query& query) {
    Json value = Json::array();
    value.push_back(query.operation);
    value.push_back(query.text);
    value.push_back(query.name);
    value.push_back(query.provider);
    value.push_back(query.registry);
    value.push_back(query.version);
    value.push_back(query.id);
    value.push_back(query.role);
    value.push_back(query.include_package);
    return value.dump();
}

// Snapshot IDs identify immutable catalog snapshots. Preserve source order
// because it also participates in the tie-breaker. Include coverage and the
// manifest so changes to source metadata invalidate a continuation.
std::string snapshot_identity(const std::vector<Catalog>& catalogs) {
    Json value = Json::array();
    for (const auto& catalog : catalogs) {
        Json item = Json::array();
        item.push_back(u8(catalog.root));
        item.push_back(catalog.manifest);
        item.push_back(catalog.coverage);
        item.push_back(catalog.records.is_array() ? catalog.records.size() : std::size_t{0});
        value.push_back(std::move(item));
    }
    return value.dump();
}

Json source_context(const std::vector<Catalog>& catalogs) {
    Json sources = Json::array();
    for (const auto& catalog : catalogs) {
        Json item = Json::object();
        item["root"] = u8(catalog.root);
        item["snapshotId"] = field(catalog.manifest, "snapshotId");
        item["coverage"] = catalog.coverage;
        Json snapshots = Json::array();
        if (catalog.manifest.is_object()) {
            const auto sources_it = catalog.manifest.find("sources");
            if (sources_it != catalog.manifest.end() && sources_it->is_array()) {
                for (const auto& source : *sources_it) {
                    Json snapshot = Json::object();
                    snapshot["id"] = field(source, "id");
                    snapshot["provider"] = field(source, "provider");
                    snapshot["registry"] = field(source, "registry");
                    snapshot["snapshot"] = source.is_object() && source.contains("snapshot")
                        ? source["snapshot"] : Json::object();
                    snapshot["coverage"] = source.is_object() && source.contains("coverage")
                        ? source["coverage"] : Json::object();
                    snapshots.push_back(std::move(snapshot));
                }
            }
        }
        item["snapshots"] = std::move(snapshots);
        sources.push_back(std::move(item));
    }
    return sources;
}

Json project(const Json& record, const Query& query) {
    if (query.operation == "versions") {
        Json result = Json::object();
        result["identity"] = identity(record);
        result["recordId"] = field(record, "id");
        return result;
    }
    if (query.operation == "dependencies") {
        const Json pkg = package(record);
        Json result = Json::object();
        result["recordId"] = field(record, "id");
        result["identity"] = identity(record);
        result["dependencies"] = pkg.is_object() && pkg.contains("dependencies")
            ? pkg["dependencies"] : Json::array();
        result["consumptionAllowed"] = false;
        return result;
    }
    Json result = record;
    if (!query.include_package) result.erase("package");
    return result;
}

} // namespace

Json query_catalog_page(const std::vector<Catalog>& catalogs, const Query& query,
                        const std::optional<CatalogPageCursor>& cursor) {
    if (query.operation != "search" && query.operation != "show" &&
        query.operation != "versions" && query.operation != "dependencies") {
        fail("unknown_operation", "unsupported native catalog query operation");
    }
    if (query.limit == 0 || query.limit > catalog_page_max_limit) {
        fail("catalog.page.invalid_limit", "page limit must be between 1 and 1000");
    }
    const std::string snapshot = snapshot_identity(catalogs);
    const std::string binding = query_identity(query);
    const std::string lower_text = ascii_lower(query.text);
    std::optional<SortKey> after;
    if (cursor) {
        if (cursor->snapshot_identity != snapshot) {
            fail("catalog.page.snapshot_mismatch", "cursor belongs to a different catalog snapshot");
        }
        if (cursor->query_identity != binding) {
            fail("catalog.page.query_mismatch", "cursor belongs to a different query");
        }
        if (cursor->catalog_index >= catalogs.size()) {
            fail("catalog.page.invalid_cursor", "cursor catalog index is out of range");
        }
        const auto& records = catalogs[cursor->catalog_index].records;
        if (!records.is_array() || cursor->record_index >= records.size()) {
            fail("catalog.page.invalid_cursor", "cursor record index is out of range");
        }
        const auto& record = records[cursor->record_index];
        const Json id = identity(record);
        if (!record.is_object() || field(id, "provider") != cursor->provider ||
            field(id, "registry") != cursor->registry || field(record, "id") != cursor->native_id ||
            !matches(query, record, lower_text)) {
            fail("catalog.page.invalid_cursor", "cursor does not identify a matching record");
        }
        after = sort_key(record, cursor->catalog_index, cursor->record_index);
    }

    // Keep at most one page of candidate records. The heap's largest key
    // is replaced as earlier matching records are encountered.
    std::priority_queue<Entry> candidates;
    std::size_t total = 0;
    std::size_t remaining = 0;
    for (std::size_t ci = 0; ci < catalogs.size(); ++ci) {
        const auto& records = catalogs[ci].records;
        if (!records.is_array()) fail("invalid_catalog", "catalog records must be an array");
        for (std::size_t ri = 0; ri < records.size(); ++ri) {
            const auto& record = records[ri];
            if (!record.is_object()) fail("invalid_record", "catalog record must be an object");
            if (!matches(query, record, lower_text)) continue;
            ++total;
            Entry entry{sort_key(record, ci, ri), ci, ri};
            if (after && !( *after < entry.key)) continue;
            ++remaining;
            if (candidates.size() < query.limit) {
                candidates.push(std::move(entry));
            } else if (entry < candidates.top()) {
                candidates.pop();
                candidates.push(std::move(entry));
            }
        }
    }

    std::vector<Entry> page;
    page.reserve(candidates.size());
    while (!candidates.empty()) {
        page.push_back(candidates.top());
        candidates.pop();
    }
    std::reverse(page.begin(), page.end());
    Json results = Json::array();
    for (const auto& entry : page) {
        results.push_back(project(catalogs[entry.catalog_index].records[entry.record_index], query));
    }
    Json next = nullptr;
    if (remaining > page.size() && !page.empty()) {
        const auto& last = page.back();
        next = Json::object();
        next["provider"] = std::get<0>(last.key);
        next["registry"] = std::get<1>(last.key);
        next["nativeId"] = std::get<6>(last.key);
        next["catalogIndex"] = last.catalog_index;
        next["recordIndex"] = last.record_index;
        next["snapshotIdentity"] = snapshot;
        next["queryIdentity"] = binding;
    }
    Json output = Json::object();
    output["format"] = "cx-native-catalog-page/1";
    output["operation"] = query.operation;
    output["sources"] = source_context(catalogs);
    output["total"] = total;
    output["returned"] = page.size();
    output["records"] = std::move(results);
    output["nextCursor"] = std::move(next);
    output["consumptionAllowed"] = false;
    return output;
}

} // namespace cx::upstream_native
