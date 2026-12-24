#include "cxlint_return_pointer_origin.hpp"

#include <cstddef>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace cx::lint {
namespace {

std::string normalize_identity(std::string_view value) {
    if (value.empty() || value.find('\0') != std::string_view::npos) {
        return {};
    }
    std::string text(value);
    for (char& ch : text) {
        if (ch == '\\') {
            ch = '/';
        }
    }
    return std::filesystem::path(text).lexically_normal().generic_string();
}

std::vector<std::size_t> line_starts(std::string_view source) {
    std::vector<std::size_t> lines;
    lines.push_back(0);
    for (std::size_t i = 0; i < source.size(); ++i) {
        if (source[i] == '\n') {
            lines.push_back(i + 1);
        }
    }
    return lines;
}

std::optional<std::size_t> resolve_source_point(std::string_view source,
                                                const std::vector<std::size_t>& lines,
                                                const ReturnPointerSourcePoint& point) {
    if (point.line == 0 || point.line > lines.size() || point.column == 0) {
        return std::nullopt;
    }
    const std::size_t begin = lines[static_cast<std::size_t>(point.line - 1)];
    std::size_t end = point.line < lines.size()
                          ? lines[static_cast<std::size_t>(point.line)] - 1
                          : source.size();
    if (end > begin && source[end - 1] == '\r') {
        --end;
    }
    if (point.column - 1 > end - begin) {
        return std::nullopt;
    }
    const std::size_t offset = begin + static_cast<std::size_t>(point.column - 1);
    if (offset < source.size() &&
        (static_cast<unsigned char>(source[offset]) & 0xc0) == 0x80) {
        return std::nullopt;
    }
    return offset;
}

bool has_unambiguous_local_slot_evidence(const ReturnPointerOriginEntry& entry) {
    if (entry.has_unknown_ambiguity) {
        return false;
    }
    bool saw_local_slot = false;
    for (const ReturnPointerOriginKind kind : entry.origins) {
        if (kind == ReturnPointerOriginKind::unknown) {
            return false;
        }
        if (kind == ReturnPointerOriginKind::local_slot) {
            saw_local_slot = true;
        }
    }
    return saw_local_slot;
}

} // namespace

std::vector<Finding> return_pointer_origin_findings(std::string_view source,
                                                    std::string_view current_source,
                                                    const ReturnPointerOriginsReport& report) {
    std::vector<Finding> findings;
    const std::string current = normalize_identity(current_source);
    if (current.empty()) {
        return findings;
    }
    const std::string report_source = normalize_identity(report.source);
    if (report_source.empty() || report_source != current) {
        return findings;
    }

    const std::vector<std::size_t> lines = line_starts(source);
    for (const ReturnPointerOriginEntry& entry : report.entries) {
        if (entry.source.has_value()) {
            const std::string entry_source = normalize_identity(*entry.source);
            if (entry_source.empty() || entry_source != report_source) {
                continue;
            }
        }
        if (!entry.point.has_value() || !has_unambiguous_local_slot_evidence(entry)) {
            continue;
        }
        const std::optional<std::size_t> offset = resolve_source_point(source, lines, *entry.point);
        if (!offset.has_value()) {
            continue;
        }

        Finding finding;
        finding.rule = std::string(return_pointer_origin_rule_id);
        finding.message = "returned pointer originates from a local slot";
        finding.severity = Severity::warning;
        finding.offset = *offset;
        finding.length = 0;
        findings.push_back(std::move(finding));
    }
    return findings;
}

} // namespace cx::lint
