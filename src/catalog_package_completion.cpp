// SPDX-License-Identifier: Apache-2.0
#include "catalog_package_completion.hpp"
#include <algorithm>
#include <limits>
#include <tuple>
namespace cx::upstream_native {
namespace {
string text(const Json& value, const char* field) {
    if (!value.is_object() || !value.contains(field) || !value.at(field).is_string()) return {};
    return value.at(field).get<string>();
}
string folded(string value) {
    for (auto& c : value) if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
    return value;
}
}
Json complete_catalog_packages(const std::vector<Catalog>& catalogs, const Query& request, const CatalogCompletionBounds& bounds) {
    std::size_t inspected = 0;
    for (const auto& catalog : catalogs) {
        if (!catalog.records.is_array()) fail("catalog_completion", "catalog records must be an array");
        if (catalog.records.size() > bounds.max_records - std::min(bounds.max_records, inspected))
            return {{"format", "cx-catalog-package-completion/1"}, {"ok", false}, {"status", "record-limit-exceeded"}, {"maxRecords", bounds.max_records}, {"items", Json::array()}};
        inspected += catalog.records.size();
    }
    auto filter = request; filter.operation = "search"; filter.text.clear(); filter.include_package = false;
    filter.limit = std::numeric_limits<std::size_t>::max();
    const auto selected = query_catalog(catalogs, filter);
    const auto prefix = folded(request.text);
    std::vector<Json> items;
    for (const auto& record : selected.at("records")) {
        const auto& identity = record.at("identity");
        const auto name = text(identity, "name");
        if (name.empty() || !folded(name).starts_with(prefix)) continue;
        const auto provider = text(identity, "provider"), registry = text(identity, "registry"), version = text(identity, "version");
        items.push_back({{"label", name}, {"detail", (provider.empty() ? "<unknown provider>" : provider) + "/" + (registry.empty() ? "<unknown registry>" : registry) + " " + version},
            {"id", record.at("id")}, {"identity", identity}, {"sourceIds", record.value("sourceIds", Json::array())},
            {"capability", record.value("capability", Json{})}, {"conditions", record.value("conditions", Json{})}});
    }
    std::stable_sort(items.begin(), items.end(), [](const Json& a, const Json& b) {
        const auto key = [](const Json& value) {
            const auto& identity = value.at("identity");
            return std::tuple{text(identity, "name"), text(identity, "provider"), text(identity, "registry"), text(identity, "version"),
                identity.value("revision", Json{}).dump(), identity.value("variant", Json{}).dump(), value.at("id").dump()};
        };
        return key(a) < key(b);
    });
    const auto matching = items.size(), maximum = std::min(request.limit, bounds.max_items);
    if (items.size() > maximum) items.resize(maximum);
    return {{"format", "cx-catalog-package-completion/1"}, {"ok", true}, {"items", items}, {"matching", matching}, {"returned", items.size()},
        {"truncated", items.size() < matching}, {"recordsInspected", inspected}, {"sources", selected.at("sources")}, {"consumptionAllowed", false}};
}
}
