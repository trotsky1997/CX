// SPDX-License-Identifier: Apache-2.0
#include "msvc_dependency_report_merge.hpp"

#include <algorithm>
#include <exception>
#include <map>
#include <tuple>
#include <utility>

namespace cx::msvc {
namespace {

void append_fact(Json& array, const Json& value) {
    if (std::find(array.begin(), array.end(), value) == array.end())
        array.push_back(value);
}

bool normalized_document(const Json& document) {
    return document.is_object() && document.contains("format") &&
           document.at("format") == "cx-msvc-dependency-report/1";
}

bool recognized_document(const Json& document) {
    if (!document.is_object()) return false;
    if (document.contains("format")) return normalized_document(document);
    return document.contains("Data") || document.contains("rules");
}

Json merged_record(const string& source, const DependencyReportUnit& unit) {
    return Json{{"source", source}, {"configuration", unit.configuration},
                {"role", unit.role}, {"targets", Json::array()},
                {"primaryOutputs", Json::array()}, {"provides", Json::array()},
                {"requires", Json::array()}, {"includes", Json::array()},
                {"headerUnits", Json::array()}, {"observations", Json::array()}};
}

} // namespace

Json merge_dependency_reports(const std::vector<DependencyReportUnit>& units) {
    Json result{{"format", "cx-msvc-dependency-report-merge/1"},
                {"records", Json::array()}, {"reports", Json::array()},
                {"unresolved", Json::array()}};
    using Key = std::tuple<string, string, string>;
    std::map<Key, std::size_t> indexes;

    for (std::size_t report_index = 0; report_index < units.size(); ++report_index) {
        const auto& unit = units[report_index];
        result["reports"].push_back(Json{{"target", unit.target},
            {"configuration", unit.configuration}, {"role", unit.role},
            {"directory", u8(unit.directory)}, {"sourceHint", u8(unit.source_hint)},
            {"document", unit.document}});

        if (!recognized_document(unit.document)) {
            result["unresolved"].push_back(Json{{"report", report_index},
                {"reason", "unknown-schema"}});
            continue;
        }

        Json parsed;
        if (normalized_document(unit.document)) {
            parsed = unit.document;
        } else {
            // The report parser owns the supported compiler schema validation.
            // Retain rejected documents as unresolved observations.
            try {
                parsed = parse_dependency_report(unit.document, unit.directory, unit.source_hint);
            } catch (const std::exception& e) {
                result["unresolved"].push_back(Json{{"report", report_index},
                    {"reason", "invalid-report"}, {"detail", e.what()}});
                continue;
            }
        }
        if (!parsed.is_object() || !parsed.contains("records") ||
            !parsed.at("records").is_array()) {
            result["unresolved"].push_back(Json{{"report", report_index},
                {"reason", "invalid-records"}});
            continue;
        }

        const auto& records = parsed.at("records");
        for (std::size_t record_index = 0; record_index < records.size(); ++record_index) {
            const auto& record = records[record_index];
            const Json observation{{"report", report_index}, {"record", record_index}};
            if (!record.is_object() || !record.contains("source") ||
                !record.at("source").is_string() || record.at("source").get<string>().empty()) {
                Json unresolved = observation;
                unresolved["reason"] = "missing-source";
                result["unresolved"].push_back(std::move(unresolved));
                continue;
            }
            bool valid = true;
            for (const char* field : {"provides", "requires", "includes", "headerUnits"})
                if (record.contains(field) && !record.at(field).is_array()) valid = false;
            if (!valid) {
                Json unresolved = observation;
                unresolved["reason"] = "invalid-record";
                result["unresolved"].push_back(std::move(unresolved));
                continue;
            }

            // Parsed reports already contain paths resolved against their
            // compiler directory. Normalize spelling without resolving links.
            const auto source = u8(path(record.at("source").get<string>()).lexically_normal());
            const Key key{source, unit.configuration, unit.role};
            auto [it, inserted] = indexes.emplace(key, result["records"].size());
            if (inserted) result["records"].push_back(merged_record(source, unit));
            auto& destination = result["records"][it->second];
            append_fact(destination["targets"], unit.target);
            if (record.contains("primaryOutput") && !record.at("primaryOutput").is_null())
                append_fact(destination["primaryOutputs"], record.at("primaryOutput"));
            for (const char* field : {"provides", "requires", "includes", "headerUnits"})
                if (record.contains(field))
                    for (const auto& fact : record.at(field)) append_fact(destination[field], fact);
            destination["observations"].push_back(observation);
        }
    }
    return result;
}

} // namespace cx::msvc
