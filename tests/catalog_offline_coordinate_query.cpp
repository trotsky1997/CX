// SPDX-License-Identifier: Apache-2.0
#include "catalog_offline_coordinate_query.hpp"
#include <cassert>
#include <stdexcept>

using namespace cx;

int main() {
    const Json native = {
        {"format", "cx-index/1"},
        {"packages", {{"sample", {{"owner", "owner"},
            {"versions", Json::array({
                Json{{"version", "1.0.0"}, {"metadataTarget", "linux"},
                     {"source", {{"project", "sample"}, {"path", "."}}}},
                Json{{"version", "2.0.0"}, {"metadataTarget", "windows"}}
            })}}}}}
    };
    auto records = catalog_offline_native_coordinates("native", native);
    assert(records.size() == 2);
    records.push_back({"upstream", "sample", "1.0.0", "linux", "shared",
                       Json{{"providerField", "unchanged"}}});

    OfflineCoordinateQuery query;
    query.name = "sample";
    query.version = "1.0.0";
    query.platform = "linux";
    auto result = catalog_offline_coordinate_query(records, query);
    assert(result.status == OfflineCoordinateStatus::ambiguous);
    assert(result.matches.size() == 2);

    query.registry = "upstream";
    query.variant = "shared";
    result = catalog_offline_coordinate_query(records, query);
    assert(result.status == OfflineCoordinateStatus::found);
    assert(result.matches[0].registry == "upstream");
    assert(result.matches[0].raw.at("providerField") == "unchanged");

    query.registry = "native";
    query.variant = "";
    result = catalog_offline_coordinate_query(records, query);
    assert(result.status == OfflineCoordinateStatus::found);
    assert(result.matches[0].raw == native.at("packages").at("sample").at("versions")[0]);

    query.variant = "shared";
    result = catalog_offline_coordinate_query(records, query);
    assert(result.status == OfflineCoordinateStatus::missing);
    assert(result.matches.empty());

    query.registry.reset();
    query.version.reset();
    query.platform.reset();
    query.variant.reset();
    records.push_back(records[0]);
    result = catalog_offline_coordinate_query(records, query);
    assert(result.status == OfflineCoordinateStatus::ambiguous);
    assert(result.matches.size() == 4);

    bool rejected = false;
    try {
        (void)catalog_offline_native_coordinates("native", Json::object());
    } catch (const std::invalid_argument &) {
        rejected = true;
    }
    assert(rejected);
}
