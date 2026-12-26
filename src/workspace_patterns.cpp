// SPDX-License-Identifier: Apache-2.0
#include "pattern_consumers.hpp"
#include "project_model_work.hpp"

#include <algorithm>
#include <cstdint>
#include <deque>
#include <set>
#include <system_error>
#include <utility>
#include <vector>

namespace cx {
namespace {

[[noreturn]] void workspace_pattern_error(const string& message) {
    fail("workspace-patterns", message);
}

bool valid_workspace_alias(const string& alias) {
    if (alias.empty() || alias.size() > 63 || alias.front() < 'a' || alias.front() > 'z') {
        return false;
    }
    for (const unsigned char ch : alias) {
        if (!((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
              (ch >= '0' && ch <= '9') || ch == '_' || ch == '-')) {
            return false;
        }
    }
    return true;
}

struct PatternRule {
    ConfigPattern pattern;
};

Strings parse_rules(const Json& value, const string& field, std::vector<PatternRule>& out) {
    if (!value.is_array()) workspace_pattern_error(field + " must be an array");
    Strings descriptions;
    descriptions.reserve(value.size());
    for (size_t i = 0; i < value.size(); ++i) {
        ConfigPattern parsed = parse_config_pattern(value[i], field + "[" + std::to_string(i) + "]");
        out.push_back(PatternRule{parsed});
        descriptions.push_back(parsed.value);
    }
    return descriptions;
}

bool selected_by(const std::vector<PatternRule>& rules, const string& relative) {
    for (const auto& rule : rules) {
        if (config_pattern_matches(rule.pattern, relative)) return true;
    }
    return false;
}

string portable_relative(const Path& path_value) {
    string result = u8(path_value);
    std::replace(result.begin(), result.end(), '\\', '/');
    while (!result.empty() && result.front() == '/') result.erase(result.begin());
    return result;
}

struct PendingDirectory {
    Path absolute;
    string relative;
    size_t depth;
};

} // namespace

Json workspace_pattern_members(const Path& root, const Json& specification) {
    ProjectModelScope scope;
    if (!specification.is_object()) workspace_pattern_error("specification must be an object");
    const auto members_it = specification.find("members");
    const auto include_it = specification.find("include");
    const auto exclude_it = specification.find("exclude");
    if (members_it == specification.end() || !members_it->is_object()) {
        workspace_pattern_error("members must be an object of aliases to relative directories");
    }
    std::vector<PatternRule> includes;
    std::vector<PatternRule> excludes;
    // Both rule lists are optional in the manifest schema; a present value
    // must still be an array. Omission performs no matching for that rule list.
    if (include_it != specification.end()) parse_rules(*include_it, "include", includes);
    if (exclude_it != specification.end()) parse_rules(*exclude_it, "exclude", excludes);

    size_t max_depth = 32;
    size_t max_directories = 100000;
    if (const auto it = specification.find("maxDepth"); it != specification.end()) {
        if (!it->is_number_integer() || it->get<int64_t>() < 0 || it->get<int64_t>() > 32) {
            workspace_pattern_error("maxDepth must be an integer from 0 through 32");
        }
        max_depth = static_cast<size_t>(it->get<int64_t>());
    }
    if (const auto it = specification.find("maxDirectories"); it != specification.end()) {
        if (!it->is_number_integer() || it->get<int64_t>() < 1 || it->get<int64_t>() > 100000) {
            workspace_pattern_error("maxDirectories must be an integer from 1 through 100000");
        }
        max_directories = static_cast<size_t>(it->get<int64_t>());
    }

    std::error_code ec;
    if (cx::fs::is_symlink(root) || !cx::fs::is_directory(root, ec) || ec) {
        workspace_pattern_error("workspace root must be an ordinary directory");
    }
    const Path canonical_root = cx::fs::weakly_canonical(root);

    Json members = Json::object();
    Json excluded = Json::array();
    Json discovered = Json::array();
    std::set<string> aliases;

    if(members_it->size()>project_alias_limit)workspace_pattern_error("workspace alias budget exceeded (4096)");
    for (auto it = members_it->begin(); it != members_it->end(); ++it) {
        const string alias = it.key();
        if (!valid_workspace_alias(alias)) workspace_pattern_error("invalid explicit member alias: " + alias);
        if (!it.value().is_string()) workspace_pattern_error("member directory for alias " + alias + " must be a string");
        const string raw = it.value().get<string>();
        const Path relative = path(raw);
        if (relative.empty() || relative.is_absolute()) workspace_pattern_error("member directory for alias " + alias + " must be relative");
        for (const auto& part : relative) {
            if (part == ".." || part == ".") workspace_pattern_error("member directory for alias " + alias + " must not contain dot segments");
        }
        const Path absolute = (canonical_root / relative).lexically_normal();
        const Path resolved = cx::fs::weakly_canonical(absolute);
        auto root_string = canonical_root.native();
        auto resolved_string = resolved.native();
        if (resolved_string.size() < root_string.size() || resolved_string.compare(0, root_string.size(), root_string) != 0 ||
            (resolved_string.size() > root_string.size() && resolved_string[root_string.size()] != Path::preferred_separator)) {
            workspace_pattern_error("explicit member directory for alias " + alias + " escapes workspace root");
        }
        if (cx::fs::is_symlink(absolute) || !cx::fs::is_directory(absolute, ec) || ec) {
            workspace_pattern_error("explicit member directory for alias " + alias + " must be an ordinary directory");
        }
        const string relative_name = portable_relative(relative);
        if (!aliases.insert(alias).second) workspace_pattern_error("duplicate explicit member alias: " + alias);
        members[alias] = relative_name;
    }

    if (!includes.empty()) {
        std::deque<PendingDirectory> pending;
        pending.push_back(PendingDirectory{canonical_root, "", 0});
        size_t visited = 0;
        while (!pending.empty()) {
            project_model_count(&ProjectModelWork::patternDirectories,1,project_directory_entries,"pattern directory budget exceeded");
            PendingDirectory current = std::move(pending.front());
            pending.pop_front();
            std::vector<Path> children;
            for (cx::fs::directory_iterator it(current.absolute, ec), end; it != end; it.increment(ec)) {
                if (ec) workspace_pattern_error("cannot enumerate workspace directory: " + ec.message());
                project_model_count(&ProjectModelWork::patternEntries,1,project_directory_entries,
                    "pattern directory entry budget exceeded (65536)");
                children.push_back(it->path());
            }
            if (ec) workspace_pattern_error("cannot enumerate workspace directory: " + ec.message());
            std::sort(children.begin(), children.end(), [](const Path& a, const Path& b) { return u8(a.filename()) < u8(b.filename()); });
            for (const Path& child : children) {
                if (cx::fs::is_symlink(child) || !cx::fs::is_directory(child, ec) || ec) {
                    ec.clear();
                    continue;
                }
                const string leaf = u8(child.filename());
                if (leaf == ".git" || leaf == ".cx") continue;
                const string relative = current.relative.empty() ? leaf : current.relative + "/" + leaf;
                if (++visited > max_directories) workspace_pattern_error("workspace traversal exceeded maxDirectories");
                if (selected_by(excludes, relative)) {
                    excluded.push_back(relative);
                    continue;
                }
                if (selected_by(includes, relative)) {
                    const auto manifest = child / "cx.toml";
                    const auto manifest_status = cx::fs::symlink_status(manifest, ec);
                    if (ec && ec != std::errc::no_such_file_or_directory) {
                        workspace_pattern_error("cannot inspect candidate cx.toml: " + ec.message());
                    }
                    if (!ec && !cx::fs::is_symlink(manifest) && cx::fs::is_regular_file(manifest_status)) {
                        const string alias = leaf;
                        if (!valid_workspace_alias(alias)) workspace_pattern_error("discovered member directory has invalid alias: " + relative);
                        if (aliases.contains(alias)) workspace_pattern_error("discovered member alias collides with an existing alias: " + alias);
                        if(aliases.size()>=project_alias_limit)workspace_pattern_error("workspace alias budget exceeded (4096)");
                        aliases.insert(alias);
                        members[alias] = relative;
                        discovered.push_back(relative);
                    }
                    ec.clear();
                }
                if (current.depth < max_depth) pending.push_back(PendingDirectory{child, relative, current.depth + 1});
            }
        }
    }

    std::vector<string> excluded_values = excluded.get<Strings>();
    std::sort(excluded_values.begin(), excluded_values.end());
    excluded = excluded_values;
    Strings discovered_values = discovered.get<Strings>();
    std::sort(discovered_values.begin(), discovered_values.end());
    discovered = discovered_values;
    Json sorted_members = Json::object();
    std::vector<std::pair<string, string>> member_values;
    for (auto it = members.begin(); it != members.end(); ++it) member_values.emplace_back(it.key(), it.value().get<string>());
    std::sort(member_values.begin(), member_values.end());
    for (const auto& entry : member_values) sorted_members[entry.first] = entry.second;
    return Json{{"format", "cx-workspace-patterns/1"}, {"members", sorted_members},
                {"excluded", excluded}, {"discovered", discovered},
                {"limits", Json{{"maxDepth", max_depth}, {"maxDirectories", max_directories}}}};
}
} // namespace cx
