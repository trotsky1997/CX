// SPDX-License-Identifier: Apache-2.0
#include "catalog_provider_summary.hpp"

#include <algorithm>
#include <map>
#include <set>
#include <string>
#include <utility>

namespace cx::upstream_native {
namespace {

bool has_nonempty_string(const Json& value) {
    return value.is_string() && !value.get_ref<const std::string&>().empty();
}

Json identity_value(const Json& record, const char* key) {
    if (record.contains("identity") && record.at("identity").is_object()) {
        const auto found = record.at("identity").find(key);
        if (found != record.at("identity").end() && has_nonempty_string(*found)) return *found;
    }
    const auto it = record.find(key);
    if (it != record.end() && has_nonempty_string(*it)) return *it;
    return nullptr;
}

std::string identity_key(const Json& value) {
    // JSON dump preserves the distinction between null and every string value.
    return value.dump();
}

std::string material_name(const Json& item) {
    if (item.is_string()) return item.get<std::string>();
    if (!item.is_object()) return {};
    for (const char* key : {"name", "id", "type"}) {
        const auto it = item.find(key);
        if (it != item.end() && has_nonempty_string(*it))
            return it->get<std::string>();
    }
    return {};
}

std::string material_state(const Json& item) {
    if (item.is_object()) {
        const auto state = item.find("availability");
        if (state != item.end() && state->is_string()) {
            const auto text = state->get<std::string>();
            if (text == "available" || text == "unavailable" || text == "unknown")
                return text;
        }
        const auto available = item.find("available");
        if (available != item.end() && available->is_boolean())
            return available->get<bool>() ? "available" : "unavailable";
    }
    return "unknown";
}

void add_material(Json& materials, const Json& item) {
    const std::string name = material_name(item);
    if (name.empty()) return;
    auto& counts = materials[name];
    if (counts.is_null()) counts = Json{{"available", 0}, {"unavailable", 0}, {"unknown", 0}};
    auto& count = counts[material_state(item)];
    count = count.get<std::size_t>() + 1;
}

Json material_declarations(const Json& record) {
    Json materials = Json::object();
    const auto it = record.find("materials");
    if (it == record.end()) return materials;

    if (it->is_array()) {
        for (const auto& item : *it) add_material(materials, item);
    } else if (it->is_object()) {
        for (auto member = it->begin(); member != it->end(); ++member) {
            Json item = member.value();
            if (item.is_object() && !item.contains("name")) item["name"] = member.key();
            else if (item.is_string()) item = Json{{"name", member.key()}, {"availability", item}};
            else if (item.is_boolean()) item = Json{{"name", member.key()}, {"available", item}};
            else if (item.is_null()) item = Json{{"name", member.key()}};
            add_material(materials, item);
        }
    }
    return materials;
}

struct Group {
    Json provider;
    Json registry;
    std::size_t records = 0;
    std::set<std::string> versions;
    std::map<std::string, Json> variants;
    Json materials = Json::object();
};

void merge_materials(Json& into, const Json& from) {
    for (auto it = from.begin(); it != from.end(); ++it) {
        auto& target = into[it.key()];
        if (target.is_null()) target = Json{{"available", 0}, {"unavailable", 0}, {"unknown", 0}};
        for (const char* state : {"available", "unavailable", "unknown"})
            target[state] = target[state].get<std::size_t>() + it.value().at(state).get<std::size_t>();
    }
}

void add_strings(const Json& record, const char* key, std::set<std::string>& values) {
    const Json* source = &record;
    if (record.contains("identity") && record.at("identity").is_object() && record.at("identity").contains(key))
        source = &record.at("identity");
    auto it = source->find(key);
    if (it == source->end()) return;
    if (has_nonempty_string(*it)) {
        values.insert(it->get<std::string>());
    } else if (it->is_array()) {
        for (const auto& value : *it)
            if (has_nonempty_string(value)) values.insert(value.get<std::string>());
    }
}
void add_variants(const Json& record, const char* key, std::map<std::string, Json>& values) {
    const Json* value = nullptr;
    if (record.contains("identity") && record.at("identity").is_object() && record.at("identity").contains(key)) value = &record.at("identity").at(key);
    else if (record.contains(key)) value = &record.at(key);
    if (!value || value->is_null()) return;
    const auto add = [&](const Json& item) { if (!item.is_null()) values.emplace(item.dump(), item); };
    if (value->is_array()) for (const auto& item : *value) add(item);
    else add(*value);
}

Json string_array(const std::set<std::string>& values) {
    Json result = Json::array();
    for (const auto& value : values) result.push_back(value);
    return result;
}

} // namespace

Json catalog_provider_summary(const std::vector<Catalog>& catalogs,
                              const CatalogProviderSummaryBounds& bounds) {
    std::map<std::pair<std::string, std::string>, Group> groups;
    std::size_t inspected = 0;

    for (const auto& catalog : catalogs) {
        if (!catalog.records.is_array()) continue;
        for (const auto& record : catalog.records) {
            if (++inspected > bounds.max_records)
                return Json{{"error", "record_limit_exceeded"},
                            {"max_records", bounds.max_records},
                            {"records_inspected", inspected - 1}};
            if (!record.is_object()) continue;
            Json provider = identity_value(record, "provider");
            Json registry = identity_value(record, "registry");
            auto key = std::make_pair(identity_key(provider), identity_key(registry));
            auto found = groups.find(key);
            if (found == groups.end()) {
                Group group;
                group.provider = provider;
                group.registry = registry;
                found = groups.emplace(std::move(key), std::move(group)).first;
            }
            Group& group = found->second;
            ++group.records;
            add_strings(record, "version", group.versions);
            add_strings(record, "versions", group.versions);
            add_variants(record, "variant", group.variants);
            add_variants(record, "variants", group.variants);
            merge_materials(group.materials, material_declarations(record));
        }
    }

    Json result = Json::array();
    for (const auto& entry : groups) {
        const Group& group = entry.second;
        Json variants = Json::array();
        for (const auto& [identity, value] : group.variants) { (void)identity; variants.push_back(value); }
        result.push_back(Json{{"provider", group.provider},
                              {"registry", group.registry},
                              {"record_count", group.records},
                              {"versions", string_array(group.versions)},
                              {"variants", std::move(variants)},
                              {"materials", group.materials}});
    }
    return Json{{"groups", std::move(result)}, {"records_inspected", inspected}};
}

} // namespace cx::upstream_native
