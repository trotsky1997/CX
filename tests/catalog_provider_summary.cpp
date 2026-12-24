// SPDX-License-Identifier: Apache-2.0
#include "catalog_provider_summary.hpp"

#include <cassert>
#include <string>
#include <vector>

using cx::upstream_native::Catalog;
using cx::upstream_native::Json;
using cx::upstream_native::catalog_provider_summary;

int main() {
    Catalog first;
    first.records = Json::array({
        Json{{"provider", "alpha"}, {"registry", "stable"}, {"id", "one"},
             {"version", "1.0"}, {"variant", "linux"},
             {"materials", Json::array({Json{{"name", "source"}, {"available", true}},
                                        Json{{"name", "binary"}, {"availability", "unavailable"}}})}},
        Json{{"provider", "alpha"}, {"registry", "stable"}, {"id", "two"},
             {"version", "2.0"}, {"variants", Json::array({"windows", "linux"})},
             {"materials", Json::object({{"source", true}, {"binary", nullptr}, {"docs", "unknown"}})}}
    });

    Catalog second;
    second.records = Json::array({
        Json{{"provider", "alpha"}, {"registry", "preview"}, {"version", "2.0"}},
        Json{{"version", "9.0"}, {"variant", "other"},
             {"materials", Json::array({Json{{"name", "source"}})}}}
    });

    const Json summary = catalog_provider_summary(std::vector<Catalog>{first, second});
    assert(summary.at("groups").size() == 3);

    const Json* stable = nullptr;
    const Json* preview = nullptr;
    const Json* unknown = nullptr;
    for (const auto& group : summary.at("groups")) {
        if (group.at("provider") == "alpha" && group.at("registry") == "stable") stable = &group;
        if (group.at("provider") == "alpha" && group.at("registry") == "preview") preview = &group;
        if (group.at("provider").is_null() && group.at("registry").is_null()) unknown = &group;
    }
    assert(stable && preview && unknown);
    assert(stable->at("record_count") == 2);
    assert(stable->at("versions").size() == 2);
    assert(stable->at("variants").size() == 2);
    assert(stable->at("materials").at("source").at("available") == 2);
    assert(stable->at("materials").at("binary").at("unavailable") == 1);
    assert(stable->at("materials").at("binary").at("unknown") == 1);
    assert(stable->at("materials").at("docs").at("unknown") == 1);
    assert(preview->at("record_count") == 1);
    assert(unknown->at("versions").at(0) == "9.0");

    cx::upstream_native::CatalogProviderSummaryBounds bounds;
    bounds.max_records = 1;
    const Json limited = catalog_provider_summary(std::vector<Catalog>{first}, bounds);
    assert(limited.at("error") == "record_limit_exceeded");
    assert(limited.at("records_inspected") == 1);
    return 0;
}
