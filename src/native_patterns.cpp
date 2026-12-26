// SPDX-License-Identifier: Apache-2.0
#include "config_patterns.hpp"
#include "project_model_work.hpp"
#include "native_sources.hpp"

#include <algorithm>
#include <cstddef>
#include <filesystem>
#include <string>
#include <system_error>
#include <unordered_set>
#include <utility>
#include <vector>

namespace cx {
namespace {

constexpr std::size_t kMaxTraversalDepth = 64;
constexpr std::size_t kMaxCandidateFiles = 100000;

bool all_json_strings(const Json& arr) {
    for (const auto& item : arr) {
        if (!item.is_string()) {
            return false;
        }
    }
    return true;
}

std::vector<ConfigPattern> parse_pattern_array(const Json& arr, const std::string& field) {
    std::vector<ConfigPattern> patterns;
    patterns.reserve(arr.size());
    for (std::size_t i = 0; i < arr.size(); ++i) {
        patterns.push_back(parse_config_pattern(arr[i], field + "[" + std::to_string(i) + "]"));
    }
    return patterns;
}

Strings enumerate_project_files(const Path& project_root) {
    if (project_root.empty()) {
        fail("native.sources.io_error", "project root path is empty");
    }

    std::error_code ec;
    const fs::file_status root_st = fs::status(project_root, ec);
    if (ec) {
        fail("native.sources.io_error",
             "failed to access project root '" + u8(project_root) + "': " + ec.message());
    }
    if (!fs::is_directory(root_st)) {
        fail("native.sources.io_error",
             "project root is not a directory: '" + u8(project_root) + "'");
    }

    struct DirFrame {
        Path dir;
        std::string rel_prefix;
        std::size_t depth;
    };

    std::vector<DirFrame> stack;
    stack.push_back(DirFrame{project_root, std::string{}, 0});

    Strings candidates;
    while (!stack.empty()) {
        project_model_count(&ProjectModelWork::patternDirectories,1,project_directory_entries,"pattern directory budget exceeded");
        DirFrame frame = std::move(stack.back());
        stack.pop_back();

        fs::directory_iterator it(frame.dir, fs::directory_options::none, ec);
        if (ec) {
            fail("native.sources.io_error",
                 "failed to read directory '" + u8(frame.dir) + "': " + ec.message());
        }

        const fs::directory_iterator end;
        while (it != end) {
            project_model_count(&ProjectModelWork::patternEntries,1,project_directory_entries,"pattern directory entry budget exceeded (65536)");
            const Path entry_path = it->path();
            const fs::file_status st = it->symlink_status(ec);
            if (ec) {
                fail("native.sources.io_error",
                     "failed to inspect '" + u8(entry_path) + "': " + ec.message());
            }

            const std::string name = u8(entry_path.filename());
            if (!name.empty() && name != "." && name != "..") {
                // Only accept exact regular files or real directories; skip symlinks and reparse-like aliases.
                if (st.type() == fs::file_type::regular) {
                    if (candidates.size() >= kMaxCandidateFiles) {
                        fail("native.sources.limit_exceeded",
                             "project file enumeration exceeded maximum of " +
                                 std::to_string(kMaxCandidateFiles) + " candidate files");
                    }
                    candidates.push_back(
                        frame.rel_prefix.empty() ? name : (frame.rel_prefix + "/" + name));
                } else if (st.type() == fs::file_type::directory) {
                    if (name != ".git" && name != ".cx") {
                        if (frame.depth >= kMaxTraversalDepth) {
                            fail("native.sources.depth_exceeded",
                                 "project directory traversal exceeded maximum depth of " +
                                     std::to_string(kMaxTraversalDepth));
                        }
                        std::string child_prefix =
                            frame.rel_prefix.empty() ? name : (frame.rel_prefix + "/" + name);
                        stack.push_back(DirFrame{entry_path, std::move(child_prefix), frame.depth + 1});
                    }
                }
            }

            it.increment(ec);
            if (ec) {
                fail("native.sources.io_error",
                     "failed to advance directory iteration in '" + u8(frame.dir) + "': " +
                         ec.message());
            }
        }
    }

    std::sort(candidates.begin(), candidates.end());
    return candidates;
}

Strings expand_source_list(const std::vector<ConfigPattern>& patterns,
                           const std::vector<ConfigPattern>& excludes,
                           const Strings& candidates,
                           const std::string& field) {
    Strings selected;
    std::unordered_set<std::string> seen;
    auto push_unique = [&](const std::string& value) {
        if (seen.insert(value).second) {
            selected.push_back(value);
        }
    };

    for (std::size_t i = 0; i < patterns.size(); ++i) {
        const ConfigPattern& pat = patterns[i];
        if (pat.kind == ConfigPatternKind::literal) {
            push_unique(pat.value);
            continue;
        }

        bool matched_any = false;
        for (const std::string& candidate : candidates) {
            if (config_pattern_matches(pat, candidate)) {
                matched_any = true;
                push_unique(candidate);
            }
        }
        if (!matched_any) {
            fail("native.sources.unmatched",
                 field + "[" + std::to_string(i) + "] matched no files under project root");
        }
    }

    if (!excludes.empty()) {
        Strings filtered;
        filtered.reserve(selected.size());
        for (const std::string& value : selected) {
            bool excluded = false;
            for (const ConfigPattern& excl : excludes) {
                if (config_pattern_matches(excl, value)) {
                    excluded = true;
                    break;
                }
            }
            if (!excluded) {
                filtered.push_back(value);
            }
        }
        selected = std::move(filtered);
    }

    if (selected.empty()) {
        fail("native.sources.empty",
             field + " selected no source files after pattern expansion and exclusions");
    }
    return selected;
}

Json to_json_array(const Strings& values) {
    Json arr = Json::array();
    for (const std::string& value : values) {
        arr.push_back(value);
    }
    return arr;
}

} // namespace

void expand_native_patterns(Json& native, const Path& project_root) {
    ProjectModelScope scope;
    if (!native.is_object()) {
        fail("config.invalid", "native configuration must be an object");
    }

    const bool has_sources = native.contains("sources");
    const bool has_sources_release = native.contains("sourcesRelease");
    const bool has_exclude = native.contains("exclude");

    if (has_sources && !native["sources"].is_array()) {
        fail("config.invalid", "native.sources must be an array");
    }
    if (has_sources_release && !native["sourcesRelease"].is_array()) {
        fail("config.invalid", "native.sourcesRelease must be an array");
    }
    if (has_exclude && !native["exclude"].is_array()) {
        fail("config.invalid", "native.exclude must be an array");
    }

    const bool exclude_empty = !has_exclude || native["exclude"].empty();
    const bool sources_all_strings = !has_sources || all_json_strings(native["sources"]);
    const bool release_all_strings =
        !has_sources_release || all_json_strings(native["sourcesRelease"]);

    if (exclude_empty && sources_all_strings && release_all_strings) {
        return;
    }

    const std::vector<ConfigPattern> excludes =
        has_exclude ? parse_pattern_array(native["exclude"], "native.exclude")
                    : std::vector<ConfigPattern>{};
    const std::vector<ConfigPattern> source_patterns =
        has_sources ? parse_pattern_array(native["sources"], "native.sources")
                    : std::vector<ConfigPattern>{};
    const std::vector<ConfigPattern> release_patterns =
        has_sources_release
            ? parse_pattern_array(native["sourcesRelease"], "native.sourcesRelease")
            : std::vector<ConfigPattern>{};

    const Strings candidates = enumerate_project_files(project_root);
    auto with_outputs = [&](bool release) {
        Strings values = candidates;
        std::unordered_set<string> seen(values.begin(), values.end());
        for (const auto &declared : native_generated_outputs(native, release)) {
            const auto file = local(project_root, declared, "native.generators.outputs");
            const auto relative = u8(file.lexically_relative(project_root));
            if (seen.insert(relative).second) values.push_back(relative);
            if (values.size() > kMaxCandidateFiles)
                fail("native.sources.limit_exceeded", "source and generated output selection exceeds the file limit");
        }
        std::sort(values.begin(), values.end());
        return values;
    };
    const auto dev_candidates = with_outputs(false);
    const auto release_candidates = with_outputs(true);

    if (has_sources) {
        native["sources"] =
            to_json_array(expand_source_list(source_patterns, excludes, dev_candidates, "native.sources"));
    }
    if (has_sources_release) {
        native["sourcesRelease"] = to_json_array(
            expand_source_list(release_patterns, excludes, release_candidates, "native.sourcesRelease"));
    } else if (has_sources && !sources_all_strings && dev_candidates != release_candidates) {
        native["sourcesRelease"] = to_json_array(
            expand_source_list(source_patterns, excludes, release_candidates, "native.sourcesRelease"));
    }
}

} // namespace cx
