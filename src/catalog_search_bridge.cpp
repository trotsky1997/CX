// SPDX-License-Identifier: Apache-2.0
#include "catalog_search_bridge.hpp"
#include <iostream>
#include "catalog_flow_dispatch.hpp"
#include "catalog_shard_reader.hpp"
#include <limits>

namespace cx {
int local_catalog_query(const Options &options) {
    using namespace upstream_native;
    const bool searching = options.command == "search";
    Query query;
    query.operation = searching ? "search" : "show";
    query.include_package = true;
    query.provider = options.catalog_provider;
    query.registry = options.catalog_registry;
    query.version = options.catalog_version;
    query.id = options.catalog_id;
    query.limit = searching ? static_cast<std::size_t>(options.limit)
                            : std::numeric_limits<std::size_t>::max();
    if (searching) query.text = options.arg;
    else {
        query.name = options.catalog_name.empty() ? options.arg : options.catalog_name;
        if (const auto at = query.name.rfind('@'); at != string::npos) {
            if (!query.version.empty() && query.version != query.name.substr(at + 1))
                fail("catalog_selection", "conflicting exact versions");
            query.version = query.name.substr(at + 1);
            query.name.resize(at);
        }
    }
    if (!options.modules.empty() || !options.dependency_alias.empty())
        fail("catalog_selection", "local metadata selection uses cx catalog exports/candidates for module and dependency observations");
    Json result = options.catalog_database.empty()
        ? query_catalog_paths(catalog_input_paths(options), query, {}, options.catalog_snapshot)
        : query_catalog_index(path(options.catalog_database), query);
    const auto &records = result.at("records");
    Json problems = Json::object();
    if (result.contains("errors") && result.at("errors").is_array()) {
        std::size_t index = 0;
        for (const auto& error : result.at("errors")) problems["local:" + std::to_string(index++)] = error;
    }
    Json packages = Json::array();
    for (const auto &record : records) {
        const Json identity = record.value("identity", Json::object());
        const Json package = record.value("package", Json::object());
        const string provider = identity.value("provider", string{});
        const string registry = identity.value("registry", string{});
        const string name = identity.value("name", string{});
        const string version = identity.value("version", string{});
        Json row = {{"registry", provider + ":" + registry}, {"provider", provider},
                    {"sourceRegistry", registry}, {"name", name},
                    {"latest_version", version}, {"versions", Json::array({version})},
                    {"recordId", record.value("id", string{})}, {"identity", identity},
                    {"package", package}, {"observation", record},
                    {"dependenciesResolved", false}, {"consumptionAllowed", false}};
        if (package.is_object())
            for (const char *field : {"description", "homepage", "license", "exports", "dependencies"})
                if (package.contains(field)) row[field] = package.at(field);
        packages.push_back(std::move(row));
    }
    if (options.json) {
        if (!searching && packages.size() == 1) {
            packages[0]["sources"] = result.value("sources", Json::array());
            packages[0]["errors"] = problems;
            packages[0]["incomplete"] = !result.value("ok", true);
            packages[0]["catalogRead"] = result.value("shards", Json::object());
            packages[0]["catalogPublications"] = result.value("publications", Json::array());
            std::cout << packages[0].dump(2) << '\n';
        } else {
            Json output = {{"packages", packages}, {"errors", problems},
                           {"matches", result.value("total", packages.size())},
                           {"returned", packages.size()}, {"truncated", result.value("truncated", false)},
                           {"sources", result.value("sources", Json::array())},
                           {"incomplete", !result.value("ok", true)},
                           {"catalogRead", result.value("shards", Json::object())},
                           {"catalogPublications", result.value("publications", Json::array())},
                           {"consumptionAllowed", false}};
            std::cout << output.dump(2) << '\n';
        }
    } else {
        for (const auto &row : packages) {
            std::cout << row.at("registry").get<string>() << ":" << row.at("name").get<string>()
                 << "@" << row.at("latest_version").get<string>() << '\n';
            if (!searching) std::cout << "  " << row.at("observation").dump() << '\n';
        }
        std::cout << packages.size() << " local metadata observation(s)\n";
    }
    if (!options.json && !problems.empty()) std::cerr << problems.dump(2) << '\n';
    return result.value("ok", true) ? 0 : 1;
}
}
