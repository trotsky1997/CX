// SPDX-License-Identifier: Apache-2.0
#include "editor_dap_source_mapping.hpp"

#include <algorithm>
#include <limits>
#include <map>
#include <utility>

namespace cx::editor {
namespace {

// Normalize syntax only. Preserve the distinction between relative, rooted,
// drive-rooted and UNC paths. Never consult the host's path conventions.
std::optional<std::string> normalize(std::string_view input) {
    if (input.empty() || input.find('\0') != std::string_view::npos)
        return std::nullopt;
    std::string s(input);
    std::replace(s.begin(), s.end(), '\\', '/');
    std::string root;
    std::size_t pos = 0;
    if (s.size() >= 2 && s[1] == ':' &&
        ((s[0] >= 'A' && s[0] <= 'Z') || (s[0] >= 'a' && s[0] <= 'z'))) {
        if (s.size() < 3 || s[2] != '/') return std::nullopt;
        root = s.substr(0, 3);
        pos = 3;
    } else if (s.rfind("//", 0) == 0) {
        root = "//";
        pos = 2;
    } else if (s[0] == '/') {
        root = "/";
        pos = 1;
    }
    std::vector<std::string> parts;
    while (pos < s.size()) {
        const auto end = s.find('/', pos);
        const auto part = s.substr(pos, end == std::string::npos ? end : end - pos);
        if (part == "..") return std::nullopt;
        if (!part.empty() && part != ".") parts.push_back(part);
        if (end == std::string::npos) break;
        pos = end + 1;
    }
    if (root == "//" && parts.size() < 2) return std::nullopt;
    std::string out = root;
    for (const auto& part : parts) {
        if (!out.empty() && out.back() != '/') out += '/';
        out += part;
    }
    if (out.empty()) out = ".";
    return out;
}

bool matches(std::string_view path, std::string_view prefix) {
    if (prefix == ".")
        return path != "/" && path.rfind("/", 0) != 0 &&
               !(path.size() >= 2 && path[1] == ':');
    if (path == prefix) return true;
    return path.size() > prefix.size() && path.substr(0, prefix.size()) == prefix &&
           (prefix.back() == '/' || path[prefix.size()] == '/');
}

std::string replace_prefix(const std::string& path, const std::string& prefix,
                           const std::string& replacement) {
    if (path == prefix) return replacement;
    auto suffix = path.substr(prefix == "." ? 0 : prefix.size());
    if (!suffix.empty() && suffix.front() == '/') suffix.erase(0, 1);
    if (replacement == ".") return suffix.empty() ? "." : suffix;
    if (suffix.empty()) return replacement;
    return replacement + (replacement.back() == '/' ? "" : "/") + suffix;
}

SourceMappingResult failure(SourceMappingError error) { return {error, std::nullopt}; }

} // namespace

DapSourceMapping::DapSourceMapping(const debug::DebugMaterials& materials,
                                  const std::vector<DapSourcePathMapping>& mappings) {
    std::vector<std::string> paths;
    for (const auto& line : materials.lines)
        if (!line.source.empty()) paths.push_back(line.source);
    initialize(std::move(paths), mappings);
}

DapSourceMapping::DapSourceMapping(const debug::LineTable& table,
                                  const std::vector<DapSourcePathMapping>& mappings) {
    std::vector<std::string> paths;
    for (const auto& record : table.records()) paths.push_back(record.source_path);
    initialize(std::move(paths), mappings);
}

void DapSourceMapping::initialize(std::vector<std::string> paths,
                                  const std::vector<DapSourcePathMapping>& mappings) {
    for (const auto& mapping : mappings) {
        auto source = normalize(mapping.source_prefix);
        auto local = normalize(mapping.local_prefix);
        if (!source || !local) { error_ = SourceMappingError::invalid_path; return; }
        for (const auto& rule : rules_) {
            if (rule.source == *source) {
                error_ = SourceMappingError::duplicate_prefix;
                return;
            }
        }
        rules_.push_back({std::move(*source), std::move(*local)});
    }
    // Sort original identities so references do not depend on record order.
    std::sort(paths.begin(), paths.end());
    paths.erase(std::unique(paths.begin(), paths.end()), paths.end());
    std::map<std::string, std::string> normalized;
    std::int64_t ref = 0;
    for (const auto& path : paths) {
        auto key = normalize(path);
        if (!key) { error_ = SourceMappingError::invalid_path; return; }
        auto entry = normalized.emplace(*key, path);
        if (!entry.second && entry.first->second != path) {
            error_ = SourceMappingError::ambiguous_mapping;
            return;
        }
        if (ref == std::numeric_limits<std::int64_t>::max()) {
            error_ = SourceMappingError::reference_exhausted;
            return;
        }
        sources_.push_back({path, {}, ++ref});
    }
}

SourceMappingResult DapSourceMapping::resolve(const MappedDapSource& source) const {
    auto path = normalize(source.source_path);
    if (!path) return failure(SourceMappingError::invalid_path);
    const Rule* best = nullptr;
    for (const auto& rule : rules_) {
        if (matches(*path, rule.source) &&
            (!best || rule.source.size() > best->source.size())) best = &rule;
    }
    if (!best) return failure(SourceMappingError::unmapped_source);
    auto result = source;
    result.local_path = replace_prefix(*path, best->source, best->local);
    return {SourceMappingError::none, std::move(result)};
}

SourceMappingResult DapSourceMapping::from_source(std::string_view path,
                                                std::int64_t reference) const {
    if (error_ != SourceMappingError::none) return failure(error_);
    if (reference < 0) return failure(SourceMappingError::unknown_reference);
    std::optional<std::string> key;
    if (!path.empty()) {
        key = normalize(path);
        if (!key) return failure(SourceMappingError::invalid_path);
    }
    if (reference > 0) {
        if (static_cast<std::uint64_t>(reference) > sources_.size())
            return failure(SourceMappingError::unknown_reference);
        const auto& source = sources_[static_cast<std::size_t>(reference - 1)];
        if (key && normalize(source.source_path) != key)
            return failure(SourceMappingError::reference_mismatch);
        return resolve(source);
    }
    if (!key) return failure(SourceMappingError::invalid_path);
    for (const auto& source : sources_)
        if (normalize(source.source_path) == key) return resolve(source);
    return failure(SourceMappingError::unknown_source);
}

SourceMappingResult DapSourceMapping::from_local(std::string_view path) const {
    if (error_ != SourceMappingError::none) return failure(error_);
    auto key = normalize(path);
    if (!key) return failure(SourceMappingError::invalid_path);
    const Rule* best = nullptr;
    bool tied = false;
    for (const auto& rule : rules_) {
        if (!matches(*key, rule.local)) continue;
        if (!best || rule.local.size() > best->local.size()) {
            best = &rule;
            tied = false;
        } else if (rule.local.size() == best->local.size()) tied = true;
    }
    if (!best) return failure(SourceMappingError::unmapped_local);
    if (tied) return failure(SourceMappingError::ambiguous_mapping);
    const auto candidate = replace_prefix(*key, best->local, best->source);
    auto result = from_source(candidate);
    if (!result) return result;
    if (result.source->local_path != *key)
        return failure(SourceMappingError::unmapped_local);
    return result;
}

} // namespace cx::editor
