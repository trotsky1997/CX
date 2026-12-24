// SPDX-License-Identifier: Apache-2.0
#include "catalog_local_export.hpp"

#include "cx/core/csv.hpp"

#include <algorithm>
#include <string_view>

namespace cx::upstream_native {
namespace {

constexpr std::string_view fields[] = {
    "provider", "registry", "native_id", "version", "platform_availability"
};

std::string normalized_text(const Json& value) {
    if (value.is_string()) return value.get<std::string>();
    if (value.is_null()) return {};
    return value.dump();
}

Json field_or_empty(const Json& record, std::string_view key) {
    const auto it = record.find(std::string(key));
    if (it == record.end()) return "";
    return *it;
}

Json project_record(const Json& record) {
    Json projected = Json::object();
    projected["provider"] = field_or_empty(record, "provider");
    projected["registry"] = field_or_empty(record, "registry");
    // Catalog record identity is exposed as `id` by the query API. Accept the
    // native_id spelling as well for records already using the export schema.
    auto native_id = record.find("native_id");
    if (native_id != record.end()) projected["native_id"] = *native_id;
    else projected["native_id"] = field_or_empty(record, "id");
    projected["version"] = field_or_empty(record, "version");
    if (record.contains("identity") && record.at("identity").is_object())
        for (const char* field : {"provider", "registry", "version"})
            if (record.at("identity").contains(field)) projected[field] = record.at("identity").at(field);
    auto availability = record.find("platform_availability");
    if (availability == record.end()) availability = record.find("platforms");
    projected["platform_availability"] = availability == record.end() ? Json::object() : *availability;
    return projected;
}

std::string encode_jsonl(const std::vector<Json>& records) {
    std::string out;
    for (const auto& record : records) {
        out += record.dump();
        out.push_back('\n');
    }
    return out;
}

std::string encode_csv(const std::vector<Json>& records) {
    std::vector<cx::CsvRow> rows;
    rows.reserve(records.size() + 1);
    rows.emplace_back();
    for (auto field : fields) rows.back().emplace_back(field);
    for (const auto& record : records) {
        cx::CsvRow row;
        row.reserve(std::size(fields));
        for (auto field : fields) {
            const Json& value = record.at(std::string(field));
            row.push_back(field == "platform_availability" ? value.dump() : normalized_text(value));
        }
        rows.push_back(std::move(row));
    }
    return cx::csv_write(rows);
}

} // namespace

Json export_catalog_local(const std::vector<Catalog>& catalogs,
                          const Query& query,
                          const LocalExportOptions& options) {
    if (options.max_output_bytes == 0 || options.max_records == 0) {
        throw std::invalid_argument("local export bounds must be positive");
    }
    auto selection = query;
    selection.include_package = true;
    const Json selected = query_catalog(catalogs, selection);
    const Json* source = &selected;
    if (selected.is_object()) {
        auto it = selected.find("records");
        if (it != selected.end()) source = &*it;
        else {
            it = selected.find("results");
            if (it != selected.end()) source = &*it;
        }
    }
    if (!source->is_array()) throw std::runtime_error("catalog query did not return a record array");
    if (source->size() > options.max_records) throw std::length_error("local export record limit exceeded");

    std::vector<Json> projected;
    projected.reserve(source->size());
    for (const auto& record : *source) {
        if (!record.is_object()) throw std::runtime_error("catalog query returned a non-object record");
        projected.push_back(project_record(record));
    }

    std::string output;
    switch (options.format) {
        case LocalExportFormat::jsonl: output = encode_jsonl(projected); break;
        case LocalExportFormat::csv: output = encode_csv(projected); break;
        default: throw std::invalid_argument("unknown local export format");
    }
    if (output.size() > options.max_output_bytes) throw std::length_error("local export byte limit exceeded");
    Json report{{"format", options.format == LocalExportFormat::jsonl ? "jsonl" : "csv"},
                {"record_count", projected.size()},
                {"columns", {"provider", "registry", "native_id", "version", "platform_availability"}},
                {"text", std::move(output)}};
    if (selected.is_object()) {
        report["query"] = Json::object();
        for (const char* field : {"total", "returned", "truncated", "completeness", "sources"})
            if (selected.contains(field)) report["query"][field] = selected.at(field);
    }
    return report;
}

} // namespace cx::upstream_native
