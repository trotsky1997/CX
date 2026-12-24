#include "cxlint_analyzer_report_import.hpp"

#include <algorithm>
#include <limits>
#include <map>
#include <optional>
#include <tuple>
#include <utility>

namespace cx::lint {
namespace {
using Json = nlohmann::json;

const Json* field(const Json& value, const char* key) {
    if (!value.is_object()) return nullptr;
    const auto it = value.find(key);
    return it == value.end() ? nullptr : &*it;
}

const std::string* string_field(const Json& value, const char* key) {
    const auto* item = field(value, key);
    return item && item->is_string() ? item->get_ptr<const std::string*>() : nullptr;
}

std::optional<std::uint64_t> unsigned_number(const Json* value) {
    if (!value) return std::nullopt;
    if (value->is_number_unsigned()) return value->get<std::uint64_t>();
    if (value->is_number_integer()) {
        const auto n = value->get<std::int64_t>();
        if (n >= 0) return static_cast<std::uint64_t>(n);
    }
    return std::nullopt;
}

std::optional<std::int64_t> version_number(const Json* value) {
    if (!value) return std::nullopt;
    if (value->is_number_unsigned()) {
        const auto n = value->get<std::uint64_t>();
        if (n > static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max()))
            return std::nullopt;
        return static_cast<std::int64_t>(n);
    }
    if (value->is_number_integer()) return value->get<std::int64_t>();
    return std::nullopt;
}

std::optional<Severity> severity_for(std::string_view value) {
    if (value == "note" || value == "info") return Severity::note;
    if (value == "warning") return Severity::warning;
    if (value == "error" || value == "fatal") return Severity::error;
    return std::nullopt;
}

struct ReasonEntry {
    const Json* value = nullptr;
    bool ambiguous = false;
};
} // namespace

AnalyzerImportResult import_analyzer_report(std::string_view current_source,
                                           std::int64_t current_version,
                                           std::size_t source_bytes,
                                           const Json& report) {
    AnalyzerImportResult result;
    if (current_source.empty()) {
        result.diagnostics.emplace_back("Selected source identity is empty");
        return result;
    }
    const auto* format = string_field(report, "format");
    const auto* engine = string_field(report, "engine");
    const auto* records = field(report, "diagnostics");
    const auto* reasons = field(report, "pathReasons");
    const auto snapshot = unsigned_number(field(report, "snapshot"));
    if (!format || *format != "cx-analyzer-report/1" || !engine || *engine != "CxAanalyzer" ||
        !snapshot || !records || !records->is_array() || !reasons || !reasons->is_array()) {
        result.diagnostics.emplace_back("Unsupported or malformed CxAanalyzer report");
        return result;
    }

    std::map<std::string, ReasonEntry> reason_index;
    for (const auto& reason : *reasons) {
        const auto* id = string_field(reason, "id");
        if (!id || id->empty()) continue;
        auto [it, inserted] = reason_index.emplace(*id, ReasonEntry{&reason, false});
        if (!inserted) it->second.ambiguous = true;
    }

    for (std::size_t i = 0; i < records->size(); ++i) {
        const auto& record = (*records)[i];
        const auto issue = [&](std::string_view message) {
            result.diagnostics.push_back("diagnostics[" + std::to_string(i) + "]: " + std::string(message));
        };
        const auto* source = string_field(record, "source");
        if (!source || source->empty()) {
            issue("missing or malformed source identity");
            continue;
        }
        if (*source != current_source) continue;
        const auto version = version_number(field(record, "version"));
        if (!version || *version != current_version) {
            issue("missing, malformed or stale document version");
            continue;
        }
        const auto record_snapshot = unsigned_number(field(record, "snapshot"));
        const auto* provider = string_field(record, "provider");
        const auto* rule = string_field(record, "rule");
        const auto* code = string_field(record, "code");
        const auto* message = string_field(record, "message");
        const auto* severity = string_field(record, "severity");
        const auto* advisory = field(record, "advisory");
        const auto* reason_id = string_field(record, "reasonId");
        const auto* location = field(record, "location");
        if (!record_snapshot || *record_snapshot != *snapshot || !provider || *provider != "CxAanalyzer" ||
            !rule || rule->empty() || !code || *code != *rule || !message || !severity ||
            !advisory || !advisory->is_boolean() || !reason_id || reason_id->empty() ||
            !location || location->is_null()) {
            issue("malformed diagnostic metadata or snapshot binding");
            continue;
        }
        const auto mapped_severity = severity_for(*severity);
        if (!mapped_severity) {
            issue("unsupported severity");
            continue;
        }
        // Context::diagnostic supplies authoritative byte offsets and may emit
        // zero-length point locations. Never derive offsets from display locations.
        const auto offset = unsigned_number(field(record, "offset"));
        const auto length = unsigned_number(field(record, "length"));
        if (!offset || !length || *offset > source_bytes || *length > source_bytes - *offset) {
            issue("invalid or out-of-range byte location");
            continue;
        }
        const auto it = reason_index.find(*reason_id);
        if (it == reason_index.end() || it->second.ambiguous) {
            issue("missing or ambiguous reason binding");
            continue;
        }
        const auto& reason = *it->second.value;
        const auto* reason_source = string_field(reason, "source");
        const auto* kind = string_field(reason, "kind");
        const auto reason_offset = unsigned_number(field(reason, "offset"));
        if (!reason_source || *reason_source != *source || !kind || *kind != *rule ||
            !reason_offset || *reason_offset != *offset) {
            issue("reason does not match diagnostic location and rule");
            continue;
        }
        Finding finding{*rule, *message, *mapped_severity, static_cast<std::size_t>(*offset),
                        static_cast<std::size_t>(*length), std::nullopt};
        result.evidence.push_back({std::move(finding), record, reason});
    }

    // Include the original JSON in the ordering so distinct evidence at the
    // same location has a stable order independent of input record order.
    std::sort(result.evidence.begin(), result.evidence.end(), [](const auto& a, const auto& b) {
        const auto ak = std::tie(a.finding.offset, a.finding.length, a.finding.rule, a.finding.message, a.finding.severity);
        const auto bk = std::tie(b.finding.offset, b.finding.length, b.finding.rule, b.finding.message, b.finding.severity);
        if (ak != bk) return ak < bk;
        if (a.diagnostic != b.diagnostic) return a.diagnostic.dump() < b.diagnostic.dump();
        return a.reason.dump() < b.reason.dump();
    });
    result.evidence.erase(std::unique(result.evidence.begin(), result.evidence.end(), [](const auto& a, const auto& b) {
        return a.diagnostic == b.diagnostic && a.reason == b.reason;
    }), result.evidence.end());
    result.findings.reserve(result.evidence.size());
    for (const auto& item : result.evidence) result.findings.push_back(item.finding);
    return result;
}

} // namespace cx::lint
