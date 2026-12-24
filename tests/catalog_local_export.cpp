// SPDX-License-Identifier: Apache-2.0
#include "catalog_local_export.hpp"

#include <cassert>
#include <stdexcept>
#include <string>
#include <vector>

using namespace cx::upstream_native;

int main() {
    Catalog catalog;
    catalog.records = Json::array({
        Json{{"provider", "acme"}, {"registry", "local"}, {"id", "widget"},
             {"version", "1.2"}, {"platforms", Json{{"linux-x64", true}, {"win-x64", false}}}},
        Json{{"provider", "acme"}, {"registry", "local"}, {"id", "gadget"},
             {"version", "2.0"}, {"platform_availability", Json{{"linux-x64", true}}}}
    });
    Query query;
    query.operation = "search";
    query.limit = 10;

    LocalExportOptions jsonl_options;
    jsonl_options.format = LocalExportFormat::jsonl;
    const Json jsonl = export_catalog_local({catalog}, query, jsonl_options);
    assert(jsonl.at("record_count") == 2);
    assert(jsonl.at("columns").size() == 5);
    const std::string text = jsonl.at("text").get<std::string>();
    assert(text.find("\"native_id\":\"widget\"") != std::string::npos);
    assert(text.find("platform_availability") != std::string::npos);

    LocalExportOptions csv_options;
    csv_options.format = LocalExportFormat::csv;
    const Json csv = export_catalog_local({catalog}, query, csv_options);
    const std::string csv_text = csv.at("text").get<std::string>();
    assert(csv_text.starts_with("provider,registry,native_id,version,platform_availability"));
    assert(csv_text.find("widget") != std::string::npos);

    LocalExportOptions bounded;
    bounded.max_records = 1;
    bool record_limit = false;
    try { (void)export_catalog_local({catalog}, query, bounded); }
    catch (const std::length_error&) { record_limit = true; }
    assert(record_limit);

    bounded.max_records = 10;
    bounded.max_output_bytes = 1;
    bool byte_limit = false;
    try { (void)export_catalog_local({catalog}, query, bounded); }
    catch (const std::length_error&) { byte_limit = true; }
    assert(byte_limit);
}
