// SPDX-License-Identifier: Apache-2.0
#include "catalog_facets.hpp"

#include <map>
#include <set>
#include <string>
#include <utility>

namespace cx::upstream_native {
namespace {

// Preserve the original JSON type and distinguish absent, null, and empty
// values. These distinctions also participate in grouping.
Json field_value(const Json& object, const char* key) {
    if (!object.is_object() || !object.contains(key))
        return Json{{"state", "missing"}};
    const Json& value = object.at(key);
    if (value.is_null()) return Json{{"state", "null"}};
    if (value.is_string() && value.get<std::string>().empty())
        return Json{{"state", "empty"}, {"value", value}};
    return Json{{"state", "known"}, {"value", value}};
}

Json identity_of(const Json& record) {
    if (record.is_object() && record.contains("identity") && record.at("identity").is_object())
        return record.at("identity");
    return Json::object();
}

Json identity_field(const Json& identity, const Json& record, const char* key) {
    // Identity is authoritative when present, including explicit nulls.
    if (identity.contains(key)) return field_value(identity, key);
    return field_value(record, key);
}

Json group_identity(const Json& record) {
    const Json identity = identity_of(record);
    Json group = Json::object();
    for (const char* key : {"provider", "registry", "name", "platform", "variant"})
        group[key] = identity_field(identity, record, key);
    return group;
}

struct Classification {
    Json availability;
    Json material;
    std::size_t count = 0;
};

struct Group {
    Json identity;
    std::size_t records = 0;
    std::size_t unknown_versions = 0;
    std::set<std::string> versions;
    std::map<std::string, Classification> classifications;
};

void add_record(Group& group, const Json& record) {
    ++group.records;
    const Json identity = identity_of(record);
    const Json version = identity_field(identity, record, "version");
    if (version.at("state") == "known")
        group.versions.insert(version.at("value").dump());
    else
        ++group.unknown_versions;

    Json availability = field_value(record, "availability");
    Json material = field_value(record, "material");
    const std::string key = Json::array({availability, material}).dump();
    auto [it, inserted] = group.classifications.try_emplace(key);
    if (inserted) {
        it->second.availability = std::move(availability);
        it->second.material = std::move(material);
    }
    ++it->second.count;
}

Json render_group(const Group& group) {
    Json classifications = Json::array();
    for (const auto& entry : group.classifications) {
        const Classification& c = entry.second;
        classifications.push_back(Json{{"availability", c.availability},
                                       {"material", c.material}, {"recordCount", c.count}});
    }
    return Json{{"identity", group.identity}, {"recordCount", group.records},
                {"versionCount", group.versions.size()},
                {"unknownVersionRecords", group.unknown_versions},
                {"classifications", std::move(classifications)}};
}

} // namespace

Json catalog_facets(const std::vector<Catalog>& catalogs, const Query& query,
                    const FacetBounds& bounds) {
    // Bound the supplied input before delegating matching to the existing
    // catalog query implementation. Count serialized record bytes globally.
    std::size_t records = 0;
    std::size_t bytes = 0;
    for (const auto& catalog : catalogs) {
        if (!catalog.records.is_array())
            fail("invalid_catalog", "catalog records must be an array");
        if (catalog.records.size() > bounds.max_records - records)
            fail("catalog.facets.too_many_records", "facet input exceeds record bound");
        records += catalog.records.size();
        for (const auto& record : catalog.records) {
            if (!record.is_object()) fail("invalid_record", "catalog record must be an object");
            const std::size_t size = record.dump().size();
            if (size > bounds.max_input_bytes - bytes)
                fail("catalog.facets.too_large", "facet input exceeds byte bound");
            bytes += size;
        }
    }

    Query selection = query;
    selection.operation = "search";
    selection.limit = records;
    selection.include_package = true;
    const Json matches = query_catalog(catalogs, selection);

    // The canonical serialization of the typed identity gives a stable order
    // independent of catalog order and preserves native spelling.
    std::map<std::string, Group> groups;
    for (const auto& record : matches.at("records")) {
        Json identity = group_identity(record);
        const std::string key = identity.dump();
        auto [it, inserted] = groups.try_emplace(key);
        if (inserted) it->second.identity = std::move(identity);
        add_record(it->second, record);
    }

    Json results = Json::array();
    std::size_t returned = 0;
    for (const auto& entry : groups) {
        if (returned == query.limit) break;
        results.push_back(render_group(entry.second));
        ++returned;
    }
    const bool truncated = returned < groups.size();
    Json report{{"format", "cx-native-catalog-facets/1"},
                {"operation", "facets"}, {"matchedRecords", matches.at("total")},
                {"total", groups.size()}, {"returned", returned},
                {"truncated", truncated},
                {"completeness", truncated ? "limited" : "complete_for_loaded_catalogs"},
                {"facets", std::move(results)}, {"consumptionAllowed", false}};
    if (report.dump().size() > bounds.max_report_bytes)
        fail("catalog.facets.too_large", "facet report exceeds byte bound");
    return report;
}

} // namespace cx::upstream_native
